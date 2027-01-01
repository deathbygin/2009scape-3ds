// What the newer pages share: which one is open, and what each does for the frame in store.inc.

typedef struct {
	void (*update)(int width);
	void (*draw)(u8* fb, int width);
	int (*total)(int width);                      // the height of its list, or NULL if it has none
	void (*press)(int x, int y, int width);       // above the list
	void (*cell)(int x, int y, int width);
	bool (*menu)(int x, int y, int width);        // NULL if nothing in it has more than one option
	void (*run)(int row, int option);             // a choice from that menu
	void (*close)(void);                          // NULL to close it as any other window
} PageType;

static const PageType PAGE_TYPES[] = {
	[PAGE_QUICK - PAGE_QUICK] = {updateQuick, drawQuick, quickTotal, pressQuick, pressQuickCell, NULL, NULL, closeQuick},
	[PAGE_CLAN - PAGE_QUICK] = {updateClan, drawClan, clanTotal, NULL, pressClanCell, openClanMenu, runClan, NULL},
	[PAGE_SETS - PAGE_QUICK] = {updateMarket, drawMarket, marketTotal, pressMarket, pressMarketCell, openMarketMenu, runMarket, NULL},
	[PAGE_GUIDE - PAGE_QUICK] = {updateMarket, drawMarket, marketTotal, NULL, pressMarketCell, NULL, runMarket, NULL},
	[PAGE_COLLECT - PAGE_QUICK] = {updateMarket, drawMarket, marketTotal, NULL, pressMarketCell, openMarketMenu, runMarket, NULL},
	[PAGE_MAP - PAGE_QUICK] = {updateWorldMap, drawWorldMap, NULL, pressWorldMap, NULL, NULL, NULL, closeWorldMap},
	[PAGE_REPORT - PAGE_QUICK] = {updateReport, drawReport, reportTotal, pressReport, pressReportCell, NULL, NULL, closeReport},
	[PAGE_GRAPHICS - PAGE_QUICK] = {updateSettings, drawSettings, NULL, pressSettings, NULL, NULL, NULL, NULL},
	[PAGE_AUDIO - PAGE_QUICK] = {updateSettings, drawSettings, NULL, pressSettings, NULL, NULL, NULL, NULL},
	[PAGE_HOUSE - PAGE_QUICK] = {updateSettings, drawSettings, NULL, pressSettings, NULL, NULL, NULL, NULL},
	[PAGE_STATS - PAGE_QUICK] = {updateStats, drawBonuses, statsTotal, pressBonuses, pressStatsCell, openStatsMenu, runStats, NULL},
	[PAGE_DEATH - PAGE_QUICK] = {updateDeath, drawDeath, deathTotal, NULL, pressDeathCell, NULL, NULL, NULL},
	[PAGE_CONTROLS - PAGE_QUICK] = {updateReport, drawControls, controlsTotal, NULL, pressControlsCell, NULL, NULL, closeControls},
	[PAGE_PLUGINS - PAGE_QUICK] = {updateReport, drawPlugins, pluginsTotal, NULL, pressPluginsCell, NULL, NULL, closePlugins},
	[PAGE_FEEDBACK - PAGE_QUICK] = {updateFeedback, drawFeedback, NULL, pressFeedback, NULL, NULL, NULL, closeFeedback},
	[PAGE_TILE - PAGE_QUICK] = {updateTilePage, drawTilePage, tilePageTotal, NULL, pressTileCell, NULL, NULL, closeTilePage},
};

static const PageType* pageType(void) {
	return pageKind >= PAGE_QUICK ? &PAGE_TYPES[pageKind - PAGE_QUICK] : NULL;
}

static bool pageHasType(void) {
	return pageKind >= PAGE_QUICK;
}

static void pageTypeUpdate(int width) {
	pageType()->update(width);
}

static void pageTypeDraw(u8* fb, int width) {
	pageType()->draw(fb, width);
}

static bool pageTypeScrolls(void) {
	return pageType()->total != NULL;
}

static int pageTypeTotal(int width) {
	return pageTypeScrolls() ? pageType()->total(width) : 0;
}

static void pageTypeCell(int x, int y, int width) {
	if (pageType()->cell) pageType()->cell(x, y, width);
}

static bool pageTypeMenu(int x, int y, int width) {
	return pageType()->menu && pageType()->menu(x, y, width);
}

static void pageTypeRun(int row, int option) {
	if (pageType()->run) pageType()->run(row, option);
}

static void pageTypePress(int x, int y, int width) {
	if (pageType()->press) pageType()->press(x, y, width);
}

static void pageTypeClose(void) {
	if (pageType()->close) {
		pageType()->close();
		return;
	}
	net_close_modal(&net);
	actionsSent++;
}

static bool pageScreenKnown(int id) {
	return id == CLAN_SETUP_SCREEN || id == SETS_SCREEN || id == SETS_BAG_SCREEN || id == GUIDE_SCREEN || id == COLLECT_SCREEN || id == WORLD_MAP_SCREEN
		|| (!settingsAsWindows && (id == GRAPHICS_SCREEN || id == AUDIO_SCREEN || id == HOUSE_SCREEN || id == STATS_SCREEN || id == STATS_BAG_SCREEN || id == DEATH_SCREEN));
}

// The server does not open quick chat or a report, so anything else goes in front of those.
static int pageKindOpen(int older) {
	int kind = worldMapOpen() ? PAGE_MAP : older != PAGE_NONE ? older : net_interface_is_open(&net, CLAN_SETUP_SCREEN) ? PAGE_CLAN : net_interface_is_open(&net, SETS_SCREEN) ? PAGE_SETS
		: net_interface_is_open(&net, GUIDE_SCREEN) ? PAGE_GUIDE : net_interface_is_open(&net, COLLECT_SCREEN) ? PAGE_COLLECT : settingsAsWindows ? PAGE_NONE
		: net_interface_is_open(&net, GRAPHICS_SCREEN) ? PAGE_GRAPHICS : net_interface_is_open(&net, AUDIO_SCREEN) ? PAGE_AUDIO : net_interface_is_open(&net, STATS_SCREEN) ? PAGE_STATS
		: net_interface_is_open(&net, DEATH_SCREEN) ? PAGE_DEATH : net_interface_is_open(&net, HOUSE_SCREEN) ? PAGE_HOUSE : PAGE_NONE;
	if (kind != PAGE_NONE) quickOpen = reportOpen = controlsOpen = pluginsOpen = feedbackOpened = tilePageOpen = false;
	return kind != PAGE_NONE ? kind : tilePageOpen ? PAGE_TILE : feedbackOpened ? PAGE_FEEDBACK : pluginsOpen ? PAGE_PLUGINS : controlsOpen ? PAGE_CONTROLS : reportOpen ? PAGE_REPORT : quickOpen ? PAGE_QUICK : kind;
}
