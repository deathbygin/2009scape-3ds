// Skills Progress Bars: along the foot of every skill in the stats tab, how far it is to the next level. It can also darken the
// skills that are done, so that those which still need work stand out.

#define SKILL_XP_MOST 200000000
static int skillBarsShown = 0, skillsDarkened = 0; // in the last picture, for the self-test

// How far a skill is, of 1, or less than 0 if there is no level to go to.
static float skillBarPart(int xp) {
	int level = 1;
	while (level < SKILL_LEVELS_COUNTED && skillXpTable[level - 1] <= xp) level++;
	if (xp >= SKILL_XP_MOST || (level >= 99 && !prefs[PREF_BARS_PAST_99])) return -1;
	// The last of them has no level after it, only the most experience there is.
	int from = level > 1 ? skillXpTable[level - 2] : 0, to = level < SKILL_LEVELS_COUNTED ? skillXpTable[level - 1] : SKILL_XP_MOST;
	return (float)(xp - from) / (float)(to - from);
}

static u32 skillBarRgb(float part) {
	static const u32 PLAIN[4] = {0, 0x3CE03C, 0x28B4FF, 0xFFD21E};
	int chosen = prefs[PREF_BARS_COLOUR] & 3;
	if (chosen) return PLAIN[chosen];
	// From red by way of yellow to green.
	int red = part < 0.5f ? 255 : (int)(510 * (1 - part)), green = part < 0.5f ? (int)(510 * part) : 255;
	return (u32)(red << 16 | green << 8);
}

static bool skillDone(int skill) {
	int chosen = prefs[PREF_BARS_DARKEN];
	return chosen == 1 ? baseLevel(skill) >= 99 : chosen == 0 && net.skillXp[skill] >= SKILL_XP_MOST;
}

static int skillBarHeight(void) {
	static const u8 HEIGHTS[3] = {2, 3, 1};
	return HEIGHTS[prefs[PREF_BARS_HEIGHT] % 3];
}

// How far up the levels are moved, so that no bar covers them. Also when only one is shown, or they would jump about.
static int skillBarRoom(void) {
	return prefs[PREF_BARS] ? skillBarHeight() + 1 : 0;
}

// Over the cell of a skill, whose corner this is, when the rest of it is drawn.
static void drawSkillBar(u8* fb, int width, int place, int x, int y) {
	if (place == 0) skillBarsShown = skillsDarkened = 0;
	if (!prefs[PREF_BARS]) return;
	int skill = SKILL_PLACES[place].skill;
	if (skillDone(skill)) {
		skinShade(fb, width, x + 1, y + 1, STATS_CELL_W - 2, STATS_CELL_H - 2);
		skillsDarkened++;
	}
	if (prefs[PREF_BARS_HELD] && (panelTip.tab != TAB_STATS || panelTip.component != place)) return;
	float part = skillBarPart(net.skillXp[skill]);
	if (part < 0) return;
	// Inside the edge of the cell.
	int high = skillBarHeight(), left = x + 3, wide = STATS_CELL_W - 6, top = y + STATS_CELL_H - 1 - high;
	u32 rgb = skillBarRgb(part);
	fillRect(fb, width, left, top, wide, high, 0, 0, 0);
	fillRect(fb, width, left, top, (int)(wide * part), high, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb);
	skillBarsShown++;
}
