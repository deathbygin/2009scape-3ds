// Leaves out the floors above a building the player is in, or that stands between them and the camera.

static RoofMap* roofMap; // for the map on screen
static u8 (*roofHidden)[SCENE_SIZE][SCENE_SIZE];
static bool roofAny = false, roofStale = true, roofsKept = false; // kept is for comparisons in the self-test
static long roofSearches = 0;
#define PREF_COUNT 119
#define PREF_HINT_FOLDED 23 // ours: the box with hints is folded down to its tab
// Also ours, from the Controls page. Each is 0 for how it is at first.
#define PREF_LEFTPAW 24   // Swap on the left and Chat on the right, instead of the other way round
#define PREF_NO_SWAP 25   // no Swap button on the game
#define PREF_NO_HEALTH 26 // no hitpoints on the game
#define PREF_NO_PRAYER 27 // no prayer points on the game
// 28 was whether L and R go through the tabs, which every button can be set to do now
#define PREF_SLAYER 29    // the first of the plugins, which are all off at first
#define PREF_XP_DROPS 30
#define PREF_XP_TOTAL 31
#define PREF_GLOBES 32
#define PREF_CLUES 33
#define PREF_DEAR 34
#define PREF_ATTACK 35
#define PREF_WORTH 36
#define PREF_DROP 37
#define PREF_REPLY 38
#define PREF_GROUND 39
#define PREF_GROUND_PRICE 40
#define PREF_NAMES 41
// The settings of each plugin. 0 is how it is at first.
#define PREF_SLAYER_SHOW 42
#define PREF_XP_SPEED 43
#define PREF_TOTAL_COUNT 44
#define PREF_GLOBE_STAY 45
#define PREF_GLOBE_MANY 46
#define PREF_CLUE_SHORT 47
#define PREF_DEAR_COLOUR 48
#define PREF_ATTACK_WITHIN 49
#define PREF_WORTH_PRICE 50
#define PREF_WORTH_NO_COINS 51
#define PREF_DROP_ONCE 52
#define PREF_REPLY_WITH 53
#define PREF_GROUND_LINES 54
#define PREF_GROUND_MANY 55
#define PREF_NAMES_WHO 56
#define PREF_NAMES_MANY 57
#define PREF_NAMES_SELF 58
#define PREF_STATUS 59       // a plugin as well
#define PREF_STATUS_CLOCK 60
#define PREF_STATUS_BATTERY 61
#define PREF_FPS 62          // the most frames a second, or 0 for no limit
#define FPS_LEAST 10
#define FPS_MOST 60          // what the screens show
#define PREF_CURSOR 63       // how fast the cursor goes, in percent of the slider, or 0 for how it is at first
#define CURSOR_USUAL 65
#define CURSOR_LEAST 10      // so that it cannot be left standing still
#define CURSOR_STEP 5
#define PREF_DRAG_VIEW 64    // the stylus turns and tilts the view when it is dragged over the game
#define PREF_CAMERA 65       // how fast the buttons turn and tilt the view, in percent, or 0 for how it is at first
#define CAMERA_SPEED_USUAL 100
#define CAMERA_SPEED_MOST 200
#define PREF_NO_ACTION 66    // no line in the corner of the game that says what a press would do
#define PREF_OUTLINE 67      // a plugin as well. The next three go by group, and so do the colours, which are one more than the one chosen
#define PREF_OUTLINE_NO_NPCS 68
#define PREF_OUTLINE_NO_ENEMIES 69
#define PREF_OUTLINE_NO_PLAYERS 70
#define PREF_OUTLINE_COLOUR 71
#define PREF_OUTLINE_WIDTH 74
#define PREF_BARS 75         // a plugin as well
#define PREF_BARS_HEIGHT 76
#define PREF_BARS_COLOUR 77
#define PREF_BARS_HELD 78
#define PREF_BARS_PAST_99 79
#define PREF_BARS_DARKEN 80
#define PREF_TILES 81        // a plugin as well. Then five switches, six colours, as above, and six for how the inside is filled, by group
#define PREF_TILE_NO_OWN 82
#define PREF_TILE_COLOUR 87
#define PREF_TILE_INSIDE 93
#define PREF_TILE_WIDTH 99
#define PREF_TILE_NO_MENU 100
#define PREF_METRO 101       // a plugin as well
#define PREF_METRO_NO_VISUAL 102
#define PREF_METRO_STYLE 103 // a box, or numbers
#define PREF_METRO_WHERE 104 // the game, the panel or both
#define PREF_METRO_COUNT 105 // 2 to 24, or 0 for how it is at first, and so is PREF_METRO_BEAT
#define PREF_METRO_COLOUR 106 // four, as above
#define PREF_METRO_FIXED 110
#define PREF_METRO_SOUND 111
#define PREF_METRO_BEAT 112
#define PREF_METRO_VOLUME 113
#define PREF_METRO_X 114     // where it is on the game and then on the panel, across and down, each one more
#define PREF_KICK 118        // a plugin as well
static int prefs[PREF_COUNT]; // in prefs.inc
static double roofMsMax = 0;

static bool roofInit(void) {
	roofMap = calloc(1, sizeof(RoofMap));
	mapJob->roof = calloc(1, sizeof(RoofMap));
	roofHidden = calloc(1, sizeof(RoofHidden));
	return roofMap && mapJob->roof && roofHidden;
}

// In the tiles of the map on screen. level is as stored, so under a bridge it is one more than the floor.
static bool roofHides(int level, int x, int y) {
	if (!roofAny || x < 0 || y < 0 || x >= SCENE_SIZE || y >= SCENE_SIZE) return false;
	return roofHidden[mesh_floor(&scene.terrain, level, x, y)][x][y] != 0;
}

static void roofUpdate(float eyeX, float eyeZ) {
	static int seen[6];
	float x = online ? playerViewX : targetX, z = online ? playerViewZ : targetZ;
	int now[6] = {(int)floorf(x) + mapShiftX, (int)floorf(-z) + mapShiftY, (int)floorf(eyeX) + mapShiftX, (int)floorf(-eyeZ) + mapShiftY,
		online ? net.plane & 3 : 0, cameraTilt() < 310.0f * (float)M_PI / 1024.0f};
	if (camera.locked) {
		// The original then only opens up what the camera itself is inside.
		now[0] = now[2];
		now[1] = now[3];
		now[5] = 0;
		if (camera.height - (int)(groundHeight(net.plane, eyeX, -eyeZ) * 128.0f) >= 800) now[4] = SCENE_LEVELS - 1;
	}
	if (roofsKept || prefs[21]) now[4] = SCENE_LEVELS - 1; // nothing is above the top floor
	if (!roofStale && memcmp(seen, now, sizeof(seen)) == 0) return;
	u64 tick = svcGetSystemTick();
	memcpy(seen, now, sizeof(seen));
	roofStale = false;
	roof_find(roofMap, &scene.terrain, now[4], now[0], now[1], now[2], now[3], now[5], roofHidden);
	if (!prefs[2] || !prefs[3]) for (int l = now[4] + 1; l < SCENE_LEVELS; l++) memset(roofHidden[l], 1, sizeof(roofHidden[l])); // only the floor the player is on
	roofAny = false;
	for (u32 i = 0; i < chunkCount; i++) {
		int baseX = (int)(mesh.chunks[i].sector % MESH_SECTOR_GRID) * 8, baseY = (int)(mesh.chunks[i].sector / MESH_SECTOR_GRID) * 8;
		for (int n = 0; n < 16; n++) {
			int cx = baseX + ((n & 1) | ((n >> 2 & 1) << 1)) * 2, cy = baseY + ((n >> 1 & 1) | ((n >> 3 & 1) << 1)) * 2;
			u32 gone = 0;
			for (int p = 4 * (now[4] + 1); p < SCENE_LEVELS * 4; p++) {
				int tx = cx + (p >> 1 & 1), ty = cy + (p & 1);
				if (tx < SCENE_SIZE && ty < SCENE_SIZE && roofHidden[p >> 2][tx][ty] && mesh.parts) gone |= 1u << p;
			}
			chunks[i].gone[n] = (u16)gone;
			if (gone) roofAny = true;
		}
	}
	roofSearches++;
	double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	if (ms > roofMsMax) roofMsMax = ms;
}
