// The login screen, built from the original's title art in the cache: the scene and logo on the top screen,
// and the stone login box on the touch screen. Logging in is always a press. Only when the server
// says to wait for another world does it try again by itself, as the original does. The box also holds two more pages:
// one for a new account and one for choosing a world.

#define TITLE_SCALE_H 240
#define LOGIN_FIELD_X 96
#define LOGIN_FIELD_W 200
#define LOGIN_FIELD_H 20
#define LOGIN_USER_Y 42
#define LOGIN_PASS_Y 70
#define LOGIN_SERVER_Y 98
#define LOGIN_BUTTON_Y 186
#define LOGIN_BUTTON_W 132
#define LOGIN_BUTTON_H 38
#define LOGIN_BUTTON_X 20
#define EXIT_BUTTON_X 168

enum { LOGIN_STAY, LOGIN_DONE, LOGIN_QUIT };

static Sprite titleBg, titleLogo, titleBox, titleButton;
static bool titleLoaded;
static char loginMessage[160];

#define LOGIN_MORE_Y 126
#define LOGIN_MORE_W 134
#define LOGIN_MORE_H 34
#define WORLD_ROW_Y 42
#define WORLD_ROW_H 32
#define WORLD_ROWS 4
enum { LOGIN_PAGE_MAIN, LOGIN_PAGE_CREATE, LOGIN_PAGE_WORLDS };
static int loginPage = LOGIN_PAGE_MAIN;
static char createName[13], createPassword[21], createAgain[21];
static NetWorld loginWorlds[NET_WORLDS];
static int loginWorldCount, loginWorldFirst, loginWorld; // loginWorld is the chosen one's number, or 0

#include "flames.inc"


static void titleFree(void) {
	if (!titleLoaded) return;
	sprite_free(&titleBg);
	sprite_free(&titleLogo);
	sprite_free(&titleBox);
	sprite_free(&titleButton);
	flamesFree();
	titleLoaded = false;
}

static void titleSprite(const char* name, Sprite* out) {
	memset(out, 0, sizeof(*out));
	if (js5_load_index(&world.cache, 8) != 0) return;
	int group = js5_find_group(&world.cache.index[8], name);
	if (group >= 0) sprite_load(&world.cache, group, out);
}

static void titleArt(void) {
	titleSprite("titlebg", &titleBg);
	titleSprite("logo", &titleLogo);
	titleSprite("titlebox", &titleBox);
	titleSprite("titlebutton", &titleButton);
	titleLoaded = true;
}

static void titleLoad(void) {
	if (!titleLoaded) titleArt(); // it is there already when the game has just started
	if (!flameHeat) flamesLoad();
}

// Draws a sprite at another size, averaging neighbours so the shrunken art stays smooth.
static void drawScaled(u8* fb, int width, const Sprite* s, int dx, int dy, int dw, int dh) {
	if (!s->pixels) return;
	int w = s->innerWidth, h = s->innerHeight;
	for (int y = 0; y < dh; y++) {
		int screenY = dy + y;
		int sy = y * s->height / dh - s->yOffset;
		if (screenY < 0 || screenY >= SCREEN_H || sy < 0 || sy >= h) continue;
		int below = sy + 1 < h ? sy + 1 : sy;
		for (int x = 0; x < dw; x++) {
			int screenX = dx + x;
			int sx = x * s->width / dw - s->xOffset;
			if (screenX < 0 || screenX >= width || sx < 0 || sx >= w) continue;
			int next = sx + 1 < w ? sx + 1 : sx;
			u32 a = s->pixels[sy * w + sx], b = s->pixels[sy * w + next], c = s->pixels[below * w + sx], d = s->pixels[below * w + next];
			if ((a >> 24) < 128) continue;
			if ((b >> 24) < 128) b = a;
			if ((c >> 24) < 128) c = a;
			if ((d >> 24) < 128) d = a;
			putPixel(fb, width, screenX, screenY,
				(u8)((((a >> 16) & 255) + ((b >> 16) & 255) + ((c >> 16) & 255) + ((d >> 16) & 255)) >> 2),
				(u8)((((a >> 8) & 255) + ((b >> 8) & 255) + ((c >> 8) & 255) + ((d >> 8) & 255)) >> 2),
				(u8)(((a & 255) + (b & 255) + (c & 255) + (d & 255)) >> 2));
		}
	}
}

static void drawFontText(u8* fb, int width, const GameFont* f, const char* text, int x, int top, u8 r, u8 g, u8 b) {
	for (int pass = 0; pass < 2; pass++) {
		int pen = x + (pass == 0 ? 1 : 0), y = top + (pass == 0 ? 1 : 0);
		for (const char* at = text; *at; at++) {
			u8 c = (u8)*at;
			for (u32 i = f->first[c]; i < f->first[c + 1]; i++) {
				const FontRun* run = &f->runs[i];
				for (int k = 0; k < run->length; k++) {
					int px = pen + run->x + k, py = y + run->y;
					if (px >= 0 && px < width && py >= 0 && py < SCREEN_H) putPixel(fb, width, px, py, pass ? r : 0, pass ? g : 0, pass ? b : 0);
				}
			}
			pen += f->advance[c];
		}
	}
}

// Without the shadow, for dark text on parchment.
static void drawPlainFont(u8* fb, int width, const GameFont* f, const char* text, int x, int top, u8 r, u8 g, u8 b) {
	for (const char* at = text; *at; at++) {
		u8 c = (u8)*at;
		for (u32 i = f->first[c]; i < f->first[c + 1]; i++) {
			const FontRun* run = &f->runs[i];
			int py = top + run->y;
			for (int k = 0; k < run->length; k++) {
				int px = x + run->x + k;
				if (px >= 0 && px < width && py >= 0 && py < SCREEN_H) putPixel(fb, width, px, py, r, g, b);
			}
		}
		x += f->advance[c];
	}
}

static void drawCentred(u8* fb, int width, const GameFont* f, const char* text, int centre, int top, u8 r, u8 g, u8 b) {
	drawFontText(fb, width, f, text, centre - font_width(f, text) / 2, top, r, g, b);
}

static int drawFontLines(u8* fb, int width, const GameFont* f, int centre, int top, int room, const char* text, u8 r, u8 g, u8 b) {
	int lines = 0;
	while (*text) {
		char line[128];
		size_t length = strlen(text);
		if (length >= sizeof(line)) length = sizeof(line) - 1;
		for (;;) {
			snprintf(line, length + 1, "%s", text);
			if (font_width(f, line) <= room || !strchr(line, ' ')) break;
			length = (size_t)(strrchr(line, ' ') - line);
		}
		if (fb) drawCentred(fb, width, f, line, centre, top + lines * f->lineHeight, r, g, b);
		text += length;
		while (*text == ' ') text++;
		lines++;
	}
	return lines;
}

static void drawLoginField(u8* fb, const char* label, const char* value, int y) {
	drawFontText(fb, 320, &overheadFont, label, 24, y + 3, 255, 255, 0);
	fillRect(fb, 320, LOGIN_FIELD_X, y, LOGIN_FIELD_W, LOGIN_FIELD_H, 30, 25, 18);
	fillRect(fb, 320, LOGIN_FIELD_X + 1, y + 1, LOGIN_FIELD_W - 2, LOGIN_FIELD_H - 2, 62, 53, 41);
	drawFontText(fb, 320, &overheadFont, value, LOGIN_FIELD_X + 5, y + 3, 255, 255, 255);
}

static void drawLoginButton(u8* fb, const char* label, int x) {
	drawScaled(fb, 320, &titleButton, x, LOGIN_BUTTON_Y, LOGIN_BUTTON_W, LOGIN_BUTTON_H);
	drawCentred(fb, 320, &overheadFont, label, x + LOGIN_BUTTON_W / 2, LOGIN_BUTTON_Y + 12, 255, 255, 255);
}

static void drawLoginMore(u8* fb, const char* label, int x) {
	drawScaled(fb, 320, &titleButton, x, LOGIN_MORE_Y, LOGIN_MORE_W, LOGIN_MORE_H);
	drawCentred(fb, 320, &overheadFont, label, x + LOGIN_MORE_W / 2, LOGIN_MORE_Y + 10, 255, 255, 255);
}

static void hideText(const char* text, char* out) {
	size_t length = strlen(text);
	memset(out, '*', length);
	out[length] = 0;
}

static void drawLoginCreate(u8* fb) {
	char stars[24];
	drawLoginField(fb, "Username:", createName, LOGIN_USER_Y);
	hideText(createPassword, stars);
	drawLoginField(fb, "Password:", stars, LOGIN_PASS_Y);
	hideText(createAgain, stars);
	drawLoginField(fb, "Again:", stars, LOGIN_SERVER_Y);
	drawFontLines(fb, 320, &smallFont, 160, 126, 270, "A username has up to 12 letters, numbers or underscores. A password has 5 to 20 characters.", 200, 190, 170);
	drawLoginButton(fb, "Create", LOGIN_BUTTON_X);
	drawLoginButton(fb, "Back", EXIT_BUTTON_X);
}

static void drawLoginWorlds(u8* fb) {
	for (int i = 0; i < WORLD_ROWS && loginWorldFirst + i < loginWorldCount; i++) {
		const NetWorld* w = &loginWorlds[loginWorldFirst + i];
		int y = WORLD_ROW_Y + i * WORLD_ROW_H;
		char line[112], players[24];
		bool chosen = w->id == loginWorld;
		fillRect(fb, 320, 22, y, 276, WORLD_ROW_H - 2, chosen ? 110 : 30, chosen ? 90 : 25, chosen ? 60 : 18);
		fillRect(fb, 320, 23, y + 1, 274, WORLD_ROW_H - 4, 62, 53, 41);
		snprintf(line, sizeof(line), "World %d", w->id);
		drawFontText(fb, 320, &overheadFont, line, 30, y + 1, 255, 255, 0);
		drawFontText(fb, 320, &overheadFont, w->activity, 100, y + 1, 255, 255, 255);
		if (w->players < 0) snprintf(players, sizeof(players), "offline");
		else snprintf(players, sizeof(players), "%d player%s", w->players, w->players == 1 ? "" : "s");
		snprintf(line, sizeof(line), "%s - %s%s%s%s - %s", w->region, w->flags & NET_WORLD_MEMBERS ? "Members" : "Free", w->flags & NET_WORLD_PVP ? ", PvP" : "",
			w->flags & NET_WORLD_LOOTSHARE ? ", LootShare" : "", w->flags & NET_WORLD_QUICK_CHAT ? ", Quick Chat" : "", players);
		drawFontText(fb, 320, &smallFont, line, 30, y + 17, 200, 190, 170);
	}
	drawLoginButton(fb, loginWorldCount > WORLD_ROWS ? "More" : "Refresh", LOGIN_BUTTON_X);
	drawLoginButton(fb, "Back", EXIT_BUTTON_X);
}

static void loginDrawTop(void) {
	// Both of the screen's buffers get it, since nothing else draws here until the game starts.
	for (int i = 0; i < 2; i++) {
		u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
		int scaled = titleBg.width * TITLE_SCALE_H / (titleBg.height ? titleBg.height : 1);
		fillRect(fb, 400, 0, 0, 400, SCREEN_H, 0, 0, 0);
		drawScaled(fb, 400, &titleBg, (400 - scaled) / 2, 0, scaled, TITLE_SCALE_H);
		drawScaled(fb, 400, &titleLogo, 56, 8, 288, 98);
		GSPGPU_FlushDataCache(fb, 400 * SCREEN_H * 3);
		flamesKeepStill(fb, (400 - scaled) / 2, (400 + scaled) / 2);
		gfxScreenSwapBuffers(GFX_TOP, false);
		gspWaitForVBlank();
	}
}

static void loginDrawBottom(void) {
	char stars[sizeof(password)];
	hideText(password, stars);
	static const char* const TITLES[3] = {"Welcome to 2009scape", "Create an account", "Choose a world"};
	const char* title = loginMessage[0] ? loginMessage : TITLES[loginPage];
	bool small = font_width(&overheadFont, title) > 280;
	int scaled = titleBg.width * TITLE_SCALE_H / (titleBg.height ? titleBg.height : 1);
	for (int i = 0; i < 2; i++) {
		u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
		fillRect(fb, 320, 0, 0, 320, SCREEN_H, 0, 0, 0);
		drawScaled(fb, 320, &titleBg, (320 - scaled) / 2, 0, scaled, TITLE_SCALE_H);
		drawScaled(fb, 320, &titleBox, 8, 6, 304, 172);
		if (small) {
			int lines = drawFontLines(NULL, 320, &smallFont, 160, 0, 280, title, 0, 0, 0);
			drawFontLines(fb, 320, &smallFont, 160, 27 - lines * smallFont.lineHeight / 2, 280, title, 255, 255, 0);
		} else drawCentred(fb, 320, &overheadFont, title, 160, 18, 255, 255, 0);
		if (loginPage == LOGIN_PAGE_CREATE) drawLoginCreate(fb);
		else if (loginPage == LOGIN_PAGE_WORLDS) drawLoginWorlds(fb);
		else {
		drawLoginField(fb, "Username:", username, LOGIN_USER_Y);
		drawLoginField(fb, "Password:", stars, LOGIN_PASS_Y);
		drawLoginField(fb, "Server:", serverHost[0] ? serverHost : "Tap to enter", LOGIN_SERVER_Y);
		drawLoginMore(fb, "New Account", 22);
		drawLoginMore(fb, "Worlds", 164);
		drawLoginButton(fb, "Log In", LOGIN_BUTTON_X);
		drawLoginButton(fb, "Exit", EXIT_BUTTON_X);
		}
		drawCentred(fb, 320, &smallFont, "Unofficial 3DS Client - " APP_VERSION, 160, 226, 255, 255, 255);
		GSPGPU_FlushDataCache(fb, 320 * SCREEN_H * 3);
		gfxScreenSwapBuffers(GFX_BOTTOM, false);
		gspWaitForVBlank();
	}
}

static void loginSay(const char* text) {
	snprintf(loginMessage, sizeof(loginMessage), "%s", text);
	loginDrawBottom();
}

// The original's words, without what only a web page could do.
static const char* loginReplyText(int reply) {
	switch (reply) {
	case -3: return "No response from server. Please try using a different world.";
	case 3: return "Invalid username or password.";
	case 4: return "Your account has been disabled.";
	case 5: return "Your account has not logged out from its last session. Try again in a few minutes.";
	case 6: return "The game has been updated! Please update this app.";
	case 7: return "This world is full. Please use a different world.";
	case 8: return "Unable to connect: login server offline.";
	case 9: return "Login limit exceeded: too many connections from your address.";
	case 10: return "Unable to connect: bad session ID.";
	case 11: return "Your password is an extremely common choice, and is very weak. You must change it before you can login.";
	case 12: return "You need a members' account to log in to this world. Please use a different world.";
	case 13: return "Could not complete login. Please try using a different world.";
	case 14: return "The server is being updated. Please wait a few minutes and try again.";
	case 16: return "Too many incorrect logins from your address. Please wait 5 minutes before trying again.";
	case 17: return "You are standing in a members-only area. To play on this world, move to a free area first.";
	case 18: return "Your account has been locked as we suspect it has been stolen.";
	case 20: return "Invalid loginserver requested. Please try using a different world.";
	case 22: return "Malformed login packet. Please try again.";
	case 23: return "No reply from login server. Please wait a minute and try again.";
	case 24: return "Error loading your profile. Please contact Customer Support.";
	case 25: return "Unexpected loginserver response. Please try using a different world.";
	case 26: return "This computer's address has been blocked as it was used to break our rules.";
	case 27: return "Service unavailable.";
	case 29:
		if (net.replyDetail == 0) return "You must have a Combat Level of at least 20 (without Summoning) to enter a PvP world.";
		if (net.replyDetail == 1) return "You are currently carrying lent items and cannot enter a PvP world.";
		break;
	}
	return reply <= 0 ? "Error connecting to server." : "Unexpected server response. Please try using a different world.";
}

static const char* createReplyText(int reply) {
	switch (reply) {
	case 3: return "There was an error contacting the create system. Please try again.";
	case 7: return "The server is very busy. Please try again in a minute.";
	case 9: return "You cannot create an account at this time. Please try again later.";
	case 20: return "That username is not available. Please choose again.";
	case 22: return "That is not a valid username. Please choose again.";
	case 30: return "Your password was an invalid length. Please try again.";
	case 31: return "Your password contained invalid characters. Please try again.";
	case 32: case 33: return "Your password is too easy to guess. Please try again.";
	case 34: case 35: case 36: return "Your password is too similar to your username. Please try again.";
	case 37: return "The game has been updated! Please update this app.";
	case 38: return "You cannot create an account at this time. Please try again later.";
	}
	return reply == -3 ? "No response from server." : reply < 0 ? "There was an error contacting the server." : "Unexpected server response. Please try again.";
}

static void saveServerFile(void) {
	FILE* f = fopen(SERVER_FILE, "w");
	if (!f) return;
	fprintf(f, "%s %d %s\n", serverHost, serverPort, username);
	fclose(f);
}

static void loginWipe(char* text, size_t size) {
	volatile char* p = text;
	for (size_t i = 0; i < size; i++) p[i] = 0;
}

static void loginTurn(int page) {
	loginPage = page;
	loginMessage[0] = 0;
	loginWipe(createPassword, sizeof(createPassword));
	loginWipe(createAgain, sizeof(createAgain));
	loginDrawBottom();
}

// Whether the server can be asked something. Says why if not.
static bool loginMayAsk(void) {
	if (!serverHost[0]) loginSay("Enter a server first.");
	else if (connectJob.size && !connectJob.finished) loginSay("Still waiting on the last attempt.");
	else if (!startNetwork()) loginSay(statusLine);
	else {
		net_connect_hook = connectOnThread;
		return true;
	}
	return false;
}

static void loginCreate(void) {
	if (!createName[0]) {
		loginSay("Please choose a username.");
		return;
	}
	if (strcmp(createPassword, createAgain) != 0) {
		loginSay("The values in the two password boxes are not the same.");
		return;
	}
	if (strlen(createPassword) < 5) {
		loginSay(createReplyText(30));
		return;
	}
	if (!loginMayAsk()) return;
	loginSay("Creating your account...");
	char names[NET_NAMES][16], line[sizeof(loginMessage)];
	int reply = net_check_name(&net, serverHost, serverPort, createName, names);
	if (reply == 21) {
		size_t n = (size_t)snprintf(line, sizeof(line), names[0][0] ? "That username is not available. You could use:" : "%s", createReplyText(20));
		for (int i = 0; i < NET_NAMES && names[i][0] && n < sizeof(line); i++) n += (size_t)snprintf(line + n, sizeof(line) - n, "%s %s", i ? "," : "", names[i]);
		loginSay(line);
		return;
	}
	if (reply == 2) reply = net_create_account(&net, serverHost, serverPort, createName, createPassword);
	if (reply != 2) {
		loginSay(createReplyText(reply));
		return;
	}
	snprintf(username, sizeof(username), "%s", createName);
	snprintf(password, sizeof(password), "%s", createPassword);
	loginTurn(LOGIN_PAGE_MAIN);
	loginSay("Your account is ready. Press Log In.");
}

// A server at home lists itself by an address that only means something to itself.
static bool hostOnlyLocal(const char* host) {
	return !host[0] || strncmp(host, "127.", 4) == 0 || strcasecmp(host, "localhost") == 0 || strcmp(host, "0.0.0.0") == 0;
}

static void loginFetchWorlds(void) {
	if (!loginMayAsk()) return;
	loginTurn(LOGIN_PAGE_WORLDS);
	loginSay("Loading the worlds...");
	int count = net_world_list(&net, serverHost, serverPort, loginWorlds, NET_WORLDS);
	loginWorldCount = count > 0 ? count : 0;
	loginWorldFirst = 0;
	loginSay(count > 0 ? "" : "The list of worlds could not be loaded.");
}

static void loginChooseWorld(const NetWorld* w) {
	if (!hostOnlyLocal(w->host) && strcasecmp(w->host, serverHost) != 0) {
		snprintf(serverHost, sizeof(serverHost), "%s", w->host);
		serverPort = 43594 + w->id;
	}
	loginWorld = w->id;
	char line[48];
	loginTurn(LOGIN_PAGE_MAIN);
	snprintf(line, sizeof(line), "World %d", w->id);
	loginSay(line);
}

static bool loginAsk(const char* hint, char* out, size_t size, bool secret) {
	if (testKeyboardText) return askForText(hint, out, size, (int)size - 1);
	return askText(hint, out, size, secret);
}

// Counts down until the last world has let go of this player. Returns false if they would rather not wait.
static bool loginWaitTurn(int seconds) {
	u32 start = (u32)nowMs();
	int shown = -1;
	while (aptMainLoop()) {
		int left = seconds - (int)(((u32)nowMs() - start) / 1000);
		if (left <= 0) return true;
		if (left != shown) {
			char line[sizeof(loginMessage)];
			shown = left;
			snprintf(line, sizeof(line), "You have only just left another world. Your profile will be transferred in %d seconds. Tap to stop.", left);
			loginSay(line);
		}
		hidScanInput();
		if (hidKeysDown() & (KEY_TOUCH | KEY_B)) break;
		flamesTick();
		gspWaitForVBlank();
	}
	loginSay("");
	return false;
}

// One press of Log In: a single attempt, and whatever happens is shown. As in the original, a login server that did not
// answer is asked once more, and being on the way from another world is waited out.
static bool filesNeedRestart = false; // something already loaded has been replaced on the card
static int filesReplaced = 0; // for the self-test

static long filesDrawMs = 0;

static void filesProgress(int done, int total) {
	static long last = 0;
	long now = nowMs();
	if (done && (u32)now - (u32)last < 1500) return;
	last = now;
	char line[64];
	snprintf(line, sizeof(line), "Updating the game files: %d of %d", done, total);
	loginSay(line);
	last = nowMs();
	filesDrawMs += last - now;
}

// Fetches what this server has other versions of. A server that hands out no files, or a connection that is lost on
// the way, is no reason not to play. False if there is no reaching it at all.
static bool filesUpdate(void) {
	if (!startNetwork()) return true;
	net_connect_hook = connectOnThread;
	u32 changed = 0;
	int rc = filesReplaced = net_update_files(&net, serverHost, serverPort, &world.cache, &changed, filesProgress);
	if (rc == -1 || rc == -2) {
		loginFailure = rc;
		return false;
	}
	if (rc != 0) logLine("game files from the server: %d", rc);
	if (rc > 0) loginSay("Connecting...");
	for (int a = 0; a < JS5_MAX_ARCHIVES; a++) {
		if (!(changed >> a & 1) || !world.cache.index[a].groups) continue;
		// Maps, models and scenery are read anew for every map. Anything else may be in use all over.
		if (a != 5 && a != 7 && a != 16) {
			filesNeedRestart = true;
			continue;
		}
		if (a == 16) scene_forget_locs();
		if (js5_reload_index(&world.cache, a) != 0) filesNeedRestart = true;
	}
	return true;
}

static int loginAttempt(bool* sceneReady) {
	if (filesNeedRestart) {
		loginSay("The game files were updated. Please close the app and open it again.");
		return LOGIN_STAY;
	}
	if (!username[0] || !password[0]) {
		loginSay("Enter your username and password.");
		return LOGIN_STAY;
	}
	if (!serverHost[0]) {
		loginSay("Enter a server first.");
		return LOGIN_STAY;
	}
	if (connectJob.size && !connectJob.finished) {
		loginSay("Still waiting on the last attempt.");
		return LOGIN_STAY;
	}
	loginSay("Connecting...");
	net.reply = 0;
	if (!filesUpdate()) {
		loginSay(loginReplyText(loginFailure));
		return LOGIN_STAY;
	}
	if (filesNeedRestart) {
		loginSay("The game files were updated. Please close the app and open it again.");
		return LOGIN_STAY;
	}
	bool in = goOnline(), again = false;
	while (!in) {
		if (net.reply == 23 && !again) again = true;
		else if (net.reply == 21) {
			if (!loginWaitTurn(net.replyDetail)) return LOGIN_STAY;
			loginSay("Performing login...");
		} else {
			loginSay(loginReplyText(net.reply ? net.reply : loginFailure));
			return LOGIN_STAY;
		}
		in = goOnline();
	}
	saveServerFile();
	loginShowing = false;
	titleFree();
	loginMessage[0] = 0;
	*sceneReady = loadFromServer();
	return LOGIN_DONE;
}

static void loginPressCreate(int x, int y) {
	if (y >= LOGIN_BUTTON_Y && y < LOGIN_BUTTON_Y + LOGIN_BUTTON_H) {
		if (x >= LOGIN_BUTTON_X && x < LOGIN_BUTTON_X + LOGIN_BUTTON_W) loginCreate();
		else if (x >= EXIT_BUTTON_X && x < EXIT_BUTTON_X + LOGIN_BUTTON_W) loginTurn(LOGIN_PAGE_MAIN);
		return;
	}
	if (x < LOGIN_FIELD_X || x >= LOGIN_FIELD_X + LOGIN_FIELD_W) return;
	if (y >= LOGIN_USER_Y && y < LOGIN_USER_Y + LOGIN_FIELD_H) loginAsk("Username", createName, sizeof(createName), false);
	else if (y >= LOGIN_PASS_Y && y < LOGIN_PASS_Y + LOGIN_FIELD_H) loginAsk("Password", createPassword, sizeof(createPassword), true);
	else if (y >= LOGIN_SERVER_Y && y < LOGIN_SERVER_Y + LOGIN_FIELD_H) loginAsk("The same password again", createAgain, sizeof(createAgain), true);
	else return;
	loginMessage[0] = 0;
	loginDrawTop();
	loginDrawBottom();
}

static void loginPressWorlds(int x, int y) {
	if (y >= LOGIN_BUTTON_Y && y < LOGIN_BUTTON_Y + LOGIN_BUTTON_H) {
		if (x >= EXIT_BUTTON_X && x < EXIT_BUTTON_X + LOGIN_BUTTON_W) loginTurn(LOGIN_PAGE_MAIN);
		else if (x >= LOGIN_BUTTON_X && x < LOGIN_BUTTON_X + LOGIN_BUTTON_W) {
			if (loginWorldCount <= WORLD_ROWS) loginFetchWorlds();
			else {
				loginWorldFirst = loginWorldFirst + WORLD_ROWS < loginWorldCount ? loginWorldFirst + WORLD_ROWS : 0;
				loginDrawBottom();
			}
		}
		return;
	}
	int row = (y - WORLD_ROW_Y) / WORLD_ROW_H + loginWorldFirst;
	if (y >= WORLD_ROW_Y && y < WORLD_ROW_Y + WORLD_ROWS * WORLD_ROW_H && row < loginWorldCount && x >= 22 && x < 298) loginChooseWorld(&loginWorlds[row]);
}

static int loginPress(int x, int y, bool* sceneReady) {
	if (loginPage == LOGIN_PAGE_CREATE) {
		loginPressCreate(x, y);
		return LOGIN_STAY;
	}
	if (loginPage == LOGIN_PAGE_WORLDS) {
		loginPressWorlds(x, y);
		return LOGIN_STAY;
	}
	if (y >= LOGIN_MORE_Y && y < LOGIN_MORE_Y + LOGIN_MORE_H) {
		if (x >= 22 && x < 22 + LOGIN_MORE_W) loginTurn(LOGIN_PAGE_CREATE);
		else if (x >= 164 && x < 164 + LOGIN_MORE_W) loginFetchWorlds();
		return LOGIN_STAY;
	}
	if (y >= LOGIN_BUTTON_Y && y < LOGIN_BUTTON_Y + LOGIN_BUTTON_H) {
		if (x >= LOGIN_BUTTON_X && x < LOGIN_BUTTON_X + LOGIN_BUTTON_W) return loginAttempt(sceneReady);
		if (x >= EXIT_BUTTON_X && x < EXIT_BUTTON_X + LOGIN_BUTTON_W) return LOGIN_QUIT;
		return LOGIN_STAY;
	}
	if (x < LOGIN_FIELD_X || x >= LOGIN_FIELD_X + LOGIN_FIELD_W) return LOGIN_STAY;
	if (y >= LOGIN_USER_Y && y < LOGIN_USER_Y + LOGIN_FIELD_H) loginAsk("Username", username, sizeof(username), false);
	else if (y >= LOGIN_PASS_Y && y < LOGIN_PASS_Y + LOGIN_FIELD_H) loginAsk("Password", password, sizeof(password), true);
	else if (y >= LOGIN_SERVER_Y && y < LOGIN_SERVER_Y + LOGIN_FIELD_H) loginAsk("Server address", serverHost, sizeof(serverHost), false);
	else return LOGIN_STAY;
	loginDrawTop(); // the keyboard takes over both screens
	loginDrawBottom();
	return LOGIN_STAY;
}

static void loginOpen(const char* message) {
	titleLoad();
	loadFonts();
	loginShowing = true;
	loginPage = LOGIN_PAGE_MAIN;
	audioTitle();
	snprintf(loginMessage, sizeof(loginMessage), "%s", message[0] || !audioNoFirmware ? message : "No sound. Run DSP1 once to get it.");
	loginDrawTop();
	loginDrawBottom();
}

// Returns true once logged in, and false if the player chose to leave.
static bool loginScreen(const char* message, bool* sceneReady) {
	loginOpen(message);
	while (aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown();
		touchPosition touch;
		hidTouchRead(&touch);
		bool asking, before = quitOpen;
		if (quitInput(down, touch, &asking)) return false;
		if (asking) {
			if (!before) quitPresent();
			else if (!quitOpen) loginDrawBottom();
		} else if (down & KEY_TOUCH) {
			int result = loginPress(touch.px, touch.py, sceneReady);
			if (result != LOGIN_STAY) return result == LOGIN_DONE;
		}
		flamesTick();
		gspWaitForVBlank();
	}
	return false;
}

static void sessionForget(void) {
	volatile char* p = sessionPassword;
	for (size_t i = 0; i < sizeof(sessionPassword); i++) p[i] = 0;
}

// Puts everything back as it was before logging in, ready for another session.
static char replyTo[16]; // in social.inc
static bool xpFresh;
static long long totalStart;

static void endSession(void) {
	xpFresh = true;
	totalStart = -1;
	replyTo[0] = 0;
	if (net.sock > 0) net_close(&net);
	online = quitOpen = false;
	audioQuiet();
	mapForget();
	if (menuOpen) closeMenu();
	usingSlot = usingItem = -1;
	castComponent = -1;
	bagPressSlot = -1;
	touchPending = false;
	listTouchCancel();
	panelTab = TAB_MAP;
	if (dialogLoaded) {
		iface_free(&dialogIface);
		dialogLoaded = false;
	}
	dialogRowCount = 0;
	dialogVersion = -1;
	bagVersion = -1;
	groundSeen = -1;
	statsSeen = -1;
	journalOpen = false;
	journalVersion = -1;
	journalRowCount = 0;
	walkFlagX = walkFlagY = -1;
	logoutPressed = false;
	resetGuide();
	resetStore();
	resetScreens();
	resetEffects();
	cameraReset();
	resetHead();
}

#define RECONNECT_FOR_MS 90000
#define RECONNECT_EVERY_MS 3000

static void reconnectDraw(int seconds) {
	char line[48];
	snprintf(line, sizeof(line), "Trying for another %d seconds", seconds);
	for (int i = 0; i < 2; i++) {
		u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
		fillRect(fb, 320, 0, 0, 320, SCREEN_H, 0, 0, 0);
		drawCentred(fb, 320, &overheadFont, "Connection lost", 160, 70, 255, 255, 255);
		drawCentred(fb, 320, &overheadFont, "Please wait - attempting to reestablish", 160, 90, 255, 255, 255);
		drawCentred(fb, 320, &smallFont, line, 160, 116, 200, 190, 170);
		fillRect(fb, 320, 90, 160, 140, 36, 110, 90, 60);
		fillRect(fb, 320, 92, 162, 136, 32, 84, 68, 46);
		drawCentred(fb, 320, &overheadFont, "Cancel", 160, 170, 255, 255, 255);
		GSPGPU_FlushDataCache(fb, 320 * SCREEN_H * 3);
		gfxScreenSwapBuffers(GFX_BOTTOM, false);
		gspWaitForVBlank();
	}
}

// After a lost connection the server still counts the player as here for a while and refuses them, so this asks again
// every few seconds. Any other refusal ends it, as does Cancel. Returns true once back in the game.
static bool reconnect(bool* sceneReady) {
	if (!sessionPassword[0]) return false;
	bool wasPlaying = !net.inLobby, back = false;
	long start = nowMs(), last = start - RECONNECT_EVERY_MS;
	int shown = -1;
	endSession();
	*sceneReady = false;
	reconnecting = true;
	while (aptMainLoop()) {
		u32 passed = (u32)nowMs() - (u32)start;
		if (passed >= RECONNECT_FOR_MS) break;
		int left = (int)((RECONNECT_FOR_MS - passed + 999) / 1000);
		if (left != shown) reconnectDraw(shown = left);
		hidScanInput();
		u32 down = hidKeysDown();
		touchPosition touch;
		hidTouchRead(&touch);
		if (down & (KEY_B | KEY_START) || (down & KEY_TOUCH && touch.px >= 90 && touch.px < 230 && touch.py >= 160 && touch.py < 196)) break;
		if ((u32)nowMs() - (u32)last < RECONNECT_EVERY_MS || (connectJob.size && !connectJob.finished)) {
			gspWaitForVBlank();
			continue;
		}
		memcpy(password, sessionPassword, sizeof(password));
		if (goOnline()) {
			playAgain = wasPlaying;
			*sceneReady = loadFromServer();
			back = true;
			break;
		}
		memset(password, 0, sizeof(password));
		last = nowMs();
		if (net.reply != 0 && net.reply != 5) break; // it answered, and waiting will not change it
	}
	reconnecting = false;
	if (!back) logLine("could not get back in");
	return back;
}
