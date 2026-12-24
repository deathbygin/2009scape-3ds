// What goes over the small map: symbols for banks, shops and so on, a dot for everyone and everything lying about, and
// the flag where the player is walking to. Ported from the client's MiniMap.render.

enum { DOT_ITEM, DOT_NPC, DOT_PLAYER, DOT_FRIEND, DOT_TEAM, DOT_CLAN, DOT_COUNT };

static Sprite mapSymbols[WORLDMAP_FUNCTIONS], mapDots[DOT_COUNT], mapFlag, mapCompass;
static int mapSymbolCount = 0;
static bool mapArtLoaded = false;
static int mapSymbolsShown = 0, mapDotsShown[DOT_COUNT]; // for the self-test

static void loadMapArt(void) {
	if (mapArtLoaded || js5_load_index(&world.cache, 8) != 0) return;
	mapArtLoaded = true;
	const Js5Index* index = &world.cache.index[8];
	int symbols = js5_find_group(index, "mapfunction"), dots = js5_find_group(index, "mapdots"), flag = js5_find_group(index, "mapflag"), compass = js5_find_group(index, "compass");
	if (symbols >= 0) mapSymbolCount = sprite_load_all(&world.cache, symbols, mapSymbols, WORLDMAP_FUNCTIONS);
	if (mapSymbolCount < 0) mapSymbolCount = 0;
	if (dots >= 0) sprite_load_all(&world.cache, dots, mapDots, DOT_COUNT);
	if (flag >= 0) sprite_load(&world.cache, flag, &mapFlag);
	if (compass >= 0) sprite_load(&world.cache, compass, &mapCompass);
}

// Turns with the map. Only a round part of the picture shows, as in the original.
static void drawCompass(u8* fb, int width) {
	const Sprite* s = &mapCompass;
	if (!s->pixels) return;
	float c = cosf(yaw), n = sinf(yaw);
	for (int py = -COMPASS_RADIUS; py <= COMPASS_RADIUS; py++) {
		for (int px = -COMPASS_RADIUS; px <= COMPASS_RADIUS; px++) {
			if (px * px + py * py > COMPASS_RADIUS * COMPASS_RADIUS) continue;
			int x = (int)floorf(s->width * 0.5f + px * c + py * n) - s->xOffset, y = (int)floorf(s->height * 0.5f - px * n + py * c) - s->yOffset;
			u32 p = x >= 0 && y >= 0 && x < s->innerWidth && y < s->innerHeight ? s->pixels[y * s->innerWidth + x] : 0;
			if (p >> 24 >= 128) putPixel(fb, width, COMPASS_X + px, COMPASS_Y + py, (u8)(p >> 16), (u8)(p >> 8), (u8)p);
		}
	}
}

// Upright, with its middle at a place measured in tiles from the player. Returns whether any of it can be seen.
static bool drawMapIcon(u8* fb, int width, const Sprite* s, float east, float north) {
	int px, py;
	if (!s->pixels || east * east + north * north > (MAP_RADIUS + 10) * (MAP_RADIUS + 10) / (MAP_PIXELS_PER_TILE * MAP_PIXELS_PER_TILE)) return false;
	tilesToMapPoint(east, north, &px, &py);
	px += s->xOffset - s->width / 2;
	py += s->yOffset - s->height / 2;
	bool any = false;
	for (int y = 0; y < s->innerHeight; y++) {
		for (int x = 0; x < s->innerWidth; x++) {
			u32 p = s->pixels[y * s->innerWidth + x];
			int atX = px + x, atY = py + y;
			if (p >> 24 < 128 || atX * atX + atY * atY > MAP_RADIUS * MAP_RADIUS) continue;
			putPixel(fb, width, MAP_CENTRE_X + atX, MAP_CENTRE_Y + atY, (u8)(p >> 16), (u8)(p >> 8), (u8)p);
			any = true;
		}
	}
	return any;
}

// The colour of a cape in the Wilderness and Castle Wars. The last thing worn that has one decides, as in the original.
static int teamOf(const NetLook* l) {
	int team = l->team;
	for (int i = 0; i < 12; i++) {
		int at = l->slots[i] - 32768;
		if (at < 0 || at >= wearCount || !mainModels.cache || !scene_obj_ready(wearIds[at])) continue;
		const ObjDef* d = scene_get_obj(&mainModels, wearIds[at]);
		if (d && d->team) team = d->team;
	}
	return team;
}

static int playerDot(const NetNpc* n, int ownTeam) {
	const NetLook* l = &net.looks[n->index];
	if (!l->valid) return DOT_PLAYER;
	uint64_t key = net_name_key(l->name);
	for (int i = 0; i < net.friendCount; i++) if (net.friends[i].key == key && net.friends[i].world != 0) return DOT_FRIEND;
	for (int i = 0; net.clanName && i < net.clanCount; i++) if (net.clan[i].key == key) return DOT_CLAN;
	return ownTeam && teamOf(l) == ownTeam ? DOT_TEAM : DOT_PLAYER;
}

static void drawMapMarks(u8* fb, int width) {
	float tileX = playerViewX, tileY = -playerViewZ;
	loadMapArt();
	mapSymbolsShown = 0;
	memset(mapDotsShown, 0, sizeof(mapDotsShown));
	for (int i = 0; i < minimap.iconCount; i++) {
		const MinimapIcon* m = &minimap.icons[i];
		if (m->plane != minimapFloor) continue;
		int function = m->kind < 0 ? m->function : worldmap_icon_function(&minimap.kinds[m->kind], cs2_get_varbit, net.varps);
		if (function < 0 || function >= mapSymbolCount) continue;
		mapSymbolsShown += drawMapIcon(fb, width, &mapSymbols[function], m->x + 0.5f - mapShiftX - tileX, m->y + 0.5f - mapShiftY - tileY);
	}
	for (int i = 0; i < net.groundCount; i++)
		if (net.ground[i].plane == net.plane) mapDotsShown[DOT_ITEM] += drawMapIcon(fb, width, &mapDots[DOT_ITEM], net.ground[i].x + 0.5f - tileX, net.ground[i].y + 0.5f - tileY);
	for (int i = 0; i < net.npcCount; i++) {
		const NetNpc* n = &net.npcs[i];
		const NpcDef* d = npcHere(n->type) ? npcShown(n->type) : NULL;
		if (!d || d->offMap || !d->interactive) continue;
		const Sprite* s = d->mapIcon >= 0 && d->mapIcon < mapSymbolCount ? &mapSymbols[d->mapIcon] : &mapDots[DOT_NPC];
		mapDotsShown[DOT_NPC] += drawMapIcon(fb, width, s, n->viewX - tileX, n->viewY - tileY);
	}
	int ownTeam = net.playerCount ? teamOf(&net.looks[NET_SELF_ID]) : 0;
	for (int i = 0; i < net.playerCount; i++) {
		int dot = playerDot(&net.players[i], ownTeam);
		mapDotsShown[dot] += drawMapIcon(fb, width, &mapDots[dot], net.players[i].viewX - tileX, net.players[i].viewY - tileY);
	}
	drawMapHints(fb, width);
	if (walkFlagX >= 0) drawMapIcon(fb, width, &mapFlag, walkFlagX + 0.5f - tileX, walkFlagY + 0.5f - tileY);
}
