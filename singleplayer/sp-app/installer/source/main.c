// Installs the singleplayer test app, which is inside this one, after A is pressed. Tells the PC how it went.
#include <3ds.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#define TITLE 0x000400000F201000ULL

static int wire = -1;
static void tell(const char* text) {
	printf("%s\n", text);
	if (wire >= 0) { send(wire, text, strlen(text), 0); send(wire, "\n", 1, 0); }
}

static Result install(void) {
	Handle cia;
	u32 done = 0;
	Result rc = AM_StartCiaInstall(MEDIATYPE_SD, &cia);
	if (R_FAILED(rc)) return rc;
	FILE* f = fopen("romfs:/app.cia", "rb");
	static u8 buffer[0x40000];
	u32 size = 0;
	if (f) { fseek(f, 0, SEEK_END); size = (u32)ftell(f); rewind(f); }
	if (!size) rc = -2;
	while (done < size && R_SUCCEEDED(rc)) {
		u32 part = size - done > sizeof(buffer) ? sizeof(buffer) : size - done, wrote = 0;
		if (fread(buffer, 1, part, f) != part) { rc = -3; break; }
		rc = FSFILE_Write(cia, &wrote, done, buffer, part, FS_WRITE_FLUSH);
		printf("\r %lu of %lu MB ", done >> 20, size >> 20);
		gfxFlushBuffers();
		gfxSwapBuffers();
		if (R_SUCCEEDED(rc) && wrote != part) rc = -1;
		done += part;
	}
	if (f) fclose(f);
	printf("\n");
	if (R_SUCCEEDED(rc)) return AM_FinishCiaInstall(cia);
	AM_CancelCIAInstall(cia);
	return rc;
}

int main(void) {
	char line[120];
	gfxInitDefault();
	romfsInit();
	consoleInit(GFX_TOP, NULL);
	u32* buffer = memalign(0x1000, 0x100000);
	if (__3dslink_host.s_addr && buffer && R_SUCCEEDED(socInit(buffer, 0x100000))) wire = link3dsConnectToHost(false, false);
	printf("\n Install \"Singleplayer test\"?\n\n It is a separate app. Your game is not\n touched.\n\n A: install    B: cancel\n\n");
	tell("waiting for A on the 3DS");
	bool asked = true;
	while (aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown();
		if (asked && (down & KEY_B)) { tell("cancelled"); break; }
		if (!asked && (down & KEY_START)) break;
		if (asked && (down & KEY_A)) {
			asked = false;
			aptSetHomeAllowed(false);
			Result rc = amInit();
			if (R_SUCCEEDED(rc)) {
				rc = install();
				AM_TitleEntry entry;
				u64 id = TITLE;
				Result there = AM_GetTitleInfo(MEDIATYPE_SD, 1, &id, &entry);
				snprintf(line, sizeof(line), "install %08lX, on the card: %s", (unsigned long)rc, R_SUCCEEDED(there) ? "yes" : "no");
				amExit();
			} else snprintf(line, sizeof(line), "no install service %08lX", (unsigned long)rc);
			tell(line);
			// The old results step aside, so that a new file can only come from the installed app.
			if (R_SUCCEEDED(rc)) {
				
				remove("sdmc:/3ds/sp-test/result.txt");
				printf("\n Installed. Press START, then HOME, and\n open \"Singleplayer test\" from there.\n");
			} else printf("\n It did not install. Press START.\n");
			tell("finished");
			if (wire >= 0) { close(wire); wire = -1; }
			aptSetHomeAllowed(true);
		}
		gfxFlushBuffers();
		gfxSwapBuffers();
		gspWaitForVBlank();
	}
	if (wire >= 0) close(wire);
	socExit();
	gfxExit();
	return 0;
}
