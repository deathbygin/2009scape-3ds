// Reporting someone, from the bar over the chat. The name is typed first, and then a rule is picked from the list, which
// has the wording of the original's window. It is only on this side until a rule is pressed.

#define REPORT_RULES 12
#define REPORT_ROW_H 25

static const struct {
	int number; // as the server counts them
	const char* text;
} REPORT_LIST[REPORT_RULES] = {
	{1, "Offensive language"}, {2, "Item scamming"}, {3, "Password scamming"}, {4, "Bug abuse"}, {5, "Jagex staff impersonation"},
	{6, "Account sharing / trading"}, {7, "Macroing"}, {8, "Multiple logging in"}, {9, "Encouraging others to break rules"},
	{11, "Advertising / website"}, {12, "Real world item trading"}, {13, "Asking for personal details"},
};

static bool reportOpen = false, reportMute = false;
static char reportName[16];

static void closeReport(void) {
	reportOpen = false;
	panelDirty = true;
}

static void pressReportOpen(void) {
	char name[16];
	panelDirty = true;
	if (!askForText("Who to report", name, sizeof(name), 12)) return;
	uint64_t key = net_name_key(name);
	if (!key) return;
	net_name_from_key(key, reportName, sizeof(reportName));
	reportOpen = true;
	reportMute = false;
}

static void updateReport(int width) {
	(void)width;
}

static int reportTotal(int width) {
	(void)width;
	return REPORT_RULES * REPORT_ROW_H;
}

static void drawReport(u8* fb, int width) {
	int room = width - SCROLL_W - 4;
	for (int i = 0; i < REPORT_RULES; i++) {
		int y = PAGE_TOP + i * REPORT_ROW_H - pageScroll;
		if (y <= PAGE_TOP - REPORT_ROW_H || y >= PAGE_BOTTOM) continue;
		skinCell(fb, width, 2, y + 1, room, REPORT_ROW_H - 2, SKIN_PLAIN);
		drawFitted(fb, width, &smallFont, REPORT_LIST[i].text, 8, y + 6, room - 10, 255, 255, 255);
	}
	skinPanel(fb, width, 0, 0, width, PAGE_TOP - 1);
	skinRule(fb, width, PAGE_TOP - 2);
	char title[48];
	snprintf(title, sizeof(title), "Report %s", reportName);
	drawFitted(fb, width, &overheadFont, title, 6, 3, width - CLOSE_W - 14, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
	if (net.rights > 0) drawBoxButton(fb, width, 4, PAGE_BUTTON_Y, 200, PAGE_BUTTON_H, reportMute ? "Mute for 48 hours: ON" : "Mute for 48 hours: OFF", reportMute);
	else drawFitted(fb, width, &smallFont, "Which rule did they break?", 6, PAGE_BUTTON_Y + 1, width - 12, 255, 255, 255);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, reportTotal(width));
}

static void pressReport(int x, int y, int width) {
	(void)width;
	if (net.rights <= 0 || y < PAGE_BUTTON_Y || y >= PAGE_BUTTON_Y + PAGE_BUTTON_H || x < 4 || x >= 204) return;
	reportMute = !reportMute;
	panelDirty = true;
}

static void pressReportCell(int x, int y, int width) {
	int at = (y - PAGE_TOP + pageScroll) / REPORT_ROW_H;
	if (y < PAGE_TOP || x >= width - SCROLL_W || at < 0 || at >= REPORT_RULES) return;
	chatReportHook(reportName, REPORT_LIST[at].number, reportMute);
	closeReport();
}
