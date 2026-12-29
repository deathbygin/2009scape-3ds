// Runs the packed snapshot on the PC. usage: spvm <world.pak> <port> [heap MB] [code KB]
#include "vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
extern int vm_port; static double last; static FILE* card; int vm_pack(const char* from, const char* used, const char* to);
void* vm_mem(u32 where, size_t n) { return VirtualAlloc((void*)(uintptr_t)where, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); }
bool vm_card(u32 at, void* to, u32 n) { return !fseek(card, at, SEEK_SET) && fread(to, 1, n, card) > 0; }
double vm_ms(void) { static LARGE_INTEGER f; LARGE_INTEGER t; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return t.QuadPart * 1000.0 / f.QuadPart; }
void vm_idle(void) { fflush(stdout); }
int main(int n, char** v) {
	setvbuf(stderr, NULL, _IONBF, 0); if (n == 5 && !strcmp(v[1], "pack")) return vm_pack(v[2], v[3], v[4]);
	double t = vm_ms(); vm_port = n > 2 ? atoi(v[2]) : 43595; card = fopen(v[1], "rb"); if (card) setvbuf(card, NULL, _IONBF, 0);
	if (!card || !vm_load((n > 3 ? atoi(v[3]) : 48) << 20, (n > 4 ? atoi(v[4]) : 4096) << 10)) { fprintf(stderr, "VM: cannot load %s\n", v[1]); return 1; }
	fprintf(stderr, "VM: loaded in %.0f ms, heap %u KB used\n", vm_ms() - t, vm.live >> 10); last = vm_ms();
	vm_call(vm.start, NULL, 0);
	if (vm.exc_) { fprintf(stderr, "VM: ended by "); vm_print_exception(vm.exc_); return 2; }
	fprintf(stderr, "VM: ended after %.0f ms, %llu calls, %u pieces of code and %u pages read, %u pieces dropped\n", vm_ms() - last, (unsigned long long)vm.calls, vm.segReads, vm.reads, vm.evicted); return 0;
}
