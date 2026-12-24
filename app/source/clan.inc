// Setting up the player's own clan chat: its name, who may do what in it, and what rank each friend has. The
// server says how things stand, and everything here only asks it for a change.

#define CLAN_SCREEN 589
#define CLAN_SETUP_BUTTON 9
#define CLAN_LOOTSHARE_BUTTON 14
#define CLAN_LOOTSHARE_VARP 1083
#define CLAN_SETUP_SCREEN 590
#define CLAN_ROW_H 24
#define CLAN_SETTINGS 5
#define CLAN_CHOICES 9

static const struct {
	int component;
	const char* name;
	int from, to; // which of the choices the original has for it
} CLAN_SETTING[CLAN_SETTINGS] = {{22, "Clan name", 0, 1}, {23, "Who can enter chat", 0, 8}, {24, "Who can talk on chat", 0, 8}, {25, "Who can kick on chat", 3, 8}, {26, "Who can share loot", 0, 7}};
static const PageOption CLAN_WHO[CLAN_CHOICES] = {{"Anyone", 155}, {"Any friends", 196}, {"Recruit+", 124}, {"Corporal+", 199}, {"Sergeant+", 234}, {"Lieutenant+", 168}, {"Captain+", 166}, {"General+", 64}, {"Only me", 53}};
static const char* const CLAN_RANKS[7] = {"Not ranked", "Recruit", "Corporal", "Sergeant", "Lieutenant", "Captain", "General"};

static int clanFriends[NET_MAX_FRIENDS], clanFriendCount;
static long clanSocialSeen = -1;

static int clanOrder(const void* a, const void* b) {
	const NetFriend *x = &net.friends[*(const int*)a], *y = &net.friends[*(const int*)b];
	if (x->rank != y->rank) return y->rank - x->rank;
	char one[16], two[16];
	net_name_from_key(x->key, one, sizeof(one));
	net_name_from_key(y->key, two, sizeof(two));
	return strcasecmp(one, two);
}

static int clanTotal(int width) {
	(void)width;
	return (CLAN_SETTINGS + 1 + clanFriendCount) * CLAN_ROW_H;
}

static void updateClan(int width) {
	if (clanSocialSeen == net.socialVersion && pageTextSeen == net.ifaceVersion) return;
	clanSocialSeen = net.socialVersion;
	pageTextSeen = net.ifaceVersion;
	clanFriendCount = net.friendCount;
	for (int i = 0; i < clanFriendCount; i++) clanFriends[i] = i;
	qsort(clanFriends, (size_t)clanFriendCount, sizeof(int), clanOrder);
	scrollList(&pageScroll, pageScroll, PAGE_BOTTOM - PAGE_TOP, clanTotal(width));
	panelDirty = true;
}

static const char* clanRankName(int rank) {
	return CLAN_RANKS[rank < 0 || rank > 6 ? 0 : rank];
}

static void drawClan(u8* fb, int width) {
	int room = width - SCROLL_W - 4;
	for (int i = 0; i < CLAN_SETTINGS + 1 + clanFriendCount; i++) {
		int y = PAGE_TOP + i * CLAN_ROW_H - pageScroll;
		if (y <= PAGE_TOP - CLAN_ROW_H || y >= PAGE_BOTTOM) continue;
		if (i == CLAN_SETTINGS) {
			drawFontText(fb, width, &smallFont, clanFriendCount ? "Your friends and their ranks" : "Add friends to give them ranks here.", 6, y + 8, 255, 200, 60);
			continue;
		}
		char name[32], value[48];
		if (i < CLAN_SETTINGS) {
			snprintf(name, sizeof(name), "%s", CLAN_SETTING[i].name);
			pageText(CLAN_SETUP_SCREEN << 16 | CLAN_SETTING[i].component, value, sizeof(value));
		} else {
			const NetFriend* f = &net.friends[clanFriends[i - CLAN_SETTINGS - 1]];
			net_name_from_key(f->key, name, sizeof(name));
			snprintf(value, sizeof(value), "%s", clanRankName(f->rank));
		}
		skinCell(fb, width, 2, y + 1, room, CLAN_ROW_H - 2, SKIN_PLAIN);
		drawFitted(fb, width, &smallFont, name, 8, y + 6, room / 2 - 8, 255, 255, 255);
		drawFitted(fb, width, &smallFont, value, room / 2 + 4, y + 6, room / 2 - 8, 45, 225, 32);
	}
	drawPageHead(fb, width, "Clan Chat Setup");
	drawFontText(fb, width, &smallFont, "Press a line to change it.", 6, 22, 200, 190, 170);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, clanTotal(width));
}

// A row's choices come up as a menu, whether it is pressed or held.
static bool openClanMenu(int x, int y, int width) {
	int row = (y - PAGE_TOP + pageScroll) / CLAN_ROW_H;
	if (y < PAGE_TOP || x >= width - SCROLL_W || row < 0 || row == CLAN_SETTINGS || row > CLAN_SETTINGS + clanFriendCount) return false;
	menuCount = 0;
	menuSelected = 0;
	if (row == 0) {
		addEntry(ENTRY_PAGE, row, 155, 0, 0, "Set the name", "");
		addEntry(ENTRY_PAGE, row, 196, 0, 0, "Turn the chat off", "");
	} else if (row < CLAN_SETTINGS) {
		for (int i = CLAN_SETTING[row].from; i <= CLAN_SETTING[row].to; i++) addEntry(ENTRY_PAGE, row, CLAN_WHO[i].opcode, 0, 0, row == 4 && i == 0 ? "No-one" : CLAN_WHO[i].label, "");
	} else {
		char name[16];
		net_name_from_key(net.friends[clanFriends[row - CLAN_SETTINGS - 1]].key, name, sizeof(name));
		for (int i = 0; i < 7; i++) {
			addEntry(ENTRY_PAGE, row, i, 0, 0, CLAN_RANKS[i], name);
			menuEntries[menuCount - 1].nameRgb = 0xFFFFFF;
		}
	}
	addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
	menuOpen = true;
	panelDirty = true;
	return true;
}

static void pressClanCell(int x, int y, int width) {
	openClanMenu(x, y, width);
}

static void runClan(int row, int option) {
	if (row > CLAN_SETTINGS && row - CLAN_SETTINGS - 1 < clanFriendCount) net_friend_rank(&net, net.friends[clanFriends[row - CLAN_SETTINGS - 1]].key, option);
	else if (row >= 0 && row < CLAN_SETTINGS) net_if_option(&net, option, CLAN_SETUP_SCREEN, CLAN_SETTING[row].component, 65535);
	else return;
	actionsSent++;
}

// The Clan tab's own buttons.
static void pressClanSetup(void) {
	net_button(&net, CLAN_SCREEN, CLAN_SETUP_BUTTON);
	actionsSent++;
}

static bool lootShareOn(void) {
	return net.varps[CLAN_LOOTSHARE_VARP] != 0;
}

static void pressLootShare(void) {
	net_button(&net, CLAN_SCREEN, CLAN_LOOTSHARE_BUTTON);
	actionsSent++;
}

static void pressClanKick(void) {
	panelDirty = true;
	if (!net.clanName) snprintf(socialNote, sizeof(socialNote), "You are not in a clan chat");
	else if (net_clan_rank(&net) < net.clanMinKick) snprintf(socialNote, sizeof(socialNote), "Your rank may not kick here");
	else if (!socialChosen) snprintf(socialNote, sizeof(socialNote), "Choose a name first");
	else {
		net_clan_kick(&net, socialChosen);
		actionsSent++;
		socialNote[0] = 0;
	}
}
