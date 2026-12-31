// The Friends and Ignore tabs. Each is a list of names with two buttons. A row press only chooses a name,
// so Delete is always two deliberate presses, and adding one types a name on the 3DS keyboard.

// A sprite as runs of one colour, so it can be drawn without textures.
typedef struct {
	int8_t x, y;
	uint8_t length, r, g, b;
} SpriteRun;

typedef struct {
	SpriteRun* runs;
	int count, width, height;
} RunSprite;

#define FRIENDS_INTERFACE 550
#define FRIENDS_TITLE (FRIENDS_INTERFACE << 16 | 3)
#define SOCIAL_BAR 24
// Text over as many lines as it needs, in the middle. Returns how many. Without a screen it only counts them.
static int drawFontLines(u8* fb, int width, const GameFont* f, int centre, int top, int room, const char* text, u8 r, u8 g, u8 b);
static GameFont overheadFont;

#define SOCIAL_BOTTOM (CONTENT_BOTTOM - SOCIAL_BAR)

typedef struct {
	uint64_t key;
	char name[16];
	char where[24];
	bool online;
} SocialRow;

static SocialRow socialRows[NET_MAX_FRIENDS];
static int socialCount, socialScroll, socialTab = -1;
static uint64_t socialChosen;
static long socialSeen = -1;
static char socialNote[NET_CHAT_TEXT];
static void typingBegin(void); // in online.inc
static void typingEnd(void);
static SwkbdButton keyboardShow(SwkbdState* keyboard, char* out, size_t size);
static void feedbackPlain(const char* text, char* out, size_t size);
#define KEYBOARD_MOST 100 // letters, more than any question here takes
static const char* testKeyboardText = NULL; // the automatic test cannot type
static int testKeyboardMs = 0; // how long it seems to take
static const char* testKeyboardNext = NULL;

static bool socialTabShown(void) {
	return panelTab == TAB_FRIENDS || panelTab == TAB_IGNORE || panelTab == TAB_CLAN;
}

static void resetSocial(void) {
	socialCount = socialScroll = 0;
	socialTab = -1;
	socialSeen = -1;
	socialChosen = 0;
	socialNote[0] = 0;
}

static void rebuildSocial(void) {
	socialCount = 0;
	bool chosenStillThere = false;
	if (panelTab == TAB_CLAN) {
		for (int i = 0; i < net.clanCount; i++) {
			const NetFriend* m = &net.clan[i];
			SocialRow* row = &socialRows[socialCount++];
			row->key = m->key;
			net_name_from_key(m->key, row->name, sizeof(row->name));
			row->online = true;
			snprintf(row->where, sizeof(row->where), "%s", m->worldName);
			if (row->key == socialChosen) chosenStillThere = true;
		}
	} else if (panelTab == TAB_IGNORE) {
		for (int i = 0; i < net.ignoreCount; i++) {
			SocialRow* row = &socialRows[socialCount++];
			row->key = net.ignores[i];
			net_name_from_key(row->key, row->name, sizeof(row->name));
			row->where[0] = 0;
			row->online = false;
			if (row->key == socialChosen) chosenStillThere = true;
		}
	} else {
		// Those online come first, as in the original.
		for (int pass = 0; pass < 2; pass++) {
			for (int i = 0; i < net.friendCount; i++) {
				const NetFriend* f = &net.friends[i];
				if ((f->world > 0) != (pass == 0)) continue;
				SocialRow* row = &socialRows[socialCount++];
				row->key = f->key;
				net_name_from_key(f->key, row->name, sizeof(row->name));
				row->online = f->world > 0;
				if (row->online && f->worldName[0]) snprintf(row->where, sizeof(row->where), "%s", f->worldName);
				else snprintf(row->where, sizeof(row->where), "%s", row->online ? "Online" : "Offline");
				if (row->key == socialChosen) chosenStillThere = true;
			}
		}
	}
	if (!chosenStillThere) socialChosen = 0;
}

static void updateSocial(void) {
	if (!socialTabShown() || !mapVisible()) return;
	if (socialTab != panelTab) {
		socialTab = panelTab;
		socialScroll = 0;
		socialChosen = 0;
		socialNote[0] = 0;
		socialSeen = -1;
	}
	if (socialSeen == net.socialVersion) return;
	socialSeen = net.socialVersion;
	rebuildSocial();
	panelDirty = true;
}

static void drawSocial(u8* fb, int width) {
	const char* title = panelTab == TAB_IGNORE ? "Ignore List" : panelTab == TAB_CLAN ? "Clan Chat" : "Friends List";
	char plain[48];
	if (panelTab == TAB_CLAN && net.clanOwner) {
		char name[16];
		net_name_from_key(net.clanName, name, sizeof(name));
		snprintf(plain, sizeof(plain), "Talking in: %s", name);
		title = plain;
	}
	const char* server = panelTab == TAB_FRIENDS ? net_component_text(&net, FRIENDS_TITLE) : NULL;
	if (server) {
		plainText(server, plain, sizeof(plain));
		title = plain;
	}
	drawHeadingMiddle(fb, width, CONTENT_TOP + 3, title);
	if (socialCount == 0) {
		const char* text = panelTab == TAB_CLAN ? "Not in a clan chat" : panelTab == TAB_FRIENDS && net.friendState != 2 ? "Loading..." : "Nobody listed";
		drawText(fb, width, (width - textWidth(text)) / 2, 100, text, 200, 190, 170);
	}
	for (int i = 0; i < socialCount; i++) {
		const SocialRow* row = &socialRows[i];
		int y = QUEST_LIST_TOP + i * QUEST_ROW_H - socialScroll;
		if (y < QUEST_LIST_TOP || y + QUEST_ROW_H > SOCIAL_BOTTOM) continue;
		if (row->key == socialChosen) skinCell(fb, width, 4, y, width - SCROLL_W - 6, QUEST_ROW_H, SKIN_LIT);
		drawText(fb, width, 8, y + 3, row->name, 255, 255, 255);
		if (row->where[0]) {
			int x = width - SCROLL_W - 6 - textWidth(row->where);
			drawText(fb, width, x, y + 3, row->where, row->online ? 0 : 255, row->online ? 255 : 0, 0);
		}
	}
	if (socialCount * QUEST_ROW_H > SOCIAL_BOTTOM - QUEST_LIST_TOP) drawScrollBar(fb, width, QUEST_LIST_TOP, SOCIAL_BOTTOM, socialScroll, socialCount * QUEST_ROW_H);
	if (socialNote[0]) {
		int lines = drawFontLines(NULL, width, &overheadFont, width / 2, 0, width - 12, socialNote, 0, 0, 0), high = lines * overheadFont.lineHeight + 2;
		skinShade(fb, width, 0, SOCIAL_BOTTOM - high, width, high);
		drawFontLines(fb, width, &overheadFont, width / 2, SOCIAL_BOTTOM - high + 1, width - 12, socialNote, 255, 255, 120);
	}
}

// Asks for text, up to limit letters. Returns false if the keyboard was cancelled.
static bool askForText(const char* hint, char* out, size_t size, int limit) {
	if (testKeyboardText) {
		if (testKeyboardMs) {
			typingBegin();
			svcSleepThread(testKeyboardMs * 1000000ll);
			typingEnd();
		}
		snprintf(out, size, "%s", testKeyboardText);
		testKeyboardText = testKeyboardNext;
		testKeyboardNext = NULL;
		return true;
	}
	// Not QWERTY: that one locks the page with symbols, and then some consoles have no way to type the "::" of a command.
	static char typed[KEYBOARD_MOST * 3 + 1]; // UTF-8, up to three bytes for a letter
	SwkbdState keyboard;
	swkbdInit(&keyboard, SWKBD_TYPE_WESTERN, 2, limit < KEYBOARD_MOST ? limit : KEYBOARD_MOST);
	swkbdSetHintText(&keyboard, hint);
	swkbdSetValidation(&keyboard, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
	typed[0] = 0;
	if (keyboardShow(&keyboard, typed, sizeof(typed)) != SWKBD_BUTTON_CONFIRM) return false;
	feedbackPlain(typed, out, size); // the game has one byte for a letter
	return true;
}

static void pressSocialAdd(void) {
	char name[16];
	bool ignore = panelTab == TAB_IGNORE;
	if (panelTab == TAB_CLAN && net.clanOwner) {
		net_clan_join(&net, 0);
		actionsSent++;
		return;
	}
	bool typed = askForText(panelTab == TAB_CLAN ? "Whose chat to join" : ignore ? "Name to ignore" : "Name of friend", name, sizeof(name), 12);
	panelDirty = true;
	if (!typed) return;
	uint64_t key = net_name_key(name);
	if (panelTab == TAB_CLAN) {
		net_clan_join(&net, key);
		actionsSent++;
		return;
	}
	if (key == 0) return;
	int result = ignore ? net_add_ignore(&net, key) : net_add_friend(&net, key);
	// The chat has the reason too, but it is not in sight from here.
	snprintf(socialNote, sizeof(socialNote), "%s", result ? net.chat[(net.chatVersion - 1) % NET_CHAT_LINES].text : "");
	if (result == 0) actionsSent++;
}

static void pressSocialDelete(void) {
	if (!socialChosen) {
		snprintf(socialNote, sizeof(socialNote), "Choose a name first");
		panelDirty = true;
		return;
	}
	if (panelTab == TAB_IGNORE) net_del_ignore(&net, socialChosen);
	else net_del_friend(&net, socialChosen);
	socialChosen = 0;
	socialNote[0] = 0;
	actionsSent++;
	panelDirty = true;
}

static void pressSocialRow(int y) {
	int row = (y - QUEST_LIST_TOP + socialScroll) / QUEST_ROW_H;
	if (y < QUEST_LIST_TOP || row < 0 || row >= socialCount) return;
	socialChosen = socialRows[row].key == socialChosen ? 0 : socialRows[row].key;
	socialNote[0] = 0;
	panelDirty = true;
}

// ---- chat ----

#define CHAT_TOP (CONTENT_TOP + 26)
#define CHAT_ROW_H 12
#define CHAT_ROWS 320
#define CHAT_COLUMNS 64
#define CHAT_TEXT_LIMIT 80

typedef struct {
	char text[CHAT_COLUMNS + 1];
	u8 r, g, b;
	char request[16]; // who to answer if this row is pressed, for a trade or a duel
	bool duel; // or a clan war, which is answered the same way
} ChatRow;

static ChatRow chatRows[CHAT_ROWS];
static int chatRowCount, chatScroll, chatWidth;
static long chatRead, chatFiltersSeen, chatFriendsSeen;

// The table for packing messages, which is the group named huffman in archive 10.
static void loadChatCodec(void) {
	chatRead = 0;
	chatRowCount = chatScroll = 0;
	if (js5_load_index(&world.cache, 10) != 0) return;
	uint32_t hash = 0;
	for (const char* c = "huffman"; *c; c++) hash = hash * 31 + (uint8_t)*c;
	const Js5Index* index = &world.cache.index[10];
	for (uint32_t g = 0; g < index->capacity; g++) {
		if (!index->groups[g].present || index->groups[g].nameHash != hash) continue;
		Js5Buffer group = {0, 0}, file = {0, 0};
		if (js5_read_group(&world.cache, 10, g, NULL, &group) != 0) return;
		int rc = js5_group_file(&world.cache.index[10], g, &group, 0, &file);
		free(group.data);
		if (rc == 0) {
			huffman_init(file.data, (int)file.size);
			free(file.data);
		}
		return;
	}
}

static void addChatRows(const char* text, u8 r, u8 g, u8 b, int room) {
	const char* at = text;
	while (*at && chatRowCount < CHAT_ROWS) {
		int length = textFits(at, (int)strlen(at), room, CHAT_COLUMNS);
		ChatRow* row = &chatRows[chatRowCount++];
		memcpy(row->text, at, (size_t)length);
		row->text[length] = 0;
		row->r = r;
		row->g = g;
		row->b = b;
		row->request[0] = 0;
		at += length;
		while (*at == ' ') at++;
	}
}

// Letters that stand for the crowns by a name: a moderator's, then an administrator's. The last only makes room.
#define CROWN_ROOM 5
static RunSprite* crownSprite(int letter);

// Messages between friends are set apart from the rest, if the player chose that.
static bool chatPrivate(const NetChat* line) {
	return line->kind == NET_CHAT_FROM || line->kind == NET_CHAT_TO || line->kind == NET_CHAT_LOGIN;
}

static bool chatSplit(void) {
	return net.varps[287] == 1;
}

// How a line reads and its colour, the same in the Chat panel and on the game screen.
static void chatLineText(const NetChat* line, char* plain, size_t plainSize, char* text, size_t size, u8* r, u8* g, u8* b) {
	char who[24];
	plainText(line->text, plain, plainSize);
	if (line->rights == 1 || line->rights == 2) snprintf(who, sizeof(who), "%c%c%s", line->rights, CROWN_ROOM, line->who);
	else snprintf(who, sizeof(who), "%s", line->who);
	if (line->kind == NET_CHAT_GAME) {
		snprintf(text, size, "%s", plain);
		*r = *g = *b = 255;
	} else if (line->kind == NET_CHAT_PUBLIC) {
		snprintf(text, size, "%s: %s", who, plain);
		*r = *g = 255;
		*b = 0;
	} else if (line->kind == NET_CHAT_TRADE || line->kind == NET_CHAT_DUEL) {
		snprintf(text, size, "%s %s", line->who, plain);
		*r = 255;
		*g = 0;
		*b = 255;
	} else if (line->kind == NET_CHAT_CLAN_WAR) {
		snprintf(text, size, "%s %s", line->who, plain);
		*r = 255;
		*g = 160;
		*b = 80;
	} else if (line->kind == NET_CHAT_FROM) {
		snprintf(text, size, "From %s: %s", who, plain);
		*r = 0;
		*g = *b = 255;
	} else if (line->kind == NET_CHAT_TO) {
		snprintf(text, size, "To %s: %s", line->who, plain);
		*r = 0;
		*g = *b = 200;
	} else if (line->kind == NET_CHAT_LOGIN) {
		snprintf(text, size, "%s", plain);
		*r = 255;
		*g = 82;
		*b = 86;
	} else {
		snprintf(text, size, "[Clan] %s: %s", who, plain);
		*r = 255;
		*g = *b = 170;
	}
}

static void rebuildChat(int width) {
	int room = width - SCROLL_W - 12;
	int height = SOCIAL_BOTTOM - CHAT_TOP, oldTotal = chatRowCount * CHAT_ROW_H;
	bool atEnd = chatScroll >= oldTotal - height;
	chatRowCount = 0;
	long first = net.chatVersion > NET_CHAT_LINES ? net.chatVersion - NET_CHAT_LINES : 0;
	for (long i = first; i < net.chatVersion; i++) {
		char plain[NET_CHAT_TEXT], text[NET_CHAT_TEXT + 32];
		u8 r, g, b;
		const NetChat* line = &net.chat[i % NET_CHAT_LINES];
		if (!net_chat_shown(&net, line)) continue;
		int before = chatRowCount;
		chatLineText(line, plain, sizeof(plain), text, sizeof(text), &r, &g, &b);
		addChatRows(text, r, g, b, room);
		if (line->kind == NET_CHAT_TRADE || line->kind == NET_CHAT_DUEL || line->kind == NET_CHAT_CLAN_WAR) for (int k = before; k < chatRowCount; k++) {
			snprintf(chatRows[k].request, sizeof(chatRows[k].request), "%s", line->who);
			chatRows[k].duel = line->kind != NET_CHAT_TRADE;
		}
	}
	int total = chatRowCount * CHAT_ROW_H;
	if (atEnd) chatScroll = total > height ? total - height : 0;
}

static void updateChat(void) {
	int width = gameOnBottom ? 400 : 320;
	if (panelTab != TAB_CHAT) return;
	if (chatRead == net.chatVersion && chatWidth == width && chatFiltersSeen == net.filterVersion && chatFriendsSeen == net.socialVersion) return;
	chatFiltersSeen = net.filterVersion;
	chatFriendsSeen = net.socialVersion;
	chatRead = net.chatVersion;
	chatWidth = width;
	rebuildChat(width);
	panelDirty = true;
}

static void drawChat(u8* fb, int width) {
	for (int i = 0; i < chatRowCount; i++) {
		const ChatRow* row = &chatRows[i];
		int y = CHAT_TOP + i * CHAT_ROW_H - chatScroll + 2;
		if (y < CHAT_TOP || y + 8 > SOCIAL_BOTTOM) continue;
		drawText(fb, width, 6, y, row->text, row->r, row->g, row->b);
		for (int k = 0, pen = 6; row->text[k]; pen += panelFont.advance[(u8)row->text[k++]]) {
			const RunSprite* crown = crownSprite((u8)row->text[k]);
			for (int j = 0; crown && j < crown->count; j++) {
				const SpriteRun* run = &crown->runs[j];
				for (int p = 0; p < run->length; p++) putPixel(fb, width, pen + run->x + p, y + 9 - crown->height + run->y, run->r, run->g, run->b);
			}
		}
	}
	drawScrollBar(fb, width, CHAT_TOP, SOCIAL_BOTTOM, chatScroll, chatRowCount * CHAT_ROW_H);
}

// A request to trade or duel is answered by asking back, which is what pressing it does in the original.
static void pressChatRow(int y) {
	int row = (y - CHAT_TOP - 2 + chatScroll) / CHAT_ROW_H;
	if (y < CHAT_TOP || row < 0 || row >= chatRowCount || !chatRows[row].request[0]) return;
	int option = -1;
	for (int i = 0; i < NET_PLAYER_OPTIONS; i++) if (strcasecmp(net.playerOptions[i], chatRows[row].duel ? "Challenge" : "Trade with") == 0) option = i;
	for (int i = 0; i < net.playerCount; i++) {
		const NetNpc* n = &net.players[i];
		if (strcasecmp(net.looks[n->index].name, chatRows[row].request) != 0) continue;
		if (option >= 0 && net_player_action(&net, option, n->index)) actionsSent++;
		return;
	}
}

// Each press goes on to the next, in the order of the original's menu. Only public chat can be hidden, which still shows
// it over heads.
static void pressChatFilter(int which) {
	int values[3] = {net.publicFilter, net.privateFilter, net.tradeFilter};
	values[which] = (values[which] + 1) % (which == 0 ? 4 : 3);
	net_set_filters(&net, values[0], values[1], values[2]);
	actionsSent++;
	panelDirty = true;
}

static void chatFiltersHook(int* values, int set) {
	if (set) {
		net_set_filters(&net, values[0], values[1], values[2]);
		return;
	}
	values[0] = net.publicFilter;
	values[1] = net.privateFilter;
	values[2] = net.tradeFilter;
}

static void chatReportHook(const char* name, int rule, int mute) {
	net_report(&net, net_name_key(name), rule, mute);
	actionsSent++;
}

// Takes "red:" and "wave:" and so on off the front, in that order, and says which they were.
static const char* chatStyle(const char* text, int* colour, int* effect) {
	static const char* const COLOURS[12] = {"yellow:", "red:", "green:", "cyan:", "purple:", "white:", "flash1:", "flash2:", "flash3:", "glow1:", "glow2:", "glow3:"};
	static const char* const EFFECTS[5] = {"wave:", "wave2:", "shake:", "scroll:", "slide:"};
	*colour = *effect = 0;
	for (int i = 0; i < 12; i++) {
		size_t n = strlen(COLOURS[i]);
		if (strncasecmp(text, COLOURS[i], n) != 0) continue;
		*colour = i;
		text += n;
		break;
	}
	for (int i = 0; i < 5; i++) {
		size_t n = strlen(EFFECTS[i]);
		if (strncasecmp(text, EFFECTS[i], n) != 0) continue;
		*effect = i + 1;
		text += n;
		break;
	}
	return text;
}

static void chatSay(const char* hint) {
	char text[CHAT_TEXT_LIMIT + 4];
	panelDirty = true;
	if (!askForText(hint, text, sizeof(text), CHAT_TEXT_LIMIT)) return;
	if (strncmp(text, "::", 2) == 0) net_command(&net, text + 2);
	else {
		int colour, effect;
		const char* words = chatStyle(text, &colour, &effect);
		net_chat_public(&net, words, colour, effect);
	}
	actionsSent++;
}

static void pressChatSay(void) {
	chatSay("Say");
}

static void sendPrivate(uint64_t key) {
	char text[CHAT_TEXT_LIMIT + 4], name[16], hint[32];
	for (int i = 0; i < net.friendCount; i++) {
		if (net.friends[i].key != key || net.friends[i].world > 0) continue;
		net_say(&net, "That player is currently offline.");
		snprintf(socialNote, sizeof(socialNote), "That player is currently offline.");
		panelDirty = true;
		return;
	}
	net_name_from_key(key, name, sizeof(name));
	snprintf(hint, sizeof(hint), "Message to %s", name);
	panelDirty = true;
	if (!askForText(hint, text, sizeof(text), CHAT_TEXT_LIMIT)) return;
	net_chat_private(&net, key, text);
	actionsSent++;
}

static void pressChatPrivate(void) {
	char name[16];
	panelDirty = true;
	if (askForText("Message who?", name, sizeof(name), 12)) sendPrivate(net_name_key(name));
}

// ---- Quick Reply, after TabReply by Ceikry ----

static char replyTo[16]; // whoever last sent a private message since logging in

// Looked for as the lines come, since a busy chat soon pushes them out.
static void replyUpdate(void) {
	static long seen;
	if (seen > net.chatVersion) seen = 0;
	if (seen < net.chatVersion - NET_CHAT_LINES) seen = net.chatVersion - NET_CHAT_LINES;
	for (; seen < net.chatVersion; seen++) {
		const NetChat* line = &net.chat[seen % NET_CHAT_LINES];
		if (line->kind == NET_CHAT_FROM) snprintf(replyTo, sizeof(replyTo), "%s", line->who);
	}
}

static void pressReply(void) {
	panelDirty = true;
	if (replyTo[0]) sendPrivate(net_name_key(replyTo));
	else net_say(&net, "Nobody has sent you a private message yet.");
}

static void pressSocialMessage(void) {
	if (socialChosen) {
		sendPrivate(socialChosen);
		return;
	}
	snprintf(socialNote, sizeof(socialNote), "Choose a name first");
	panelDirty = true;
}
