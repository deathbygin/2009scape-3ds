// What items go for on the Grand Exchange, from the same list as the client's own plugin uses. It is only got while
// Ground Items is on, or Inventory Value with its prices, as the game starts and at most once a day, and kept on the card.

#define PRICES_URL "https://cdn.2009scape.org/gedata/latest.json"
#define PRICES_FILE UPD_DIR "prices.bin"
#define PRICES_MARK 0x31435250u // PRC1
#define PRICES_MOST 16384

static bool pricesWanted(void) {
	return prefs[PREF_GROUND] || (prefs[PREF_WORTH] && prefs[PREF_WORTH_PRICE] == 1);
}

static u32 pricesToday(void) {
	return (u32)(time(NULL) / 86400);
}

// The file is the mark, the day and how many there are, and then each item's number and price, by number.
static void pricesFetch(CURL* curl, CURLM* multi) {
	u32 head[3] = {0};
	if (!pricesWanted()) return;
	FILE* f = fopen(PRICES_FILE, "rb");
	bool fresh = f && fread(head, 4, 3, f) == 3 && head[0] == PRICES_MARK && head[1] == pricesToday();
	if (f) fclose(f);
	if (fresh) return;
	char* text = malloc(UPD_ANSWER + 1);
	u32* list = malloc(PRICES_MOST * 8);
	if (text && list) {
		getMemory = (u8*)text;
		getEnd = UPD_ANSWER;
		int rc = updPull(curl, multi, PRICES_URL, UPD_PRICES);
		getMemory = NULL;
		text[rc == GET_DONE ? getAt : 0] = 0;
		u32 count = 0;
		long before = -1;
		for (const char* at = text; count < PRICES_MOST && (at = strstr(at, "\"item_id\":")); at++) {
			const char* price = strstr(at, "\"value\":");
			if (!price) break;
			long id = strtol(at + 10, NULL, 10);
			unsigned long value = strtoul(price + 8, NULL, 10);
			if (id <= before || id > 0xFFFF || value > 0x7FFFFFFF) continue; // they come in order, which finding them needs
			list[count * 2] = (u32)id;
			list[count++ * 2 + 1] = (u32)value;
			before = id;
		}
		updNote("prices", (long)count, rc);
		if (count) {
			head[0] = PRICES_MARK;
			head[1] = pricesToday();
			head[2] = count;
			f = fopen(PRICES_FILE, "wb");
			bool good = f && fwrite(head, 4, 3, f) == 3 && fwrite(list, 8, count, f) == count;
			if (f && fclose(f) != 0) good = false;
			if (f && !good) remove(PRICES_FILE);
		}
	}
	free(list);
	free(text);
}

// Before the big memory pools are filled. Without the plugin nothing is kept.
static void pricesLoad(void) {
	u32 head[3];
	groundMarksLoad();
	pluginNumbersLoad();
	tileMarksLoad();
	FILE* f = pricesWanted() ? fopen(PRICES_FILE, "rb") : NULL;
	if (!f) return;
	if (fread(head, 4, 3, f) == 3 && head[0] == PRICES_MARK && head[2] <= PRICES_MOST && (groundPrices = malloc(head[2] * 8)) != NULL) {
		if (fread(groundPrices, 8, head[2], f) == head[2]) groundPriceCount = (int)head[2];
	}
	fclose(f);
}
