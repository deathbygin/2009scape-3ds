// Focus tests for sound and music.

static void soundCommand(const char* text, int ms) {
	net_command(&net, text);
	gameFrames(ms);
}

static bool soundWaitSong(int group, int ms) {
	for (int t = 0; t < ms; t += 50) {
		LightLock_Lock(&musicLock);
		bool here = music.state == MUSIC_STEADY && music.playing && music.group == group && music_playing(musicPlayer);
		LightLock_Unlock(&musicLock);
		if (here) return true;
		gameFrames(50);
	}
	return false;
}

static void soundReport(const char* what) {
	struct mallinfo info = mallinfo();
	fprintf(testOut, "  audio %s blocks=%ld late=%ld mix_avg=%.2f mix_max=%.2f played=%ld slow=%ld bad=%ld songs=%ld load_ms=%ld song_kb=%ld missing=%d effects_kb=%lu peak=%ld heap_kb=%lu top_kb=%lu\n", what, audioBlocks, audioLate,
		audioBlocks ? mixMsSum / audioBlocks : 0, mixMsMax, soundsPlayed, soundsLate, soundsBad, songsStarted, musicLoadMs, musicBytes >> 10, musicMissing, (unsigned long)(effectBytes() >> 10), audioPeak, (unsigned long)(info.uordblks >> 10), (unsigned long)(info.arena >> 10));
	fflush(testOut);
}

static int soundVoices(int owner) {
	int count = 0;
	for (int i = 0; i < AUDIO_VOICES; i++) if ((voices[i].state == VOICE_START || voices[i].state == VOICE_PLAYING) && voices[i].owner == owner) count++;
	return count;
}

static bool soundTest(void) {
	overHome();
	fprintf(testOut, "sound ready=%d title=%d group=%d first_song=%ld volumes=%d,%d,%d\n", audioReady, titleGroup, musicGroup, songsStarted, effectVolume, musicVolume, areaVolume);
	if (!audioReady) return false;
	soundReport("start");
	bool server = musicGroup >= 0 && soundWaitSong(musicGroup, 8000);

	// A song from its first sample, to be compared with the same one mixed on the PC.
	int32_t* tap = malloc(150 * AUDIO_BLOCK * 8);
	soundCommand("playid 151", 0);
	audioTapLeft = 0;
	for (int t = 0; t < 200 && !(music.group == 151 && music.state != MUSIC_FADING); t++) gameFrames(20);
	int effects = effectVolume, area = areaVolume;
	effectVolume = areaVolume = 0; // nothing else may be in it
	for (int i = 0; i < AUDIO_VOICES; i++) if (voices[i].state != VOICE_FREE) voiceStop(&voices[i]);
	audioTapLeft = tap ? 150 : 0;
	audioTap = tap;
	bool song = soundWaitSong(151, 10000);
	gameFrames(4000);
	FILE* f = fopen(AUTOTEST_DIR "autotest_song.raw", "wb");
	if (f && tap) fwrite(tap, AUDIO_BLOCK * 8, (size_t)(150 - audioTapLeft), f);
	if (f) fclose(f);
	int tapped = 150 - audioTapLeft;
	audioTap = NULL;
	free(tap);
	effectVolume = effects;
	areaVolume = area;
	soundReport("song");

	// One sound, and one from a place: louder near it than further off, and none beyond.
	long before = soundsPlayed;
	areaVolume = 0;
	soundCommand("audio 2277 2", 800);
	bool one = soundsPlayed == before + 1 && audioLastSound == 2277;
	areaVolume = area;
	int heard[3];
	for (int i = 0; i < 3; i++) {
		static const int AWAY[3] = {1, 7, 14};
		char line[64];
		net.soundCount = 0;
		for (int v = 0; v < AUDIO_VOICES; v++) if (voices[v].state != VOICE_FREE && voices[v].owner == OWNER_NONE) voiceStop(&voices[v]);
		snprintf(line, sizeof(line), "globalaudio 2277 10 %d %d 0", net_world_x(&net) + AWAY[i], net_world_y(&net));
		net_command(&net, line);
		heard[i] = 0;
		for (int t = 0; t < 60; t++) {
			gameFrames(20);
			for (int v = 0; v < AUDIO_VOICES; v++) if (voices[v].state != VOICE_FREE && voices[v].owner == OWNER_NONE && audioEffects[voices[v].effect].id == 2277) heard[i] = voices[v].volume;
		}
	}
	fprintf(testOut, "sound one=%d near=%d further=%d beyond=%d\n", one, heard[0], heard[1], heard[2]);
	bool place = heard[0] > heard[1] && heard[1] > 0 && heard[2] == 0;

	// A jingle comes in at once, and the song starts again after it.
	long started = songsStarted;
	net_command(&net, "playjingle 152");
	bool jingle = soundWaitSong(152, 8000) && musicJingle;
	soundReport("jingle");
	bool resumed = false;
	for (int t = 0; t < 300 && !resumed; t++) {
		gameFrames(100);
		resumed = !musicJingle && songsStarted == started + 2;
	}
	resumed = resumed && music.group == 151;

	// The server hears that a song has run out.
	long ended = net.songsEnded;
	net_command(&net, "playid 147");
	bool shortSong = soundWaitSong(147, 10000);
	for (int t = 0; t < 150 && net.songsEnded == ended; t++) gameFrames(100);
	bool told = net.songsEnded == ended + 1;
	fprintf(testOut, "sound server_song=%d song=%d tapped=%d jingle=%d resumed=%d short=%d told=%d connected=%d\n", server, song, tapped, jingle, resumed, shortSong, told, net.connected);
	soundReport("end");
	return server && song && tapped == 150 && one && place && jingle && resumed && shortSong && told && net.connected && audioLate == 0;
}

// Things that make a sound by themselves, and those of animations.
static bool ambientTest(void) {
	overHome();
	if (!audioReady) return false;
	int nearest = -1, best = 1 << 30;
	for (int i = 0; i < soundPlaceCount; i++) {
		const SoundPlace* p = &soundPlaces[i];
		int d = abs(p->at.x - net.localX - mapShiftX) + abs(p->at.y - net.localY - mapShiftY);
		if (p->at.level == 0 && p->at.sounds->always >= 0 && d < best) best = d, nearest = i;
	}
	fprintf(testOut, "ambient places=%d nearest=%d away=%d\n", soundPlaceCount, nearest, best);
	if (nearest < 0) return false;
	SoundPlace p = soundPlaces[nearest];
	int x = p.at.x - mapShiftX + (net.zoneX - 6) * 8, y = p.at.y - mapShiftY + (net.zoneY - 6) * 8;
	char line[64];
	snprintf(line, sizeof(line), "tele %d %d 0", x + 1, y + 1);
	soundCommand(line, 4000);
	int close = 0, louder = 0;
	for (int t = 0; t < 60; t++) {
		gameFrames(50);
		if (soundVoices(OWNER_PLACE) > close) close = soundVoices(OWNER_PLACE);
		for (int v = 0; v < AUDIO_VOICES; v++) if (voices[v].state == VOICE_PLAYING && voices[v].owner == OWNER_PLACE && voices[v].volume > louder) louder = voices[v].volume;
	}
	soundReport("place");
	fprintf(testOut, "ambient at=%d,%d sound=%d radius=%d voices=%d volume=%d\n", x, y, p.at.sounds->always, p.at.sounds->radius, close, louder);
	snprintf(line, sizeof(line), "tele %d %d 0", x + 30, y + 30);
	soundCommand(line, 3000);
	int far = 0;
	for (int v = 0; v < AUDIO_VOICES; v++) if (voices[v].state == VOICE_PLAYING && voices[v].owner == OWNER_PLACE && voices[v].ownerId == nearest) far++;
	// The sounds of what people and animals do.
	int npcVoices = 0, npcKinds = 0;
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		if (d && d->soundRadius) npcKinds++;
	}
	long before = soundsPlayed;
	soundCommand("tele 3229 3297 0", 5000); // the chicken pen
	int here = 0, ranges[4] = {0};
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		if (d && d->soundRadius) here++;
	}
	for (int t = 0; t < 100; t++) {
		gameFrames(100);
		int n = soundVoices(OWNER_NPC);
		if (n > npcVoices) npcVoices = n;
	}
	fprintf(testOut, "ambient far=%d npc_kinds=%d npc_here=%d npc_voices=%d played=%ld last=%d queue=%d %d\n", far, npcKinds, here, npcVoices, soundsPlayed - before, audioLastSound, soundQueueCount, ranges[0]);
	soundReport("animals");
	return close > 0 && louder > 60 && far == 0 && soundsPlayed > before && audioLate == 0;
}

// What an NPC sounds like, and an action and a spell effect of the player.
static bool actionSoundsTest(void) {
	overHome();
	if (!audioReady) return false;
	soundCommand("npc 8209", 1500);
	int rat = 0, volume = 0;
	for (int t = 0; t < 60 && !rat; t++) {
		gameFrames(50);
		for (int v = 0; v < AUDIO_VOICES; v++) if (voices[v].state == VOICE_PLAYING && voices[v].owner == OWNER_NPC && audioEffects[voices[v].effect].id == 5407) rat = 1, volume = voices[v].volume;
	}
	// The first few actions with a sound for the player alone, and one heard by everyone.
	int tried = 0, heard = 0, kinds[2] = {0};
	for (int id = 800; id < 9000 && tried < 6; id++) {
		const SeqDef* s = anim_get_seq(id);
		if (!s || !s->sounds || s->soundFrames < 1 || s->sounds[s->sounds[0]] != 1) continue;
		int packed = s->sounds[s->sounds[0] + 1], place = (packed & 31) > 0;
		if (packed >> 8 <= 0 || !(packed >> 5 & 7) || kinds[place] >= 3) continue;
		kinds[place]++;
		tried++;
		int hits = 0;
		char line[32];
		snprintf(line, sizeof(line), "anim %d", id);
		net_command(&net, line);
		for (int t = 0; t < 120 && !hits; t++) {
			gameFrames(20);
			for (int v = 0; v < AUDIO_VOICES; v++) if (voices[v].state == VOICE_PLAYING && voices[v].owner == OWNER_NONE && audioEffects[voices[v].effect].id == packed >> 8) hits = voices[v].volume;
		}
		fprintf(testOut, "  action %d sound=%d for_all=%d volume=%d\n", id, packed >> 8, place, hits);
		heard += hits > 0;
		gameFrames(1200);
	}
	fprintf(testOut, "actions rat=%d volume=%d tried=%d heard=%d\n", rat, volume, tried, heard);
	return rat && volume > 0 && tried == 6 && heard == 6;
}

// The largest song over the heaviest maps, and a map that only fits once the sound has made room.
static bool soundMemoryTest(void) {
	overHome();
	if (!audioReady) return false;
	soundCommand("playid 641", 0);
	bool large = soundWaitSong(641, 15000);
	soundReport("large");
	bool swaps = swapFocusTest();
	soundReport("maps");
	long started = songsStarted;
	bool song = musicGroup == -1 || soundWaitSong(musicGroup, 15000);
	mapTestFail = true;
	soundCommand("tele 2964 3378 0", 3000);
	for (int t = 0; t < 100 && mapTestFail; t++) gameFrames(100);
	bool map = mapVisible() && mapZoneX == net.zoneX && mapZoneY == net.zoneY && !mapTestFail;
	bool back = musicGroup != -1 && soundWaitSong(musicGroup, 15000);
	fprintf(testOut, "memory large=%d swaps=%d song=%d map=%d back=%d songs=%ld no_room=%ld group=%d\n", large, swaps, song, map, back, songsStarted - started, mapNoRoom, musicGroup);
	return large && swaps && map && back && audioLate == 0;
}

// The sound options, which are the server's own screen.
static bool soundOptionsTest(void) {
	overHome();
	soundWaitSong(musicGroup, 8000);
	net_button(&net, 261, 18);
	for (int t = 0; t < 40 && !screenActive(); t++) gameFrames(100);
	gameFrames(2500);
	int shown = screenNow.id, stopped = screenViews[SCREENS_MAIN].stopped;
	pageShot(AUTOTEST_DIR "autotest_soundoptions.bmp");
	fprintf(testOut, "options screen=%d stopped=%d volumes=%d,%d,%d whole=%d box=%d,%d,%d,%d\n", shown, stopped, effectVolume, musicVolume, areaVolume, screenWhole, screenNow.left, screenNow.top, screenNow.right, screenNow.bottom);
	// The slider bars, a quarter and then most of the way along, held and moved.
	int slid = 0;
	for (int k = 0; k < 3; k++) {
		static const int BARS[3] = {30, 39, 48}, KIND[3] = {1, 0, 2};
		const ScreenItem* bar = NULL;
		for (int i = 0; i < screenNow.itemCount; i++) if (screenNow.items[i].c->id == (743 << 16 | BARS[k])) bar = &screenNow.items[i];
		if (!bar) continue;
		int left, top, scale = screenScale(320), got[3];
		screenOrigin(320, &left, &top);
		int y = (bar->y + bar->h / 2 - top) * 256 / scale + SCREENS_BAR_H, x0 = bar->x - left, w = bar->w;
		int volume = 0;
		for (int step = 0; step < 3; step++) {
			touchPosition at = {(u16)((x0 + w * (step == 0 ? 2 : step == 1 ? 7 : 5) / 8) * 256 / scale), (u16)y};
			if (step == 0) screenTouchBegin(at.px, at.py);
			else handleScreenTouch(KEY_TOUCH, at);
			volume = KIND[k] == 0 ? effectVolume : KIND[k] == 1 ? musicVolume : areaVolume;
			got[step] = volume;
		}
		handleScreenTouch(0, (touchPosition){0, 0});
		gameFrames(300);
		if ((KIND[k] == 0 ? effectVolume : KIND[k] == 1 ? musicVolume : areaVolume) != volume) got[2] = -1; // letting go must not move it
		if (k == 0) pageShot(AUTOTEST_DIR "autotest_soundoptions3.bmp");
		fprintf(testOut, "  slider %d gave %d, %d, %d\n", BARS[k], got[0], got[1], got[2]);
		if (got[0] < got[2] && got[2] < got[1]) slid++;
	}
	screenWhole = true;
	gameFrames(300);
	bool stereoBefore = audioStereo;
	int width = 320, pressed = 0, stereoSeen = 0, seen[3] = {effectVolume, musicVolume, areaVolume}, changes[3] = {0};
	// Every place that can be pressed, to find what the sliders do.
	for (int y = SCREENS_BAR_H + 4; y < SCREEN_H && screenFront(); y += 6)
		for (int x = 4; x < width && screenFront(); x += 9) {
			int n = screenEntriesAt(x, y, width);
			if (n == 0 || strncasecmp(screenEntries[0].label, "close", 5) == 0) continue;
			char label[80];
			snprintf(label, sizeof(label), "%s", screenEntries[0].label);
			screenChoose(0);
			gameFrames(60);
			pressed++;
			if (audioStereo != stereoBefore) stereoSeen++;
			int now[3] = {effectVolume, musicVolume, areaVolume};
			for (int k = 0; k < 3; k++) if (now[k] != seen[k]) {
				fprintf(testOut, "  pressed %d,%d '%s' volume %d: %d to %d\n", x, y, label, k, seen[k], now[k]);
				changes[k]++;
				seen[k] = now[k];
			}
		}
	pageShot(AUTOTEST_DIR "autotest_soundoptions2.bmp");
	bool onScreen = slid == 3 && stereoSeen > 0;
	fprintf(testOut, "options slid=%d mono=%d stereo=%d\n", slid, stereoSeen, audioStereo);
	// Music off stops it, and on brings it back.
	audioScript(CS2_SOUND_MUSIC_VOLUME, 0, 0, 0);
	gameFrames(500);
	bool off = !musicPlaying();
	audioScript(CS2_SOUND_MUSIC_VOLUME, 200, 0, 0);
	bool on = musicGroup >= 0 && soundWaitSong(musicGroup, 8000) && music_volume(musicPlayer) == 200;
	audioScript(CS2_SOUND_EFFECT_VOLUME, 90, 0, 0);
	gameFrames(3000);
	int a = 0, b = 0, c = 0;
	FILE* f = fopen(AUDIO_SETTINGS_FILE, "r");
	if (f) {
		if (fscanf(f, "%d %d %d", &a, &b, &c) != 3) a = -1;
		fclose(f);
	}
	remove(AUDIO_SETTINGS_FILE);
	fprintf(testOut, "options pressed=%d changes=%d,%d,%d off=%d on=%d group=%d saved=%d,%d,%d\n", pressed, changes[0], changes[1], changes[2], off, on, musicGroup, a, b, c);
	return shown == 743 && !stopped && onScreen && off && on && a == 90 && b == 200;
}
