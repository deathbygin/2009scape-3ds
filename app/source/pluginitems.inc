// What the plugins change about items in the lists of what can be done.

// ---- Clue Levels, after IdentifyClueScrolls by bushtail ----

// Each ends with a 0. They are the same as the server's own.
static const u16 CLUE_LEVELS[3][60] = {
	{
		2679, 2680, 2682, 2684, 2685, 2689, 2690, 2691, 2695, 2696, 2697, 2698, 2702, 2703, 2707, 2708, 2711, 2716, 2719, 2722,
		2725, 2729, 2731, 2733, 2735, 2737, 2745, 2785, 2786, 2788, 2790, 2792, 2805, 0
	}, {
		2677, 2678, 2686, 2687, 2688, 2692, 2693, 2694, 2699, 2700, 2704, 2705, 2712, 2723, 2739, 2743, 2747, 2776, 2778, 2780,
		2793, 2794, 2796, 2801, 2803, 2807, 2809, 2811, 2813, 2815, 2817, 2819, 2821, 2823, 2825, 2827, 2829, 2833, 2839, 2841,
		2849, 2851, 2853, 2855, 2857, 2858, 3490, 3491, 3492, 3493, 3494, 3495, 3496, 3497, 3499, 3500, 0
	}, {
		2681, 2701, 2706, 2710, 2713, 2741, 2773, 2774, 2782, 2783, 2797, 2799, 2831, 2835, 2843, 2845, 2856, 3498, 3501, 3502,
		3503, 3504, 3505, 3506, 3507, 3508, 3509, 3510, 3512, 3513, 3514, 3515, 3516, 3518, 3520, 3522, 3524, 3525, 0
	},
};

static int clueLevel(int id) {
	for (int level = 0; level < 3; level++) for (const u16* clue = CLUE_LEVELS[level]; *clue; clue++) if (*clue == id) return level;
	return -1;
}

// ---- Valuable Items, after MiniMenuQOL by Ceikry ----

static int dearLeast = 1000; // typed in its settings
static const u32 DEAR_RGB[4] = {0xCDD162, 0x66FF66, 0x66B2FF, 0xFF66B2};

// What an item is called in a list of what can be done with it, and for addEntry its colour. Good until the next call.
static const char* itemListName(const ObjDef* d) {
	static char name[64];
	static const char* const LEVELS[3] = {"easy", "medium", "hard"}, * const SHORT[3] = {"E", "M", "H"};
	itemListLast = NULL;
	if (!d || !d->name) return d ? "" : "Item";
	bool dear = prefs[PREF_DEAR] && d->cost >= dearLeast;
	int level = prefs[PREF_CLUES] ? clueLevel(d->id) : -1;
	const char* called = d->name;
	if (level >= 0) {
		snprintf(name, sizeof(name), "%s (%s)", d->name, prefs[PREF_CLUE_SHORT] ? SHORT[level] : LEVELS[level]);
		called = name;
	}
	if (dear) {
		itemListLast = called;
		itemListRgb = DEAR_RGB[prefs[PREF_DEAR_COLOUR] & 3];
	}
	return called;
}
