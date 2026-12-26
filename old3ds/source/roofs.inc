// Leaves out the floors above a building the player is in, or that stands between them and the camera.

static RoofMap* roofMap; // for the map on screen
static u8 (*roofHidden)[SCENE_SIZE][SCENE_SIZE];
static bool roofAny = false, roofStale = true, roofsKept = false; // kept is for comparisons in the self-test
static long roofSearches = 0;
#define PREF_COUNT 24
#define PREF_HINT_FOLDED 23 // ours: the box with hints is folded down to its tab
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

static int furnitureFloor = SCENE_LEVELS - 1; // that of the floors above this one is left out
static bool furnitureKept = false; // for comparisons in the self-test

// The same for something that is not part of the map's own triangles.
static bool furnitureHides(int level, int x, int y, int layer) {
	return layer == 2 && !furnitureKept && mesh_furniture(&scene.terrain, level, x, y, 10) && mesh_floor(&scene.terrain, level, x, y) > furnitureFloor;
}

static void roofUpdate(float eyeX, float eyeZ) {
	static int seen[7];
	float x = online ? playerViewX : targetX, z = online ? playerViewZ : targetZ;
	int now[7] = {(int)floorf(x) + mapShiftX, (int)floorf(-z) + mapShiftY, (int)floorf(eyeX) + mapShiftX, (int)floorf(-eyeZ) + mapShiftY,
		online ? net.plane & 3 : 0, cameraTilt() < 310.0f * (float)M_PI / 1024.0f, camera.locked ? SCENE_LEVELS - 1 : online ? net.plane & 3 : 0};
	furnitureFloor = now[6];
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
	const u32 furniture = furnitureKept || now[6] >= SCENE_LEVELS - 1 ? 0 : 0xFFFFFFFFu << (16 + 4 * (now[6] + 1)); // of the floors above the player
	for (u32 i = 0; i < chunkCount; i++) {
		int baseX = (int)(mesh.chunks[i].sector % MESH_SECTOR_GRID) * 8, baseY = (int)(mesh.chunks[i].sector / MESH_SECTOR_GRID) * 8;
		for (int n = 0; n < 16; n++) {
			int cx = baseX + ((n & 1) | ((n >> 2 & 1) << 1)) * 2, cy = baseY + ((n >> 1 & 1) | ((n >> 3 & 1) << 1)) * 2;
			u32 gone = 0;
			for (int p = 4 * (now[4] + 1); p < SCENE_LEVELS * 4; p++) {
				int tx = cx + (p >> 1 & 1), ty = cy + (p & 1);
				if (tx < SCENE_SIZE && ty < SCENE_SIZE && roofHidden[p >> 2][tx][ty] && mesh.parts) gone |= 1u << p;
			}
			if (gone) roofAny = true;
			gone |= gone << 16 | furniture;
			if (!mesh.parts) gone = 0;
			else { // where nothing is there to leave out, the cell stays one draw
				const uint16_t* ends = mesh.parts[i][n];
				for (u32 left = gone; left; left &= left - 1) {
					int p = __builtin_ctz(left);
					if (ends[p] == (p ? ends[p - 1] : 0) && !mesh.chunks[i].runCount) gone &= ~(1u << p);
				}
			}
			chunks[i].gone[n] = gone;
		}
	}
	roofSearches++;
	double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	if (ms > roofMsMax) roofMsMax = ms;
}
