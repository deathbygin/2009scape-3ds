// Sound and music. The game's part decides what should be heard, as the client's SoundPlayer, AreaSoundManager and
// MusicPlayer do. One thread mixes it, 20 ms at a time, and another reads songs and sounds from the SD card. Without
// the console's sound firmware on the SD card there is no way to play anything, and then all of this does nothing.
#include "sound.h"
#include "music.h"

#define AUDIO_BLOCK (SOUND_RATE / 50) // one client cycle
#define AUDIO_BLOCKS 4
#define AUDIO_VOICES 48
#define AUDIO_QUEUE 50
#define AUDIO_EFFECTS 64
#define AUDIO_EFFECT_BYTES (1024u * 1024)
#define AUDIO_SONG_BYTES (3u * 1024 * 1024) // the largest song has 2.8 MB of samples and most have 1
#define AUDIO_LATE_CYCLES 50 // a sound that could not be read by then is not worth playing
#define AUDIO_SETTINGS_FILE AUTOTEST_DIR "sound_old.txt" // not the usual version's, which has music on
#define AUDIO_FADE 2
#define AUDIO_AT_ONCE 10000
#define TITLE_SONG "scape main"

enum { VOICE_FREE, VOICE_START, VOICE_PLAYING, VOICE_STOP };
enum { OWNER_NONE, OWNER_PLACE, OWNER_PLACE_ONCE, OWNER_NPC };
enum { HEARD_NONE, HEARD_WANTED, HEARD_READY, HEARD_BAD };

// The game fills one in and sets it to start, and the mixer frees it once it has ended.
typedef struct {
	volatile int state, volume;
	const PcmSound* sound;
	int loops, effect; // effect is its place in audioEffects, which it keeps from being dropped
	int owner, ownerId;
	bool seen;
	int volumeNow; // the mixer's
	SoundStream stream;
} Voice;

typedef struct {
	int id, lead; // lead is the silence left out at the front, in cycles
	volatile int state;
	PcmSound sound;
	long used;
} CachedEffect;

typedef struct {
	int id, loops, delay, age;
	int x, y, radius; // world tile. A radius of -1 is for the player alone
	bool ready;
} QueuedSound;

typedef struct {
	SceneSound at;
	bool extra, gone;
	int wait; // cycles until one of its other sounds
} SoundPlace;

static bool audioReady = false, audioNoFirmware = false;
// Music is off until it is asked for: mixing it takes about a tenth of this console's time.
static int effectVolume = 127, musicVolume = 0, areaVolume = 127;
static volatile bool audioStereo = true;
static bool audioSettingsChanged = false;
static Voice voices[AUDIO_VOICES];
static CachedEffect audioEffects[AUDIO_EFFECTS];
static QueuedSound soundQueue[AUDIO_QUEUE];
static int soundQueueCount = 0;
static SoundPlace* soundPlaces = NULL;
static int soundPlaceCount = 0, soundPlaceRoom = 0;
static long audioClock = 0;
static double audioCycleMs = 0;

static Thread mixThread = NULL, audioLoadThread = NULL;
static LightEvent mixEvent, audioLoadEvent;
static volatile bool audioQuit = false;
static ndspWaveBuf audioBufs[AUDIO_BLOCKS];
static s16* audioOut = NULL;
static MusicPlayer* musicPlayer = NULL;
static s32 audioLoadHigh = 0x2F, audioLoadLow = 0x31;

// Going from one song to the next: fade out, forget the old one, read the new one, play.
enum { MUSIC_STEADY, MUSIC_FADING, MUSIC_LOADING, MUSIC_LOADED, MUSIC_SILENT };
static LightLock musicLock;
static struct {
	int state, archive, group, volume, rate;
	long serial;           // changes with every request
	MusicSong *playing, *loaded, *old; // old is waiting for the loader to free it
} music;
static int musicGroup = -1; // what the server wants to be playing
static bool musicJingle = false;
static int titleGroup = -1;

// For the self-test.
static long audioBlocks = 0, audioLate = 0, soundsPlayed = 0, soundsLate = 0, songsStarted = 0, audioPeak = 0, soundsBad = 0;
static double mixMsMax = 0, mixMsSum = 0;
static int audioLastSound = -1, musicMissing = 0;
static long musicLoadMs = 0, musicBytes = 0;
static int32_t* volatile audioTap = NULL; // what is mixed is copied here until it is full
static int audioTapLeft = 0;

// ---- mixing ----

// Music.loop, once for each block.
static void musicStep(void) {
	LightLock_Lock(&musicLock);
	if (music.state == MUSIC_FADING) {
		int volume = music_volume(musicPlayer);
		if (volume > 0 && music_playing(musicPlayer)) {
			volume -= music.rate;
			music_set_volume(musicPlayer, volume < 0 ? 0 : volume);
		} else {
			if (music_playing(musicPlayer)) music_stop(musicPlayer);
			if (music_voices(musicPlayer) == 0 && !music.old) { // its samples are no longer read by anything
				music.old = music.playing;
				music.playing = NULL;
				music.state = music.archive < 0 ? MUSIC_STEADY : MUSIC_LOADING;
				LightEvent_Signal(&audioLoadEvent);
			}
		}
	} else if (music.state == MUSIC_LOADED) {
		music.playing = music.loaded;
		music.loaded = NULL;
		music_set_volume(musicPlayer, music.volume);
		music_play(musicPlayer, music.playing);
		music.state = MUSIC_STEADY;
		songsStarted++;
	}
	LightLock_Unlock(&musicLock);
}

static void mixBlock(s16* out) {
	static int32_t mixed[AUDIO_BLOCK * 2];
	memset(mixed, 0, sizeof(mixed));
	for (int i = 0; i < AUDIO_VOICES; i++) {
		Voice* v = &voices[i];
		int state = v->state;
		if (state == VOICE_FREE) continue;
		__dmb();
		if (state == VOICE_STOP) {
			v->state = VOICE_FREE;
			continue;
		}
		int volume = v->volume;
		if (state == VOICE_START) {
			stream_start_effect(&v->stream, v->sound, volume, v->loops);
			// The game may have stopped it meanwhile, which must not be lost.
			__sync_bool_compare_and_swap(&v->state, VOICE_START, VOICE_PLAYING);
		} else if (volume != v->volumeNow) stream_set_volume(&v->stream, volume);
		v->volumeNow = volume;
		stream_read(&v->stream, mixed, AUDIO_BLOCK);
		if (v->stream.ended) v->state = VOICE_FREE;
	}
	musicStep();
	music_read(musicPlayer, mixed, AUDIO_BLOCK);
	if (audioTap && audioTapLeft > 0 && music_playing(musicPlayer)) {
		memcpy(audioTap, mixed, sizeof(mixed));
		audioTap += AUDIO_BLOCK * 2;
		audioTapLeft--;
	}
	if (!audioStereo) for (int i = 0; i < AUDIO_BLOCK * 2; i += 2) mixed[i] = mixed[i + 1] = mixed[i] / 2 + mixed[i + 1] / 2;
	int peak = 0;
	for (int i = 0; i < AUDIO_BLOCK * 2; i++) {
		int s = mixed[i] >> 8;
		if (s > 32767) s = 32767;
		if (s < -32768) s = -32768;
		if (s > peak) peak = s;
		out[i] = (s16)s;
	}
	if (peak > audioPeak) audioPeak = peak;
}

static void audioNeeded(void* arg) {
	(void)arg;
	LightEvent_Signal(&mixEvent);
}

static void mixMain(void* arg) {
	(void)arg;
	int next = 0;
	while (!audioQuit) {
		int empty = 0;
		for (int i = 0; i < AUDIO_BLOCKS; i++) empty += audioBufs[i].status == NDSP_WBUF_DONE || audioBufs[i].status == NDSP_WBUF_FREE;
		if (empty == AUDIO_BLOCKS && audioBlocks > 0) audioLate++;
		while (audioBufs[next].status == NDSP_WBUF_DONE || audioBufs[next].status == NDSP_WBUF_FREE) {
			u64 t0 = svcGetSystemTick();
			ndspWaveBuf* b = &audioBufs[next];
			mixBlock(b->data_pcm16);
			DSP_FlushDataCache(b->data_pcm16, AUDIO_BLOCK * 4);
			ndspChnWaveBufAdd(0, b);
			next = (next + 1) % AUDIO_BLOCKS;
			double ms = (svcGetSystemTick() - t0) / (double)CPU_TICKS_PER_MSEC;
			mixMsSum += ms;
			if (ms > mixMsMax) mixMsMax = ms;
			audioBlocks++;
		}
		LightEvent_Wait(&mixEvent);
	}
}

// ---- reading ----

static void readEffects(void) {
	for (int i = 0; i < AUDIO_EFFECTS; i++) {
		CachedEffect* e = &audioEffects[i];
		if (e->state != HEARD_WANTED || audioQuit) continue;
		__dmb();
		Js5Buffer data = {0};
		int rc = js5_read_group(&world.cache, SOUND_EFFECT_ARCHIVE, (u32)e->id, NULL, &data);
		if (rc == 0) rc = sound_synth(data.data, data.size, &e->sound, &e->lead);
		free(data.data);
		__dmb();
		e->state = rc == 0 && e->sound.samples ? HEARD_READY : HEARD_BAD;
	}
}

static long musicLoadSerial;

// Between two samples of a song: sounds go first, and a song nobody wants any more is given up.
static int audioBetween(void) {
	bool any = false;
	for (int i = 0; i < AUDIO_EFFECTS; i++) if (audioEffects[i].state == HEARD_WANTED) any = true;
	if (any) {
		readEffects();
		svcSetThreadPriority(CUR_THREAD_HANDLE, audioLoadLow);
	}
	return audioQuit || musicLoadSerial != music.serial;
}

static void audioLoadMain(void* arg) {
	(void)arg;
	static const int ARCHIVES[] = {SOUND_EFFECT_ARCHIVE, MUSIC_SONG_ARCHIVE, MUSIC_JINGLE_ARCHIVE, SOUND_SAMPLE_ARCHIVE, MUSIC_INSTRUMENT_ARCHIVE};
	SoundTables* tables = NULL;
	cacheRank = 3;
	for (size_t i = 0; i < sizeof(ARCHIVES) / sizeof(ARCHIVES[0]); i++) js5_load_index(&world.cache, ARCHIVES[i]);
	while (!audioQuit) {
		readEffects();
		LightLock_Lock(&musicLock);
		MusicSong* old = music.old;
		music.old = NULL;
		bool load = music.state == MUSIC_LOADING;
		int archive = music.archive, group = music.group;
		musicLoadSerial = music.serial;
		LightLock_Unlock(&musicLock);
		music_free(old);
		if (!load) {
			LightEvent_Wait(&audioLoadEvent);
			continue;
		}
		// A song may wait for the map, which is built on the same core.
		svcSetThreadPriority(CUR_THREAD_HANDLE, audioLoadLow);
		long t0 = nowMs();
		if (group == -1 && archive == MUSIC_SONG_ARCHIVE) group = titleGroup = js5_find_group(&world.cache.index[archive], TITLE_SONG);
		MusicSong* song = group < 0 ? NULL : music_load(&world.cache, &tables, archive, group, AUDIO_SONG_BYTES, audioBetween);
		svcSetThreadPriority(CUR_THREAD_HANDLE, audioLoadHigh);
		LightLock_Lock(&musicLock);
		if (music.state == MUSIC_LOADING && music.serial == musicLoadSerial) {
			music.loaded = song;
			music.state = song ? MUSIC_LOADED : MUSIC_SILENT;
			musicLoadMs = nowMs() - t0;
			musicBytes = song ? (long)music_song_bytes(song) : 0;
			musicMissing = song ? music_song_missing(song) : -1;
			song = NULL;
		}
		LightLock_Unlock(&musicLock);
		music_free(song);
	}
	sound_free_tables(tables);
}

// ---- songs ----

static void musicAsk(int archive, int group, int volume, int rate) {
	if (!audioReady) return;
	LightLock_Lock(&musicLock);
	music.serial++;
	music.archive = archive;
	music.group = group;
	music.volume = volume;
	music.rate = rate;
	music.state = MUSIC_FADING;
	MusicSong* unheard = music.loaded; // it was read but never played
	music.loaded = NULL;
	LightLock_Unlock(&musicLock);
	music_free(unheard);
}

static bool musicPlaying(void) {
	if (!audioReady) return true; // so that nothing waits for a song nobody can hear
	LightLock_Lock(&musicLock);
	bool playing = music.state != MUSIC_STEADY || music_playing(musicPlayer);
	LightLock_Unlock(&musicLock);
	return playing;
}

static void musicSetVolume(int volume) {
	if (!audioReady) return;
	LightLock_Lock(&musicLock);
	if (music.state == MUSIC_STEADY) music_set_volume(musicPlayer, volume);
	else music.volume = volume;
	LightLock_Unlock(&musicLock);
}

// MusicPlayer.playSong
static void playSong(int id) {
	if (id == -1 && !musicJingle) musicAsk(-1, -1, 0, AUDIO_AT_ONCE);
	else if (id != -1 && (musicGroup != id || !musicPlaying()) && musicVolume != 0 && !musicJingle) musicAsk(MUSIC_SONG_ARCHIVE, id, musicVolume, AUDIO_FADE);
	musicGroup = id;
}

static void playJingle(int id) {
	if (musicVolume == 0 || id == -1) return;
	musicAsk(MUSIC_JINGLE_ARCHIVE, id, musicVolume, AUDIO_AT_ONCE);
	musicJingle = true;
}

// ---- sounds ----

static size_t effectBytes(void) {
	size_t sum = 0;
	for (int i = 0; i < AUDIO_EFFECTS; i++) if (audioEffects[i].state == HEARD_READY) sum += (size_t)audioEffects[i].sound.length;
	return sum;
}

static bool effectBusy(int at) {
	if (audioEffects[at].state == HEARD_WANTED) return true;
	for (int i = 0; i < AUDIO_VOICES; i++) if (voices[i].state != VOICE_FREE && voices[i].effect == at) return true;
	return false;
}

static void effectDrop(int at) {
	sound_free(&audioEffects[at].sound);
	audioEffects[at].state = HEARD_NONE;
}

// The one unused for longest, or -1 if all are being played.
static int effectOldest(void) {
	int oldest = -1;
	for (int i = 0; i < AUDIO_EFFECTS; i++) {
		if (audioEffects[i].state == HEARD_NONE || effectBusy(i)) continue;
		if (oldest < 0 || audioEffects[i].used < audioEffects[oldest].used) oldest = i;
	}
	return oldest;
}

// Where a sound is kept, asking for it the first time. -1 if there is no room.
static int effectFind(int id) {
	int slot = -1;
	for (int i = 0; i < AUDIO_EFFECTS; i++) {
		CachedEffect* e = &audioEffects[i];
		if (e->state == HEARD_NONE) slot = i;
		else if (e->id == id) {
			e->used = audioClock;
			__dmb();
			return i;
		}
	}
	while (effectBytes() > AUDIO_EFFECT_BYTES || slot < 0) {
		int oldest = effectOldest();
		if (oldest < 0) break;
		effectDrop(oldest);
		slot = oldest;
	}
	if (slot < 0) return -1;
	CachedEffect* e = &audioEffects[slot];
	e->id = id;
	e->lead = 0;
	e->used = audioClock;
	__dmb();
	e->state = HEARD_WANTED;
	svcSetThreadPriority(threadGetHandle(audioLoadThread), audioLoadHigh);
	LightEvent_Signal(&audioLoadEvent);
	return slot;
}

static Voice* voiceStart(int effect, int volume, int loops, int owner, int ownerId) {
	for (int i = 0; i < AUDIO_VOICES; i++) {
		Voice* v = &voices[i];
		if (v->state != VOICE_FREE) continue;
		__dmb();
		v->sound = &audioEffects[effect].sound;
		v->effect = effect;
		v->volume = volume;
		v->loops = loops;
		v->owner = owner;
		v->ownerId = ownerId;
		v->seen = true;
		__dmb();
		v->state = VOICE_START;
		soundsPlayed++;
		audioLastSound = audioEffects[effect].id;
		return v;
	}
	return NULL;
}

static void voiceStop(Voice* v) {
	int state;
	while ((state = v->state) == VOICE_START || state == VOICE_PLAYING) if (__sync_bool_compare_and_swap(&v->state, state, VOICE_STOP)) break;
	v->owner = OWNER_NONE;
}

static void queueSound(int id, int loops, int delay, int x, int y, int radius) {
	if (!audioReady || id < 0 || loops == 0 || soundQueueCount >= AUDIO_QUEUE || (radius < 0 ? effectVolume : areaVolume) == 0) return;
	soundQueue[soundQueueCount++] = (QueuedSound){id, loops, delay, 0, x, y, radius, false};
}

// SoundPlayer.playSeqSound. x and y are scene tiles, with the fraction.
static void seqSound(const SeqDef* s, int frame, float x, float y, bool self) {
	if (!audioReady || !s || !s->sounds || frame < 0 || frame >= s->soundFrames) return;
	const int32_t* sounds = s->sounds + s->sounds[frame];
	if (sounds[0] == 0) return;
	int packed = sounds[1], id = packed >> 8, radius = packed & 31, other = rand() % sounds[0];
	if (other > 0) id = sounds[1 + other];
	if (radius > 0) queueSound(id, packed >> 5 & 7, 0, (int)floorf(x) + (net.zoneX - 6) * 8, (int)floorf(y) + (net.zoneY - 6) * 8, radius);
	else if (self) queueSound(id, packed >> 5 & 7, 0, 0, 0, -1);
}

// SoundPlayer.loop, for one cycle.
static void queueStep(void) {
	int kept = 0;
	for (int i = 0; i < soundQueueCount; i++) {
		QueuedSound q = soundQueue[i];
		q.delay--;
		int at = effectFind(q.id), state = at < 0 ? HEARD_WANTED : audioEffects[at].state;
		if (state == HEARD_BAD) {
			soundsBad++;
			continue;
		}
		if (state == HEARD_READY && !q.ready) {
			q.ready = true;
			q.delay += audioEffects[at].lead;
		}
		if (state != HEARD_READY && q.delay < 0 && ++q.age > AUDIO_LATE_CYCLES) {
			soundsLate++;
			continue;
		}
		if (state != HEARD_READY || q.delay >= 0) {
			soundQueue[kept++] = q;
			continue;
		}
		int volume = effectVolume;
		if (q.radius >= 0) {
			float dx = fabsf((float)(q.x - (net.zoneX - 6) * 8) + 0.5f - playerViewX), dy = fabsf((float)(q.y - (net.zoneY - 6) * 8) + 0.5f + playerViewZ);
			int distance = (int)((dx + dy) * 128.0f) - 128, reach = q.radius * 128;
			if (distance > reach) continue;
			if (distance < 0) distance = 0;
			volume = reach ? areaVolume * (reach - distance) / reach : areaVolume;
		}
		if (volume > 0) voiceStart(at, volume, q.loops - 1, OWNER_NONE, 0);
	}
	soundQueueCount = kept;
}

// ---- things that make a sound by themselves ----

static int soundDistance(float x, float y, float minX, float minY, float maxX, float maxY) {
	float d = x > maxX ? x - maxX : x < minX ? minX - x : 0;
	d += y > maxY ? y - maxY : y < minY ? minY - y : 0;
	int fine = (int)(d * 128.0f) - 64;
	return fine < 0 ? 0 : fine;
}

// Keeps a sound going, or starts it. Returns whether it is being played.
static bool soundKeep(int id, int volume, int loops, int owner, int ownerId) {
	for (int i = 0; i < AUDIO_VOICES; i++) {
		Voice* v = &voices[i];
		if (v->state == VOICE_FREE || v->state == VOICE_STOP || v->owner != owner || v->ownerId != ownerId) continue;
		if (id >= 0 && audioEffects[v->effect].id != id) continue; // it makes another sound now, so this one is stopped below
		v->volume = volume;
		v->seen = true;
		return true;
	}
	if (id < 0) return false;
	int at = effectFind(id);
	return at >= 0 && audioEffects[at].state == HEARD_READY && voiceStart(at, volume, loops, owner, ownerId);
}

static int soundBetween(int min, int max) {
	return min + (max > min ? rand() % (max - min) : 0);
}

static void placeSounds(int cycles) {
	float x = playerViewX + mapShiftX, y = -playerViewZ + mapShiftY;
	for (int i = 0; i < soundPlaceCount; i++) {
		SoundPlace* p = &soundPlaces[i];
		const ObjectSounds* s = p->at.sounds;
		if (p->gone || p->at.level != net.plane) continue;
		int distance = soundDistance(x, y, p->at.x, p->at.y, p->at.x + p->at.width, p->at.y + p->at.length), reach = s->radius * 128;
		if (distance > reach) continue;
		int volume = (reach - distance) * areaVolume / reach;
		if (s->always >= 0 && s->always != 65535) soundKeep(s->always, volume, -1, OWNER_PLACE, i);
		if (s->count == 0 || soundKeep(-1, volume, 0, OWNER_PLACE_ONCE, i) || (p->wait -= cycles) > 0) continue;
		if (soundKeep(s->others[rand() % s->count], volume, 0, OWNER_PLACE_ONCE, i)) p->wait = soundBetween(s->min, s->max);
	}
}

// Npc.getSound
static int npcSound(const NpcDef* d, const NetNpc* n) {
	const BasDef* b = anim_get_bas(d->basId);
	if (n->moveSeq == b->idle) return d->sounds[0];
	if (n->moveSeq == b->run || n->moveSeq == b->runTurn || n->moveSeq == b->runCW || n->moveSeq == b->runCCW) return d->sounds[3];
	return d->sounds[2];
}

static void npcSounds(void) {
	for (int i = 0; i < net.npcCount; i++) {
		const NetNpc* n = &net.npcs[i];
		if (!n->placed || !scene_npc_ready(&mainModels, n->type)) continue;
		const NpcDef* d = npcShown(n->type);
		if (!d || d->soundRadius == 0) continue;
		int reach = d->soundRadius * 128, distance = soundDistance(playerViewX, -playerViewZ, n->viewX, n->viewY, n->viewX + d->size * 0.5f, n->viewY + d->size * 0.5f);
		int id = npcSound(d, n);
		if (id >= 0 && distance <= reach) soundKeep(id, (reach - distance) * areaVolume / reach, -1, OWNER_NPC, n->index);
	}
}

// Loc.advanceAnimation: a frame is heard as it ends.
static void movingSounds(void) {
	for (int k = 0; k < 2; k++) {
		MovingSet* s = movingSet(k);
		for (int i = 0; i < s->modelCount; i++) {
			MovingModel* m = &s->models[i];
			const SeqDef* seq = m->posed >= 0 && m->posed != m->heard ? anim_get_seq(m->seq) : NULL;
			if (!seq) continue;
			int frame = m->heard;
			m->heard = m->posed;
			for (int guard = 0; seq->sounds && frame >= 0 && frame < seq->frameCount && frame != m->posed && guard < 8; guard++) {
				for (int n = 0; n < s->placeCount; n++) {
					const MovingPlace* p = &s->places[n];
					if (p->on && p->level == net.plane && p->parts[0].model == i) seqSound(seq, frame, p->parts[0].x / 128.0f - mapShiftX, p->parts[0].z / 128.0f - mapShiftY, false);
				}
				if (++frame >= seq->frameCount) frame -= seq->replayoff;
			}
		}
	}
}

// What a tile's floor is, once bridges are taken into account.
static void placeAdd(const SceneSound* from, bool extra) {
	int slot = -1;
	for (int i = 0; i < soundPlaceCount && slot < 0; i++) if (extra && soundPlaces[i].extra && soundPlaces[i].gone) slot = i;
	if (slot < 0) {
		if (soundPlaceCount == soundPlaceRoom) {
			int room = soundPlaceRoom ? soundPlaceRoom * 2 : 64;
			SoundPlace* grown = realloc(soundPlaces, sizeof(SoundPlace) * (size_t)room);
			if (!grown) return;
			soundPlaces = grown;
			soundPlaceRoom = room;
		}
		slot = soundPlaceCount++;
	}
	SoundPlace* p = &soundPlaces[slot];
	*p = (SoundPlace){*from, extra, false, soundBetween(from->sounds->min, from->sounds->max)};
	if (p->at.level > 0 && scene.terrain.flags[1][p->at.x][p->at.y] & 2) p->at.level--;
}

static void placesStop(void) {
	for (int i = 0; i < AUDIO_VOICES; i++) if (voices[i].state != VOICE_FREE && (voices[i].owner == OWNER_PLACE || voices[i].owner == OWNER_PLACE_ONCE)) voiceStop(&voices[i]);
}

// The list of a finished map.
static void audioInstall(const SceneSound* from, int count) {
	placesStop();
	soundPlaceCount = 0;
	for (int i = 0; i < count; i++) placeAdd(&from[i], false);
}

// An object the server put there.
static void audioAppend(const Scene* from) {
	for (int i = 0; i < from->soundCount; i++) placeAdd(&from->sounds[i], true);
}

static void audioRemoveAt(int level, int x, int y, int layer, const ObjectSounds* only) {
	if (level > 0 && scene.terrain.flags[1][x][y] & 2) level--;
	for (int i = 0; i < soundPlaceCount; i++) {
		SoundPlace* p = &soundPlaces[i];
		if (p->at.level == level && p->at.x == x && p->at.y == y && p->at.layer == layer && (!only || p->at.sounds == only)) p->gone = true;
	}
}

static void audioResetChunk(int chunkX, int chunkY) {
	for (int i = 0; i < soundPlaceCount; i++) {
		SoundPlace* p = &soundPlaces[i];
		if (p->at.x >= chunkX && p->at.x < chunkX + 8 && p->at.y >= chunkY && p->at.y < chunkY + 8) p->gone = p->extra;
	}
}

// ---- the game's side ----

static void audioTakePackets(void) {
	for (int i = 0; i < net.soundCount; i++) {
		const NetSound* s = &net.sounds[i];
		if (s->kind == NET_SOUND_EFFECT) queueSound(s->id, s->loops, s->delay, 0, 0, -1);
		else if (s->kind == NET_SOUND_AREA) queueSound(s->id, s->loops, s->delay, s->x + (net.zoneX - 6) * 8, s->y + (net.zoneY - 6) * 8, s->radius);
		else if (s->kind == NET_SOUND_SONG) playSong(s->id);
		else playJingle(s->id);
	}
	net.soundCount = 0;
}

static void audioSaveSettings(void) {
	if (!audioSettingsChanged) return;
	audioSettingsChanged = false;
	FILE* f = fopen(AUDIO_SETTINGS_FILE, "w");
	if (!f) return;
	fprintf(f, "%d %d %d %d\n", effectVolume, musicVolume, areaVolume, audioStereo);
	fclose(f);
}

// Once per frame while connected.
static void audioUpdate(double frameMs) {
	audioTakePackets();
	audioCycleMs += frameMs;
	int cycles = (int)(audioCycleMs / CLIENT_CYCLE_MS);
	audioCycleMs -= cycles * CLIENT_CYCLE_MS;
	audioClock += cycles;
	if (audioSettingsChanged && audioClock % 100 < cycles) audioSaveSettings(); // not for every step of a slider
	if (!audioReady || cycles == 0) return;
	if (cycles > 50) cycles = 50;
	movingSounds();
	for (int c = 0; c < cycles; c++) queueStep();
	for (int i = 0; i < AUDIO_VOICES; i++) voices[i].seen = false;
	if (areaVolume > 0) {
		if (mapLoaded) placeSounds(cycles);
		npcSounds();
	}
	for (int i = 0; i < AUDIO_VOICES; i++) {
		Voice* v = &voices[i];
		if (v->state != VOICE_FREE && v->state != VOICE_STOP && v->owner != OWNER_NONE && !v->seen) voiceStop(v);
	}
	if (musicPlaying()) return;
	if (musicJingle) {
		if (musicVolume != 0 && musicGroup != -1) musicAsk(MUSIC_SONG_ARCHIVE, musicGroup, musicVolume, AUDIO_AT_ONCE);
		musicJingle = false;
	} else if (musicVolume != 0 && musicGroup != -1) {
		net_song_ended(&net, musicGroup);
		musicGroup = -1;
	}
}

static int volumeWithin(int value, int most) {
	return value < 0 ? 0 : value > most ? most : value;
}

// What interface scripts ask for, such as those of the sound options.
static int audioScript(int kind, int value, int loops, int delay) {
	if (kind == CS2_SOUND_EFFECT) queueSound(value, loops, delay, 0, 0, -1);
	else if (kind == CS2_SOUND_SONG) playSong(value);
	else if (kind == CS2_SOUND_JINGLE) playJingle(value);
	else if (kind == CS2_SOUND_STEREO) {
		if (value < 0) return audioStereo;
		audioStereo = value;
	} else if (value < 0) return kind == CS2_SOUND_EFFECT_VOLUME ? effectVolume : kind == CS2_SOUND_MUSIC_VOLUME ? musicVolume : areaVolume;
	else if (kind == CS2_SOUND_EFFECT_VOLUME) effectVolume = volumeWithin(value, 127);
	else if (kind == CS2_SOUND_AREA_VOLUME) areaVolume = volumeWithin(value, 127);
	else {
		value = volumeWithin(value, 255);
		if (value != musicVolume) {
			if (musicVolume == 0 && musicGroup != -1) {
				musicAsk(MUSIC_SONG_ARCHIVE, musicGroup, value, AUDIO_AT_ONCE);
				musicJingle = false;
			} else if (value == 0) {
				musicAsk(-1, -1, 0, AUDIO_AT_ONCE);
				musicJingle = false;
			} else musicSetVolume(value);
			musicVolume = value;
		}
	}
	if (kind >= CS2_SOUND_EFFECT_VOLUME) audioSettingsChanged = true;
	return 0;
}

// The session is over. The music is left to whatever comes next.
static void audioQuiet(void) {
	for (int i = 0; i < AUDIO_VOICES; i++) if (voices[i].state != VOICE_FREE) voiceStop(&voices[i]);
	soundQueueCount = 0;
	soundPlaceCount = 0;
	net.soundCount = 0;
	audioSaveSettings();
}

static void audioTitle(void) {
	musicJingle = false;
	musicGroup = -1;
	if (musicVolume != 0) musicAsk(MUSIC_SONG_ARCHIVE, -1, musicVolume, AUDIO_FADE);
}

static void audioEnterGame(void) {
	musicJingle = false;
	musicGroup = -1;
	musicAsk(-1, -1, 0, AUDIO_FADE);
}

// Gives back what the sound uses of the heap, for a map that could not be built without it. The song starts again after.
static void audioMakeRoom(void) {
	if (!audioReady) return;
	musicAsk(-1, -1, 0, AUDIO_AT_ONCE);
	musicJingle = false;
	for (int i = 0; i < AUDIO_VOICES; i++) if (voices[i].state != VOICE_FREE) voiceStop(&voices[i]);
	for (int waited = 0; waited < 3000; waited += 10) {
		bool busy = musicPlaying();
		LightLock_Lock(&musicLock);
		if (music.old || music.playing) busy = true;
		LightLock_Unlock(&musicLock);
		for (int i = 0; i < AUDIO_EFFECTS; i++) if (effectBusy(i)) busy = true;
		if (!busy) break;
		svcSleepThread(10 * 1000000LL);
	}
	for (int i = 0; i < AUDIO_EFFECTS; i++) if (audioEffects[i].state != HEARD_NONE && !effectBusy(i)) effectDrop(i);
}

static void audioResume(void) {
	if (audioReady && musicGroup != -1 && musicVolume != 0) musicAsk(MUSIC_SONG_ARCHIVE, musicGroup, musicVolume, AUDIO_AT_ONCE);
}

static void audioBegin(void) {
	FILE* f = fopen(AUDIO_SETTINGS_FILE, "r");
	if (f) {
		int a, b, c, d;
		if (fscanf(f, "%d %d %d %d", &a, &b, &c, &d) == 4) {
			audioStereo = d != 0;
			effectVolume = volumeWithin(a, 127);
			musicVolume = volumeWithin(b, 255);
			areaVolume = volumeWithin(c, 127);
		}
		fclose(f);
	}
	cs2_set_sound(audioScript);
	if (R_FAILED(ndspInit())) {
		FILE* firmware = fopen("sdmc:/3ds/dspfirm.cdc", "rb");
		audioNoFirmware = !firmware;
		if (firmware) fclose(firmware);
		return;
	}
	audioOut = linearAlloc(AUDIO_BLOCK * 4 * AUDIO_BLOCKS);
	musicPlayer = music_player_new();
	LightEvent_Init(&mixEvent, RESET_ONESHOT);
	LightEvent_Init(&audioLoadEvent, RESET_ONESHOT);
	LightLock_Init(&musicLock);
	float mix[12] = {1.0f, 1.0f};
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	ndspChnReset(0);
	ndspChnSetInterp(0, NDSP_INTERP_POLYPHASE);
	ndspChnSetRate(0, SOUND_RATE);
	ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
	ndspChnSetMix(0, mix);
	for (int i = 0; i < AUDIO_BLOCKS && audioOut; i++) {
		audioBufs[i].data_pcm16 = audioOut + i * AUDIO_BLOCK * 2;
		audioBufs[i].nsamples = AUDIO_BLOCK;
	}
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	bool spare = spareCoreAllowed();
	// Sounds go before the map builder, and songs after it, on whichever core they share.
	audioLoadHigh = spare ? priority - 1 : priority + 2;
	audioLoadLow = spare ? priority + 1 : priority + 4;
	if (audioOut && musicPlayer) {
		if (spare) audioLoadThread = threadCreate(audioLoadMain, NULL, LOADER_STACK, audioLoadHigh, SPARE_CORE, false);
		if (spare) mixThread = threadCreate(mixMain, NULL, 16 * 1024, priority - 4, SPARE_CORE, false);
		if (!audioLoadThread) audioLoadThread = threadCreate(audioLoadMain, NULL, LOADER_STACK, audioLoadHigh = priority + 2, -2, false);
		if (!mixThread) mixThread = threadCreate(mixMain, NULL, 16 * 1024, priority - 4, -2, false);
	}
	audioReady = mixThread && audioLoadThread;
	if (audioReady) ndspSetCallback(audioNeeded, NULL);
}

static void audioStop(void) {
	audioSaveSettings();
	if (!audioOut) return; // there never was any
	audioReady = false;
	audioQuit = true;
	ndspSetCallback(NULL, NULL);
	LightEvent_Signal(&mixEvent);
	LightEvent_Signal(&audioLoadEvent);
	if (mixThread) {
		threadJoin(mixThread, U64_MAX);
		threadFree(mixThread);
	}
	if (audioLoadThread) {
		threadJoin(audioLoadThread, U64_MAX);
		threadFree(audioLoadThread);
	}
	ndspExit();
	linearFree(audioOut);
}
