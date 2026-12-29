// Sends sdmc:/3ds/sp-test to the PC over 3dslink, then closes. It only reads.
#include <3ds.h>
#include <malloc.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
int main(void) {
	gfxInitDefault();
	consoleInit(GFX_TOP, NULL);
	printf("Sending the results to the PC...\n");
	u32* buffer = memalign(0x1000, 0x100000);
	if (__3dslink_host.s_addr && buffer && R_SUCCEEDED(socInit(buffer, 0x100000))) {
		int wire = link3dsConnectToHost(false, false);
		if (wire >= 0) {
			static char text[131072];
			static const char* NAMES[] = {"result.txt", "log.txt", "ticks.csv", "game/log.txt"};
			for (int i = 0; i < 4; i++) {
				char path[64];
				snprintf(path, sizeof(path), "sdmc:/3ds/sp-test/%s", NAMES[i]);
				int n = snprintf(text, 100, "==== %s\n", NAMES[i]);
				FILE* f = fopen(path, "rb");
				if (f) { n += (int)fread(text + n, 1, sizeof(text) - (size_t)n, f); fclose(f); }
				else n += snprintf(text + n, 64, "no such file\n");
				for (int sent = 0; sent < n;) { int k = send(wire, text + sent, (size_t)(n - sent), 0); if (k <= 0) break; sent += k; }
			}
			svcSleepThread(500 * 1000 * 1000LL);
			close(wire);
		}
		socExit();
	}
	gfxExit();
	return 0;
}
