// What the plugins put on the game. The page that turns them on is in plugins.inc.

// Makes a picture as small as out says, by mixing the dots under each new one. out needs room for all of its dots.
static void smallPicture(const u32* pixels, int w, int h, RunSprite* out) {
	out->count = 0;
	for (int y = 0; y < out->height; y++) {
		SpriteRun* run = NULL;
		for (int x = 0; x < out->width; x++) {
			int x0 = x * w / out->width, x1 = (x + 1) * w / out->width, y0 = y * h / out->height, y1 = (y + 1) * h / out->height;
			int r = 0, g = 0, b = 0, solid = 0;
			if (x1 == x0) x1++;
			if (y1 == y0) y1++;
			for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) {
				u32 c = pixels[py * w + px];
				if (c >> 24 < 128) continue;
				r += (int)(c >> 16 & 255);
				g += (int)(c >> 8 & 255);
				b += (int)(c & 255);
				solid++;
			}
			if (solid * 2 < (x1 - x0) * (y1 - y0)) {
				run = NULL;
				continue;
			}
			r /= solid;
			g /= solid;
			b /= solid;
			// Close shades are joined, which looks the same at this size and takes less to draw.
			if (run && abs(run->r - r) < 14 && abs(run->g - g) < 14 && abs(run->b - b) < 14) run->length++;
			else {
				run = &out->runs[out->count++];
				*run = (SpriteRun){(int8_t)x, (int8_t)y, 1, (u8)r, (u8)g, (u8)b};
			}
		}
	}
}

// A dark box like those of the hitpoints and prayer points.
static void putPluginBox(int x, int y, int w, int h, int width) {
	overlaySolid = 150;
	putBlock(x + 1, y, w - 2, h, 30, 25, 18, width);
	putBlock(x, y + 1, 1, h - 2, 30, 25, 18, width);
	putBlock(x + w - 1, y + 1, 1, h - 2, 30, 25, 18, width);
	overlaySolid = 255;
}

// ---- Slayer Tracker, after SlayerTrackerPlugin by Ceikry and Greg ----

#define SLAYER_VARP 2502 // the task in 7 bits, and above it how many are left in 8
#define SLAYER_ICON_W 22 // of an item's 36 by 32
#define SLAYER_ICON_H 20
#define SLAYER_ICON_RUNS (SLAYER_ICON_W * SLAYER_ICON_H)

static const u16 SLAYER_ITEMS[] = { // what stands for each task, in the server's order
	4144, 4149, 9008, 4135, 4139, 14072, 948, 12189, 3098, 1747, 4141, 1751, 11047, 2349, 9008, 4521,
	4134, 8900, 4520, 4137, 1739, 7982, 10149, 8141, 6637, 6695, 8132, 4145, 7500, 1422, 6105, 6709,
	1387, 28, 4147, 552, 6722, 10998, 9016, 2402, 1753, 7050, 8137, 12570, 8133, 4671, 4671, 1159,
	4140, 2351, 4142, 7778, 8139, 7160, 4146, 2402, 9007, 2359, 6661, 10997, 12201, 12570, 7420, 4148,
	4818, 6109, 4138, 8134, 4136, 9032, 12055, 7576, 10634, 1165, 6811, 553, 8135, 11732, 10284, 13923,
	2353, 9105, 10591, 8136, 4143, 1549, 4519, 24, 10535, 571, 2952, 958, 7594,
};
#define SLAYER_TASKS ((int)(sizeof(SLAYER_ITEMS) / sizeof(SLAYER_ITEMS[0])))

static SpriteRun slayerRuns[SLAYER_ICON_RUNS];
static RunSprite slayerIcon = {.runs = slayerRuns, .width = SLAYER_ICON_W, .height = SLAYER_ICON_H};
static int slayerIconTask = -1, slayerIconLight = 0;
static struct { int x, y, verts; bool shown; } slayerBox; // for the self-test

static void slayerMakeIcon(int task) {
	static u32 pixels[ICON_W * ICON_H];
	memset(pixels, 0, sizeof(pixels));
	icon_render(&mainModels, world.palette, SLAYER_ITEMS[task], 1, pixels);
	scene_free_source(&mainModels);
	for (int i = 0; i < ICON_W * ICON_H; i++) if (pixels[i]) pixels[i] |= 0xFF000000u;
	slayerIconTask = task;
	slayerIconLight = brightnessShown;
	smallPicture(pixels, ICON_W, ICON_H, &slayerIcon);
}

#define SLAYER_SHOW_MS 60000
static int slayerWas = -1;
static u32 slayerChanged; // a kill, or a new task

// Below the hitpoints and prayer points, in a box like theirs.
static void putSlayer(int width) {
	slayerBox.shown = false;
	slayerBox.verts = 0;
	if (!prefs[PREF_SLAYER]) return;
	int task = net.varps[SLAYER_VARP] & 0x7F, left = net.varps[SLAYER_VARP] >> 7 & 0xFF;
	if (!left || task >= SLAYER_TASKS || !mapVisible()) return;
	if (slayerWas != net.varps[SLAYER_VARP]) {
		slayerWas = net.varps[SLAYER_VARP];
		slayerChanged = (u32)nowMs();
	}
	if (prefs[PREF_SLAYER_SHOW] && (u32)nowMs() - slayerChanged > SLAYER_SHOW_MS) return;
	if (task != slayerIconTask || slayerIconLight != brightnessShown) slayerMakeIcon(task);
	if (overlayVerts + slayerIcon.count * 6 + 500 > overlayMost) return; // whole or not at all
	int before = overlayVerts, x = width - ORB_W - 3, y = orbPlace(x, orbsEnd);
	char text[8];
	putPluginBox(x, y, ORB_W, ORB_H, width);
	putSpriteRuns(&slayerIcon, x + 1, y, 127, width);
	snprintf(text, sizeof(text), "%d", left);
	putText(&smallFont, text, x + 25, y + 4, 255, 255, 255, width);
	slayerBox.x = x;
	slayerBox.y = y;
	slayerBox.verts = overlayVerts - before;
	slayerBox.shown = true;
}

// ---- XP Drops and Total XP, after XPDropPlugin by Ceikry ----

#define XP_ICON 16
#define XP_ROW_H 18
#define XP_TOP 20        // where they are gone, under the line that says what a press does
#define XP_START 108
#define XP_FADE 26       // the last part of the way
#define XP_SPEED 0.04f   // dots in a millisecond, so one takes a bit over two seconds
#define XP_WAITING 12
#define XP_TOTAL_H 16
#define XP_SETTLE_MS 3000

typedef struct {
	int skill, xp;
	float y; // from XP_START down it still waits below the others
} XpDrop;

static int globeCount;
static long long totalStart = -1; // all XP at the login
static XpDrop xpDrops[XP_WAITING]; // the oldest first
static int xpDropCount, xpShown, xpSeen[SKILL_COUNT];
static bool xpFresh = true;        // just logged in: what comes now is what was there already
static u32 xpSettled, xpFrameAt;
static SpriteRun xpRuns[SKILL_COUNT][XP_ICON * XP_ICON];
static RunSprite xpIcons[SKILL_COUNT];

static void xpNumber(char* out, size_t room, long long n) {
	char digits[24];
	size_t length = (size_t)snprintf(digits, sizeof(digits), "%lld", n), at = 0;
	for (size_t i = 0; i < length && at + 2 < room; i++) {
		if (i && (length - i) % 3 == 0) out[at++] = ',';
		out[at++] = digits[i];
	}
	out[at] = 0;
}

static const RunSprite* xpIcon(int skill) {
	RunSprite* icon = &xpIcons[skill];
	if (icon->runs) return icon;
	for (int i = 0; i < SKILL_COUNT; i++) if (SKILL_PLACES[i].skill == skill && skillIcons[i].pixels) {
		int w = skillIcons[i].innerWidth, h = skillIcons[i].innerHeight, most = w > h ? w : h;
		icon->width = most > XP_ICON ? w * XP_ICON / most : w;
		icon->height = most > XP_ICON ? h * XP_ICON / most : h;
		icon->runs = xpRuns[skill];
		smallPicture(skillIcons[i].pixels, w, h, icon);
	}
	return icon;
}

static void xpGained(int skill, int xp) {
	// More of what still waits is added to it, so that a rush of small gains does not trail behind.
	for (int i = 0; i < xpDropCount; i++) if (xpDrops[i].skill == skill && (xpDrops[i].y > XP_START || xpDropCount == XP_WAITING)) {
		xpDrops[i].xp += xp;
		return;
	}
	if (xpDropCount == XP_WAITING) return;
	float y = xpDropCount ? xpDrops[xpDropCount - 1].y + XP_ROW_H : XP_START;
	xpDrops[xpDropCount++] = (XpDrop){skill, xp, y < XP_START ? XP_START : y};
}

static void globeGained(int skill, int gain, u32 now);

static void xpUpdate(u32 now) {
	bool here = !net.inLobby && net.skillXp[3] > 0; // nobody is without hitpoints
	if (!prefs[PREF_XP_DROPS]) xpDropCount = 0;
	if (!prefs[PREF_GLOBES]) globeCount = 0;
	if ((!prefs[PREF_XP_DROPS] && !prefs[PREF_GLOBES]) || xpFresh || !here) {
		if (xpFresh || !here) xpSettled = now + XP_SETTLE_MS;
		if (here) xpFresh = false;
		xpDropCount = globeCount = 0;
		memcpy(xpSeen, net.skillXp, sizeof(xpSeen));
		return;
	}
	for (int i = 0; i < SKILL_COUNT; i++) {
		int gain = net.skillXp[i] - xpSeen[i];
		xpSeen[i] = net.skillXp[i];
		if ((s32)(now - xpSettled) < 0) continue;
		if (gain > 0 && gain >= xpLeast && prefs[PREF_XP_DROPS]) xpGained(i, gain);
		if (gain > 0 && prefs[PREF_GLOBES]) globeGained(i, gain, now);
	}
}

static int totalLeft = 1 << 20; // where the box with it began last time, or far off the screen

// Whether a name would end up behind what is in the corner: the hitpoints and what is below them, or the total XP.
static bool cornerTaken(int right, int top, int width) {
	int end = orbsEnd + (slayerBox.shown ? ORB_H + ORB_GAP : 0);
	return (right > width - ORB_W - 5 && top < end) || (right > totalLeft - 2 && top < barRoom() + XP_TOP + XP_TOTAL_H - 1);
}

static long long totalXp(void) {
	long long total = 0;
	for (int i = 0; i < SKILL_COUNT; i++) total += net.skillXp[i];
	return total;
}

// Kept up whether it is shown or not, so that it is right whenever it is turned on.
static void sessionUpdate(u32 now) {
	static u32 settled;
	if (net.inLobby || net.skillXp[3] <= 0) return;
	if (totalStart < 0) settled = now + XP_SETTLE_MS;
	if (totalStart < 0 || (s32)(now - settled) < 0) totalStart = totalXp();
}

static void putXp(int width) {
	static const float SPEEDS[3] = {1.0f, 0.6f, 1.7f};
	const float speed = XP_SPEED * SPEEDS[prefs[PREF_XP_SPEED] % 3];
	u32 now = (u32)nowMs(), gone = now - xpFrameAt;
	xpFrameAt = now;
	xpShown = 0;
	xpUpdate(now);
	const int top = XP_TOP + barRoom();
	int right = width - ORB_W - 9, end = top;
	char text[32];
	if (prefs[PREF_XP_TOTAL] && mapVisible()) {
		if (prefs[PREF_TOTAL_COUNT]) {
			text[0] = '+';
			xpNumber(text + 1, sizeof(text) - 1, totalXp() - totalStart);
		} else xpNumber(text, sizeof(text), totalXp());
		int w = font_width(&smallFont, text) + 8;
		if (overlayVerts + 1200 <= overlayMost) {
			totalLeft = right - w;
			putPluginBox(right - w, top - 2, w, XP_TOTAL_H, width);
			putText(&smallFont, text, right - w + 4, top, 255, 255, 255, width);
		}
		end += XP_TOTAL_H;
	}
	int kept = 0;
	for (int i = 0; i < xpDropCount; i++) {
		XpDrop d = xpDrops[i];
		d.y -= speed * (gone > 100 ? 100 : gone);
		if (d.y <= end) continue;
		xpDrops[kept++] = d;
		if (d.y > XP_START || !mapVisible()) continue;
		const RunSprite* icon = xpIcon(d.skill);
		if (overlayVerts + icon->count * 6 + 900 > overlayMost) continue; // whole or not at all
		xpNumber(text, sizeof(text), d.xp);
		int solid = (int)((d.y - end) * 255 / XP_FADE), y = (int)d.y, x = right - font_width(&smallFont, text);
		overlaySolid = (u8)(solid > 255 ? 255 : solid);
		putSpriteRuns(icon, x - 4 - (XP_ICON + icon->width) / 2, y + (XP_ICON - icon->height) / 2, 127, width);
		putText(&smallFont, text, x, y + 3, 255, 255, 255, width);
		overlaySolid = 255;
		xpShown++;
	}
	xpDropCount = kept;
}

// ---- XP Globes, after XPGlobesPlugin by Pyrethus ----

#define GLOBE_MOST 3
#define GLOBE_SIZE 28
#define GLOBE_GAP 4
#define GLOBE_TOP 20
#define GLOBE_MS 5000
#define GLOBE_FADE_MS 500
#define GLOBE_BLINK_MS 600 // the new level and the skill's picture take turns
#define GLOBE_XP_ROOM 82   // what XP drops and the total take beside the hitpoints
#define GLOBE_RUNS 300

typedef struct {
	int skill, level;
	bool up; // a level was gained
	u32 since;
	SpriteRun runs[GLOBE_RUNS];
	RunSprite ring;
} XpGlobe;

static XpGlobe globes[GLOBE_MOST];
static int globesShown;
static u8 globeHalf[GLOBE_SIZE]; // of each row of the disc
static struct { int left, top, right; } globeSpot; // for the self-test

static u32 globeMs(void) {
	return prefs[PREF_GLOBE_STAY] == 1 ? GLOBE_MS * 2 : prefs[PREF_GLOBE_STAY] == 2 ? 3000 : GLOBE_MS;
}

static bool globeInside(int x, int y, float radius) {
	float dx = x + 0.5f - GLOBE_SIZE * 0.5f, dy = y + 0.5f - GLOBE_SIZE * 0.5f;
	return dx * dx + dy * dy <= radius * radius;
}

// The edge, and the part of the ring that has been earned from the top round to the right. Only when that changes.
static void globeRing(XpGlobe* g, float part) {
	const float OUTER = GLOBE_SIZE * 0.5f;
	g->ring = (RunSprite){.runs = g->runs, .width = GLOBE_SIZE, .height = GLOBE_SIZE};
	for (int y = 0; y < GLOBE_SIZE; y++) {
		u32 last = 0;
		int half = 0;
		for (int x = 0; x < GLOBE_SIZE; x++) {
			u32 rgb = 0;
			if (globeInside(x, y, OUTER)) {
				if (x < GLOBE_SIZE / 2) half++;
				if (!globeInside(x, y, OUTER - 1)) rgb = 0x0E0C08;
				else if (!globeInside(x, y, OUTER - 4)) {
					float turn = atan2f(x + 0.5f - OUTER, OUTER - y - 0.5f) / (2 * (float)M_PI);
					rgb = (turn < 0 ? turn + 1 : turn) <= part ? g->up ? 0x5AA0FF : 0xFFD21E : 0x5A4E3C;
				}
			}
			if (rgb && rgb == last) g->runs[g->ring.count - 1].length++;
			else if (rgb && g->ring.count < GLOBE_RUNS) g->runs[g->ring.count++] = (SpriteRun){(int8_t)x, (int8_t)y, 1, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb};
			last = rgb;
		}
		globeHalf[y] = (u8)half;
	}
}

static void globeGained(int skill, int gain, u32 now) {
	int level = baseLevel(skill), was = 1, at = 0;
	for (int i = 0; i < 98; i++) if (skillXpTable[i] <= net.skillXp[skill] - gain) was = i + 2;
	if (level >= 99) return; // nothing is left to show the way to
	const int many = GLOBE_MOST - prefs[PREF_GLOBE_MANY] % GLOBE_MOST;
	if (globeCount > many) globeCount = many;
	while (at < globeCount && globes[at].skill != skill) at++;
	if (at == many) { // the oldest makes room
		at = 0;
		for (int i = 1; i < many; i++) if ((s32)(globes[i].since - globes[at].since) < 0) at = i;
	} else if (at == globeCount) globeCount++;
	XpGlobe* g = &globes[at];
	int from = level > 1 ? skillXpTable[level - 2] : 0;
	g->up = level > was || (g->skill == skill && g->up && now - g->since < globeMs()); // more XP does not hide a new level
	g->skill = skill;
	g->level = level;
	g->since = now;
	globeRing(g, g->up ? 1.0f : (float)(net.skillXp[skill] - from) / (skillXpTable[level - 1] - from));
}

static void putGlobes(int width) {
	u32 now = (u32)nowMs();
	int kept = 0;
	globesShown = 0;
	for (int i = 0; i < globeCount; i++) if (now - globes[i].since < globeMs()) {
		if (kept != i) globes[kept] = globes[i];
		globes[kept].ring.runs = globes[kept].runs;
		kept++;
	}
	globeCount = kept;
	if (!globeCount || !mapVisible()) return;
	// In the middle, unless that is where the XP drops are, as on the narrower screen.
	int w = globeCount * (GLOBE_SIZE + GLOBE_GAP) - GLOBE_GAP, left = (width - w) / 2, top = GLOBE_TOP + barRoom();
	int most = width - ORB_W - 9 - (prefs[PREF_XP_DROPS] || prefs[PREF_XP_TOTAL] ? GLOBE_XP_ROOM : 0);
	if (left + w > most) left = most - w;
	for (int i = 0; overlayPicture && i < overlayPartCount; i++) { // below what the server has put there
		const OverlayPart* p = &overlayParts[i];
		if (p->w > 300 || p->x >= left + w || p->x + p->w <= left || p->y >= top + GLOBE_SIZE || p->y + p->h <= top || p->y + p->h > SCREEN_H / 3) continue;
		top = p->y + p->h + ORB_GAP;
		i = -1;
	}
	globeSpot.left = left;
	globeSpot.top = top;
	globeSpot.right = left + w;
	for (int i = 0; i < globeCount; i++, left += GLOBE_SIZE + GLOBE_GAP) {
		const XpGlobe* g = &globes[i];
		const RunSprite* icon = xpIcon(g->skill);
		if (overlayVerts + (g->ring.count + icon->count + GLOBE_SIZE) * 6 + 100 > overlayMost) return; // whole or not at all
		u32 age = now - g->since, rest = globeMs() - age;
		int solid = rest < GLOBE_FADE_MS ? (int)(rest * 255 / GLOBE_FADE_MS) : 255;
		overlaySolid = (u8)(solid * 170 / 255);
		for (int y = 0; y < GLOBE_SIZE; y++) putBlock(left + GLOBE_SIZE / 2 - globeHalf[y], top + y, globeHalf[y] * 2, 1, 30, 25, 18, width);
		overlaySolid = (u8)solid;
		putSpriteRuns(&g->ring, left, top, 127, width);
		if (g->up && age / GLOBE_BLINK_MS % 2 == 0) {
			char text[8];
			snprintf(text, sizeof(text), "%d", g->level);
			putText(&smallFont, text, left + (GLOBE_SIZE - font_width(&smallFont, text) + 1) / 2, top + (GLOBE_SIZE - smallFont.lineHeight) / 2, 255, 255, 255, width);
		} else putSpriteRuns(icon, left + (GLOBE_SIZE - icon->width) / 2, top + (GLOBE_SIZE - icon->height) / 2, 127, width);
		overlaySolid = 255;
		globesShown++;
	}
}

// ---- Drop Button: the pressing of it ----

static bool dropPress(int px, int py, int width) {
	int x, y, h;
	if (!prefs[PREF_DROP] || panelTab != TAB_BAG || !tabInFront() || tabEmpty(TAB_BAG) || usingSlot >= 0 || castComponent >= 0) return false;
	dropPlace(width, &x, &y, &h);
	if (px < x || py < y || px >= x + DROP_W || py >= CONTENT_BOTTOM) return false;
	dropLit = !dropLit;
	panelDirty = true;
	return true;
}

// Nobody should come back to the inventory and drop something by accident.
static void dropUpdate(void) {
	if (!dropLit || (prefs[PREF_DROP] && panelTab == TAB_BAG && mapVisible() && !pageActive() && !guideActive() && !journalActive() && !screenActive())) return;
	dropLit = false;
	panelDirty = true;
}

static int groundVerts, nameVerts, groundOthers; // what the names of items and players took of the overlay, and all else

// All that plugins put on the game, after everything of the game's own.
static void putPlugins(int width) {
	totalLeft = 1 << 20;
	sessionUpdate((u32)nowMs());
	putSlayer(width);
	if (prefs[PREF_XP_DROPS] || prefs[PREF_XP_TOTAL] || prefs[PREF_GLOBES]) putXp(width);
	else {
		xpFresh = true;
		xpDropCount = globeCount = 0;
	}
	putGlobes(width);
	groundOthers = overlayVerts - groundVerts - nameVerts - tileTextVerts;
}
