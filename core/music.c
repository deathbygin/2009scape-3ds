#include "music.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// The original relies on numbers wrapping around.
#pragma GCC optimize("wrapv")

#define TICK (SOUND_RATE / 100) // notes change every hundredth of a second

// ---- songs ----

typedef struct {
	uint8_t* attack; // pairs of time and strength, NULL if there are none
	uint8_t* release;
	int attackSize, releaseSize;
	int attackRate, releaseRate, decay, sustain;
	int vibratoSpeed, vibratoDepth, vibratoDelay;
} NoteShape;

typedef struct {
	int program;
	uint8_t wanted[128]; // the notes the song plays on it
	int volume;
	int8_t group[128]; // a new note of a group cuts the last one short, -1 if none
	int8_t strength[128];
	uint8_t pan[128];
	int16_t pitch[128]; // negative if the sample repeats
	int32_t soundId[128];
	const PcmSound* sounds[128];
	const NoteShape* shape[128];
	NoteShape* shapes;
	int shapeCount;
} MidiInstrument;

typedef struct {
	int id;
	PcmSound sound;
} Sample;

struct MusicSong {
	uint8_t* midi;
	int midiSize;
	MidiInstrument** instruments;
	int instrumentCount;
	Sample** samples;
	int sampleCount, sampleRoom, missing;
	size_t bytes;
};

typedef struct {
	const uint8_t* data;
	int size, pos;
} In;

static int g1(In* b) {
	int at = b->pos++;
	return at >= 0 && at < b->size ? b->data[at] : 0;
}

static int g1b(In* b) {
	return (int8_t)g1(b);
}

static int g2(In* b) {
	int high = g1(b);
	return high << 8 | g1(b);
}

static int g4(In* b) {
	int high = g2(b);
	return (int)((uint32_t)high << 16 | (uint32_t)g2(b));
}

static int varint(In* b) {
	int v = 0, byte = g1(b);
	while (byte & 0x80 && b->pos <= b->size) {
		v = (v | (byte & 0x7F)) << 7;
		byte = g1(b);
	}
	return v | byte;
}

typedef struct {
	uint8_t* data;
	int size, pos;
} Out;

static void p1(Out* o, int v) {
	if (o->pos < o->size) o->data[o->pos] = (uint8_t)v;
	o->pos++;
}

static void p4(Out* o, uint32_t v) {
	for (int shift = 24; shift >= 0; shift -= 8) p1(o, (int)(v >> shift));
}

static void pvarint(Out* o, int v) {
	for (int shift = 28; shift > 0; shift -= 7) if (v >> shift) p1(o, (v >> shift & 0x7F) | 0x80);
	p1(o, v & 0x7F);
}

enum { C_BANK, C_MOD_HIGH, C_MOD_LOW, C_VOL_HIGH, C_VOL_LOW, C_PAN_HIGH, C_PAN_LOW, C_NRPN_HIGH, C_NRPN_LOW, C_RPN_HIGH, C_RPN_LOW, C_KNOWN, C_OTHER, C_COUNT };

static int controller_kind(int c) {
	switch (c) {
		case 0: case 32: return C_BANK;
		case 1: return C_MOD_HIGH;
		case 33: return C_MOD_LOW;
		case 7: return C_VOL_HIGH;
		case 39: return C_VOL_LOW;
		case 10: return C_PAN_HIGH;
		case 42: return C_PAN_LOW;
		case 99: return C_NRPN_HIGH;
		case 98: return C_NRPN_LOW;
		case 101: return C_RPN_HIGH;
		case 100: return C_RPN_LOW;
		case 64: case 65: case 120: case 121: case 123: return C_KNOWN;
	}
	return C_OTHER;
}

// The cache keeps each kind of value in a run of its own, as changes from the last. This puts an ordinary MIDI file
// back together.
static int unpack_song(MusicSong* s, const uint8_t* data, int size) {
	In in = {data, size, size - 3};
	if (size < 4) return -1;
	int tracks = g1(&in), division = g2(&in);
	int tempos = 0, events[7] = {0}, midiSize = tracks * 10 + 14;
	in.pos = 0;
	for (int t = 0; t < tracks; t++) {
		for (int status = -1;;) {
			int event = g1(&in);
			if (in.pos > size) return -1;
			if (event != status) midiSize++;
			status = event & 15;
			if (event == 7) break;
			if (event == 23) tempos++;
			else if (status < 7) events[status]++;
			else return -1;
		}
	}
	int on = events[0], off = events[1], controls = events[2], wheels = events[3], pressures = events[4], keys = events[5], banks = events[6];
	midiSize += tempos * 5 + (on + off + controls + wheels + keys) * 2 + pressures + banks;
	int deltas = in.pos;
	for (int i = tracks + tempos + on + off + controls + wheels + pressures + keys + banks; i > 0; i--) varint(&in);
	midiSize += in.pos - deltas;
	int controlPos = in.pos, counts[C_COUNT] = {0}, at[C_COUNT];
	counts[C_BANK] = banks;
	for (int i = 0, c = 0; i < controls; i++) {
		c = (c + g1(&in)) & 0x7F;
		counts[controller_kind(c)]++;
	}
	int next = in.pos;
#define RUN(count) (next += (count), next - (count))
	at[C_KNOWN] = RUN(counts[C_KNOWN]);
	int keyPressurePos = RUN(keys), pressurePos = RUN(pressures), wheelHighPos = RUN(wheels);
	at[C_MOD_HIGH] = RUN(counts[C_MOD_HIGH]);
	at[C_VOL_HIGH] = RUN(counts[C_VOL_HIGH]);
	at[C_PAN_HIGH] = RUN(counts[C_PAN_HIGH]);
	int keyPos = RUN(on + off + keys), onPos = RUN(on);
	at[C_OTHER] = RUN(counts[C_OTHER]);
	int offPos = RUN(off);
	at[C_MOD_LOW] = RUN(counts[C_MOD_LOW]);
	at[C_VOL_LOW] = RUN(counts[C_VOL_LOW]);
	at[C_PAN_LOW] = RUN(counts[C_PAN_LOW]);
	at[C_BANK] = RUN(counts[C_BANK]);
	int wheelLowPos = RUN(wheels);
	at[C_NRPN_HIGH] = RUN(counts[C_NRPN_HIGH]);
	at[C_NRPN_LOW] = RUN(counts[C_NRPN_LOW]);
	at[C_RPN_HIGH] = RUN(counts[C_RPN_HIGH]);
	at[C_RPN_LOW] = RUN(counts[C_RPN_LOW]);
	int tempoPos = RUN(tempos * 3);
#undef RUN
	if (next > size) return -1;
	s->midi = malloc((size_t)midiSize);
	if (!s->midi) return -1;
	Out o = {s->midi, midiSize, 0};
	p4(&o, 0x4D546864);
	p4(&o, 6);
	p1(&o, 0);
	p1(&o, tracks > 1);
	p1(&o, tracks >> 8);
	p1(&o, tracks);
	p1(&o, division >> 8);
	p1(&o, division);
	in.pos = deltas;
	int channel = 0, key = 0, onSpeed = 0, offSpeed = 0, wheel = 0, pressure = 0, keyPressure = 0, controller = 0, eventPos = 0;
	int values[128] = {0};
	for (int t = 0; t < tracks; t++) {
		p4(&o, 0x4D54726B);
		int start = o.pos += 4;
		for (int status = -1;;) {
			pvarint(&o, varint(&in));
			int event = data[eventPos++], changed = event != status;
			status = event & 15;
			if (event == 7) {
				if (changed) p1(&o, 255);
				p1(&o, 47);
				p1(&o, 0);
				int length = o.pos - start, end = o.pos;
				o.pos = start - 4;
				p4(&o, (uint32_t)length);
				o.pos = end;
				break;
			}
			if (event == 23) {
				if (changed) p1(&o, 255);
				p1(&o, 81);
				p1(&o, 3);
				for (int i = 0; i < 3; i++) p1(&o, data[tempoPos++]);
				continue;
			}
			channel ^= event >> 4;
			static const uint8_t STATUS[7] = {144, 128, 176, 224, 208, 160, 192};
			if (changed) p1(&o, channel + STATUS[status]);
			if (status == 0 || status == 1) {
				int* speed = status == 0 ? &onSpeed : &offSpeed;
				key += (int8_t)data[keyPos++];
				*speed += (int8_t)data[status == 0 ? onPos++ : offPos++];
				p1(&o, key & 0x7F);
				p1(&o, *speed & 0x7F);
			} else if (status == 2) {
				controller = (controller + data[controlPos++]) & 0x7F;
				values[controller] += (int8_t)data[at[controller_kind(controller)]++];
				p1(&o, controller);
				p1(&o, values[controller] & 0x7F);
			} else if (status == 3) {
				wheel += (int8_t)data[wheelLowPos++];
				wheel += (int8_t)data[wheelHighPos++] * 128;
				p1(&o, wheel & 0x7F);
				p1(&o, wheel >> 7 & 0x7F);
			} else if (status == 4) {
				pressure += (int8_t)data[pressurePos++];
				p1(&o, pressure & 0x7F);
			} else if (status == 5) {
				key += (int8_t)data[keyPos++];
				keyPressure += (int8_t)data[keyPressurePos++];
				p1(&o, key & 0x7F);
				p1(&o, keyPressure & 0x7F);
			} else p1(&o, data[at[C_BANK]++]);
		}
	}
	s->midiSize = midiSize;
	return o.pos == midiSize ? 0 : -1;
}

// ---- the sequencer ----

#define MAX_TRACKS 64

typedef struct {
	In in;
	int tracks, division, tempo;
	int start[MAX_TRACKS], pos[MAX_TRACKS], time[MAX_TRACKS], status[MAX_TRACKS];
	int64_t offset;
} Decoder;

static void decoder_init(Decoder* d, const uint8_t* midi, int size) {
	memset(d, 0, sizeof(*d));
	d->in.data = midi;
	d->in.size = size;
	d->in.pos = 10;
	d->tracks = g2(&d->in);
	d->division = g2(&d->in);
	d->tempo = 500000;
	if (d->tracks > MAX_TRACKS) d->tracks = MAX_TRACKS;
	for (int i = 0; i < d->tracks && d->in.pos < size;) {
		int id = g4(&d->in), length = g4(&d->in);
		if (id == 0x4D54726B) d->start[i++] = d->in.pos;
		d->in.pos += length;
	}
	for (int i = 0; i < d->tracks; i++) {
		d->in.pos = d->start[i];
		d->time[i] = varint(&d->in);
		d->pos[i] = d->in.pos;
	}
}

static int decoder_over(const Decoder* d) {
	for (int i = 0; i < d->tracks; i++) if (d->pos[i] >= 0) return 0;
	return 1;
}

static int decoder_next_track(const Decoder* d) {
	int track = -1, least = INT32_MAX;
	for (int i = 0; i < d->tracks; i++) {
		if (d->pos[i] >= 0 && d->time[i] < least) {
			track = i;
			least = d->time[i];
		}
	}
	return track;
}

static int64_t decoder_time(const Decoder* d, int tick) {
	return d->offset + (int64_t)tick * d->tempo;
}

static int status_length(int status) {
	if (status < 192 || (status >= 224 && status < 240)) return 2;
	if (status < 224) return 1;
	return status == 241 || status == 243 ? 1 : status == 242 ? 2 : 0;
}

static int decoder_event_of(Decoder* d, int track, int status) {
	In* in = &d->in;
	if (status != 255) {
		int length = status_length(status), event = status;
		if (length >= 1) event |= g1(in) << 8;
		if (length >= 2) event |= g1(in) << 16;
		return event;
	}
	int type = g1(in), skip = varint(in), rc = 3;
	if (type == 47) rc = 1;
	else if (type == 81) {
		int tempo = g1(in) << 16;
		tempo |= g2(in);
		skip -= 3;
		d->offset += (int64_t)d->time[track] * (d->tempo - tempo);
		d->tempo = tempo;
		rc = 2;
	}
	in->pos += skip;
	return rc;
}

// 1 at the end of the track, otherwise an event if its lowest byte is 128 or more.
static int decoder_event(Decoder* d, int track) {
	In* in = &d->in;
	in->pos = d->pos[track];
	int status = in->pos < in->size ? in->data[in->pos] : 255;
	if (in->pos >= in->size) return 1;
	if (status & 0x80) {
		d->status[track] = status;
		in->pos++;
	} else status = d->status[track];
	if (status < 128) return 1;
	if (status != 240 && status != 247) return decoder_event_of(d, track, status);
	int length = varint(in);
	if (status == 247 && length > 0) {
		int inner = in->pos < in->size ? in->data[in->pos] : 0;
		if ((inner >= 241 && inner <= 243) || inner == 246 || inner == 248 || (inner >= 250 && inner <= 252) || inner == 254) {
			in->pos++;
			d->status[track] = inner;
			return decoder_event_of(d, track, inner);
		}
	}
	in->pos += length;
	return 0;
}

static void decoder_step(Decoder* d, int track) {
	d->time[track] += varint(&d->in);
	d->pos[track] = d->in.pos;
}

// ---- instruments ----

static MidiInstrument* wanted_instrument(MusicSong* s, int program) {
	for (int i = 0; i < s->instrumentCount; i++) if (s->instruments[i]->program == program) return s->instruments[i];
	MidiInstrument** more = realloc(s->instruments, sizeof(*more) * (size_t)(s->instrumentCount + 1));
	if (!more) return NULL;
	s->instruments = more;
	MidiInstrument* n = calloc(1, sizeof(*n));
	if (!n) return NULL;
	n->program = program;
	return more[s->instrumentCount++] = n;
}

// Finds which notes of which instruments the song plays, so that nothing else is read.
static int find_programs(MusicSong* s) {
	int bank[16] = {0}, program[16] = {0};
	Decoder* d = malloc(sizeof(*d));
	if (!d) return -1;
	bank[9] = program[9] = 128;
	decoder_init(d, s->midi, s->midiSize);
	while (!decoder_over(d)) {
		int track = decoder_next_track(d), time = d->time[track];
		while (d->time[track] == time) {
			int event = decoder_event(d, track);
			if (event == 1) {
				d->pos[track] = -1;
				break;
			}
			int kind = event & 0xF0, c = event & 15, a = event >> 8 & 0x7F, b = event >> 16 & 0x7F;
			if (kind == 176 && a == 0) bank[c] = (bank[c] & 0xFFE03FFF) + (b << 14);
			if (kind == 176 && a == 32) bank[c] = (bank[c] & 0xFFFFC07F) + (b << 7);
			if (kind == 192) program[c] = bank[c] + a;
			if (kind == 144 && b > 0) {
				MidiInstrument* n = wanted_instrument(s, program[c]);
				if (n) n->wanted[a] = 1;
			}
			decoder_step(d, track);
		}
	}
	free(d);
	return 0;
}

static int floor_div(int a, int b) {
	int sign = (int)((uint32_t)a >> 31);
	return (a + sign) / b - sign;
}

// A list of lengths that ends in a 0.
static int read_runs(In* b, int8_t* runs, int room) {
	int count = 0, v;
	while ((v = g1b(b)) != 0 && b->pos <= b->size) if (count < room) runs[count++] = (int8_t)v;
	return count;
}

static uint8_t* bytes_or_null(int size) {
	return size > 0 ? calloc((size_t)size, 1) : NULL;
}

// Bends a value of every note along a line through the given points.
static void bend(MidiInstrument* n, const uint8_t* points, int size, int isPan) {
	int note = 0, before = (int8_t)points[1] * (isPan ? 2 : 1), from = (int8_t)points[0];
	for (int at = 0; at <= size; at += 2) {
		int last = at == size, to = last ? 128 : (int8_t)points[at], value = last ? before : (int8_t)points[at + 1] * (isPan ? 2 : 1);
		int across = to - from, sum = across * before + across / 2;
		for (; note < to && note < 128; note++) {
			int v = before;
			if (at > 0 && !last) {
				v = floor_div(sum, across);
				sum += value - before;
			}
			if (isPan) {
				v += n->pan[note];
				n->pan[note] = (uint8_t)(v < 0 ? 0 : v > 128 ? 128 : v);
			} else n->strength[note] = (int8_t)((v * n->strength[note] + 32) >> 6);
		}
		from = to;
		before = value;
	}
}

static int instrument_decode(MidiInstrument* n, const uint8_t* data, int size) {
	In in = {data, size, 0}, *b = &in;
	int8_t groupRuns[256], panRuns[256], shapeRuns[256], soundRuns[256];
	uint8_t shapeOf[257] = {0};
	int groupCount = read_runs(b, groupRuns, 256), groupPos = b->pos;
	b->pos += groupCount + 1;
	int panCount = read_runs(b, panRuns, 256), panPos = b->pos;
	b->pos += panCount + 1;
	int shapeRunCount = read_runs(b, shapeRuns, 256);
	int maps = shapeRunCount + 1;
	if (maps <= 1) n->shapeCount = maps;
	else {
		int id = 1;
		n->shapeCount = 2;
		shapeOf[1] = 1;
		for (int i = 2; i < maps; i++) {
			int v = g1(b);
			if (v == 0) id = n->shapeCount++;
			else {
				if (v <= id) v--;
				id = v;
			}
			shapeOf[i] = (uint8_t)id;
		}
	}
	n->shapes = calloc((size_t)n->shapeCount, sizeof(NoteShape));
	if (!n->shapes) return -1;
	for (int i = 0; i < n->shapeCount; i++) {
		NoteShape* s = &n->shapes[i];
		int points = g1(b);
		s->attackSize = points * 2;
		s->attack = bytes_or_null(s->attackSize);
		points = g1(b);
		s->releaseSize = points > 0 ? points * 2 + 2 : 0;
		s->release = bytes_or_null(s->releaseSize);
		if ((s->attackSize && !s->attack) || (s->releaseSize && !s->release)) return -1;
		if (s->release) s->release[1] = 64;
	}
	uint8_t volumeBend[512], panBend[512];
	int volumeBends = g1(b) * 2, panBends = g1(b) * 2;
	int soundRunCount = read_runs(b, soundRuns, 256);
	for (int i = 0, sum = 0; i < 128; i++) n->pitch[i] = (int16_t)(sum += g1(b));
	for (int i = 0, sum = 0; i < 128; i++) {
		sum += g1(b);
		n->pitch[i] = (int16_t)(n->pitch[i] + (sum << 8));
	}
	for (int i = 0, left = 0, run = 0, id = 0; i < 128; i++, left--) {
		if (left == 0) {
			left = run < soundRunCount ? soundRuns[run++] : -1;
			id = varint(b);
		}
		n->pitch[i] = (int16_t)(n->pitch[i] + (((id - 1) & 2) << 14));
		n->soundId[i] = id;
	}
	for (int i = 0, left = 0, run = 0, group = 0; i < 128; i++) {
		if (n->soundId[i] == 0) continue;
		if (left == 0) {
			group = (int8_t)(groupPos < size ? data[groupPos] : 0) - 1;
			groupPos++;
			left = run < groupCount ? groupRuns[run++] : -1;
		}
		left--;
		n->group[i] = (int8_t)group;
	}
	for (int i = 0, left = 0, run = 0, pan = 0; i < 128; i++) {
		if (n->soundId[i] == 0) continue;
		if (left == 0) {
			pan = ((int8_t)(panPos < size ? data[panPos] : 0) + 16) * 4;
			panPos++;
			left = run < panCount ? panRuns[run++] : -1;
		}
		left--;
		n->pan[i] = (uint8_t)pan;
	}
	const NoteShape* shape = n->shapes;
	for (int i = 0, left = 0, run = 0; i < 128; i++) {
		if (n->soundId[i] == 0) continue;
		if (left == 0) {
			shape = &n->shapes[shapeOf[run] < n->shapeCount ? shapeOf[run] : 0];
			left = run < shapeRunCount ? shapeRuns[run++] : -1;
		}
		n->shape[i] = shape;
		left--;
	}
	for (int i = 0, left = 0, run = 0, strength = 0; i < 128; i++) {
		if (left == 0) {
			left = run < soundRunCount ? soundRuns[run++] : -1;
			if (n->soundId[i] > 0) strength = g1(b) + 1;
		}
		left--;
		n->strength[i] = (int8_t)strength;
	}
	n->volume = g1(b) + 1;
	for (int i = 0; i < n->shapeCount; i++) {
		NoteShape* s = &n->shapes[i];
		for (int k = 1; k < s->attackSize; k += 2) s->attack[k] = (uint8_t)g1(b);
		for (int k = 3; k < s->releaseSize - 2; k += 2) s->release[k] = (uint8_t)g1(b);
	}
	for (int k = 1; k < volumeBends; k += 2) volumeBend[k] = (uint8_t)g1(b);
	for (int k = 1; k < panBends; k += 2) panBend[k] = (uint8_t)g1(b);
	for (int i = 0; i < n->shapeCount; i++) {
		NoteShape* s = &n->shapes[i];
		for (int k = 2, sum = 0; k < s->releaseSize; k += 2) s->release[k] = (uint8_t)(sum += g1(b) + 1);
	}
	for (int i = 0; i < n->shapeCount; i++) {
		NoteShape* s = &n->shapes[i];
		for (int k = 2, sum = 0; k < s->attackSize; k += 2) s->attack[k] = (uint8_t)(sum += g1(b) + 1);
	}
	if (volumeBends) {
		int sum = g1(b);
		volumeBend[0] = (uint8_t)sum;
		for (int k = 2; k < volumeBends; k += 2) volumeBend[k] = (uint8_t)(sum += g1(b) + 1);
		bend(n, volumeBend, volumeBends, 0);
	}
	if (panBends) {
		int sum = g1(b);
		panBend[0] = (uint8_t)sum;
		for (int k = 2; k < panBends; k += 2) panBend[k] = (uint8_t)(sum += g1(b) + 1);
		bend(n, panBend, panBends, 1);
	}
	for (int i = 0; i < n->shapeCount; i++) n->shapes[i].decay = g1(b);
	for (int i = 0; i < n->shapeCount; i++) {
		NoteShape* s = &n->shapes[i];
		if (s->attack) s->attackRate = g1(b);
		if (s->release) s->releaseRate = g1(b);
		if (s->decay > 0) s->sustain = g1(b);
	}
	for (int i = 0; i < n->shapeCount; i++) n->shapes[i].vibratoSpeed = g1(b);
	for (int i = 0; i < n->shapeCount; i++) if (n->shapes[i].vibratoSpeed > 0) n->shapes[i].vibratoDepth = g1(b);
	for (int i = 0; i < n->shapeCount; i++) if (n->shapes[i].vibratoDepth > 0) n->shapes[i].vibratoDelay = g1(b);
	return b->pos <= size ? 0 : -1;
}

static const PcmSound* load_sample(MusicSong* s, Js5Cache* cache, SoundTables** tables, int id, size_t limit) {
	for (int i = 0; i < s->sampleCount; i++) if (s->samples[i]->id == id) return s->samples[i]->sound.samples ? &s->samples[i]->sound : NULL;
	if (s->sampleCount == s->sampleRoom) {
		int room = s->sampleRoom ? s->sampleRoom * 2 : 32;
		Sample** more = realloc(s->samples, sizeof(*more) * (size_t)room);
		if (!more) return NULL;
		s->samples = more;
		s->sampleRoom = room;
	}
	Sample* sample = calloc(1, sizeof(*sample));
	if (!sample) return NULL;
	sample->id = id;
	s->samples[s->sampleCount++] = sample; // kept even if it fails, so that it is tried once
	int isVorbis = id & 1, rc = -1;
	Js5Buffer data = {0};
	if (s->bytes < limit && js5_read_group(cache, isVorbis ? SOUND_SAMPLE_ARCHIVE : SOUND_EFFECT_ARCHIVE, (uint32_t)(id >> 2), NULL, &data) == 0) {
		if (!isVorbis) rc = sound_synth(data.data, data.size, &sample->sound, NULL);
		else {
			if (!*tables) *tables = sound_load_tables(cache);
			// Its size is written at the front, so what does not fit is never decoded.
			In in = {data.data, (int)data.size, 4};
			if (*tables && s->bytes + (uint32_t)g4(&in) <= limit) rc = sound_vorbis(*tables, data.data, data.size, &sample->sound);
		}
	}
	free(data.data);
	if (rc != 0 || !sample->sound.samples) {
		sound_free(&sample->sound);
		s->missing++;
		return NULL;
	}
	s->bytes += (size_t)sample->sound.length;
	return &sample->sound;
}

void music_free(MusicSong* s) {
	if (!s) return;
	for (int i = 0; i < s->instrumentCount; i++) {
		MidiInstrument* n = s->instruments[i];
		for (int k = 0; k < n->shapeCount && n->shapes; k++) {
			free(n->shapes[k].attack);
			free(n->shapes[k].release);
		}
		free(n->shapes);
		free(n);
	}
	for (int i = 0; i < s->sampleCount; i++) {
		sound_free(&s->samples[i]->sound);
		free(s->samples[i]);
	}
	free(s->instruments);
	free(s->samples);
	free(s->midi);
	free(s);
}

MusicSong* music_load(Js5Cache* cache, SoundTables** tables, int archive, int group, size_t limit, int (*stop)(void)) {
	Js5Buffer data = {0};
	MusicSong* s = NULL;
	if (js5_read_group(cache, archive, (uint32_t)group, NULL, &data) != 0) return NULL;
	s = calloc(1, sizeof(*s));
	int ok = s && unpack_song(s, data.data, (int)data.size) == 0;
	free(data.data);
	if (ok) ok = find_programs(s) == 0;
	for (int i = 0; ok && i < s->instrumentCount; i++) {
		MidiInstrument* n = s->instruments[i];
		memset(&data, 0, sizeof(data));
		if (js5_read_group(cache, MUSIC_INSTRUMENT_ARCHIVE, (uint32_t)n->program, NULL, &data) != 0) continue; // it stays silent
		if (instrument_decode(n, data.data, (int)data.size) != 0) n->shapeCount = n->shapes ? n->shapeCount : 0;
		else {
			for (int k = 0; k < 128 && ok; k++) {
				if (n->wanted[k] && n->soundId[k]) n->sounds[k] = load_sample(s, cache, tables, n->soundId[k] - 1, limit);
				if (stop && stop()) ok = 0;
			}
		}
		free(data.data);
	}
	if (ok) return s;
	music_free(s);
	return NULL;
}

size_t music_song_bytes(const MusicSong* s) {
	return s->bytes;
}

int music_song_missing(const MusicSong* s) {
	return s->missing;
}

// ---- playing ----

#define NOTES 256
#define TAILS 64
#define NONE (-1)

typedef struct {
	int16_t before, after;
	int8_t used, sounding; // a note whose sound is over stays until its key is let go
	SoundStream stream;
	const MidiInstrument* instrument;
	const PcmSound* sound;
	const NoteShape* shape;
	int channel, key, group;
	int gain, pan, basePitch, slide, slideFrom;
	int release, releaseAt, attack, attackAt, sustain; // release is -1 while the key is down
	int vibrato, ticks, untilTick, retrigger;
} Note;

struct MusicPlayer {
	const MusicSong* song;
	Decoder decoder;
	int track, tick, volume;
	int64_t eventTime, elapsed;
	int bank[16], program[16], firstProgram[16];
	int pan[16], modulation[16], wheel[16], wheelRange[16], level[16], expression[16], parameter[16];
	int slideTime[16], flags[16], offset[16], retriggerValue[16], retriggerRate[16];
	int16_t down[16][128], grouped[16][128];
	Note notes[NOTES];
	int head, tail;
	SoundStream tails[TAILS]; // what is left of notes that were cut short
	int8_t tailUsed[TAILS];
};

enum { FLAG_PEDAL = 1, FLAG_SLIDE = 2, FLAG_RETRIGGER = 4 };

static void unlink_note(MusicPlayer* p, int i) {
	Note* n = &p->notes[i];
	if (n->before == NONE) p->head = n->after;
	else p->notes[n->before].after = n->after;
	if (n->after == NONE) p->tail = n->before;
	else p->notes[n->after].before = n->before;
	n->used = 0;
	// Nothing may still point here once the place is used again.
	if (p->down[n->channel][n->key] == i) p->down[n->channel][n->key] = NONE;
	if (n->group >= 0 && p->grouped[n->channel][n->group] == i) p->grouped[n->channel][n->group] = NONE;
}

static void keep_tail(MusicPlayer* p, const SoundStream* s) {
	if (s->fade == 0 || s->ended) return;
	for (int i = 0; i < TAILS; i++) {
		if (p->tailUsed[i]) continue;
		p->tails[i] = *s;
		p->tailUsed[i] = 1;
		return;
	}
}

static void set_retrigger(MusicPlayer* p, int c, int value) {
	p->retriggerValue[c] = value;
	p->retriggerRate[c] = (int)(pow(2.0, (double)value * 5.4931640625E-4) * 2097152.0 + 0.5);
}

static void release_slides(MusicPlayer* p, int c) {
	if (!(p->flags[c] & FLAG_SLIDE)) return;
	for (int i = p->head; i != NONE; i = p->notes[i].after) {
		Note* n = &p->notes[i];
		if (n->channel == c && p->down[c][n->key] == NONE && n->release < 0) n->release = 0;
	}
}

static void reset_retrigger(MusicPlayer* p, int c) {
	if (!(p->flags[c] & FLAG_RETRIGGER)) return;
	for (int i = p->head; i != NONE; i = p->notes[i].after) if (p->notes[i].channel == c) p->notes[i].retrigger = 0;
}

static void reset_controls(MusicPlayer* p, int c) {
	p->level[c] = 12800;
	p->pan[c] = 8192;
	p->expression[c] = 16383;
	p->wheel[c] = 8192;
	p->modulation[c] = 0;
	p->slideTime[c] = 8192;
	release_slides(p, c);
	reset_retrigger(p, c);
	p->flags[c] = 0;
	p->parameter[c] = 32767;
	p->wheelRange[c] = 256;
	p->offset[c] = 0;
	set_retrigger(p, c, 8192);
}

static void sound_off(MusicPlayer* p, int c) {
	for (int i = p->head, next; i != NONE; i = next) {
		Note* n = &p->notes[i];
		next = n->after;
		if (c >= 0 && n->channel != c) continue;
		if (n->sounding) {
			stream_release(&n->stream, TICK);
			keep_tail(p, &n->stream);
		}
		unlink_note(p, i);
	}
}

static void notes_off(MusicPlayer* p, int c) {
	for (int i = p->head; i != NONE; i = p->notes[i].after) {
		Note* n = &p->notes[i];
		if (n->channel != c || n->release >= 0) continue;
		p->down[c][n->key] = NONE;
		n->release = 0;
	}
}

static void stop_all(MusicPlayer* p) {
	sound_off(p, -1);
	for (int c = 0; c < 16; c++) {
		reset_controls(p, c);
		p->program[c] = p->firstProgram[c];
		p->bank[c] = p->firstProgram[c] & ~0x7F;
	}
}

static int note_pitch(const MusicPlayer* p, const Note* n) {
	const NoteShape* s = n->shape;
	int c = n->channel, pitch = (n->slideFrom * n->slide >> 12) + n->basePitch;
	pitch += p->wheelRange[c] * (p->wheel[c] - 8192) >> 12;
	if (s->vibratoSpeed > 0 && (s->vibratoDepth > 0 || p->modulation[c] > 0)) {
		int depth = s->vibratoDepth << 2, delay = s->vibratoDelay << 1;
		if (delay > n->ticks) depth = n->ticks * depth / delay;
		depth += p->modulation[c] >> 7;
		pitch += (int)((double)depth * sin((double)(n->vibrato & 0x1FF) * 0.01227184630308513));
	}
	int rate = (int)((double)(n->sound->rate * 256) * pow(2.0, (double)pitch * 3.255208333333333E-4) / (double)SOUND_RATE + 0.5);
	return rate >= 1 ? rate : 1;
}

static int along(const uint8_t* points, int size, int at, int time) {
	int value = (int8_t)points[at + 1];
	if (at < size - 2) {
		int from = points[at] << 8, to = points[at + 2] << 8;
		value += ((int8_t)points[at + 3] - value) * (time - from) / (to - from);
	}
	return value;
}

static int note_volume(const MusicPlayer* p, const Note* n) {
	const NoteShape* s = n->shape;
	int c = n->channel;
	int v = (p->level[c] * p->expression[c] + 4096) >> 13;
	v = (v * v + 16384) >> 15;
	v = (n->gain * v + 16384) >> 15;
	v = (v * p->volume + 128) >> 8;
	v = (256 * v + 128) >> 8;
	if (s->decay > 0) v = (int)(pow(0.5, (double)n->sustain * 1.953125E-5 * (double)s->decay) * (double)v + 0.5);
	if (s->attack) v = (along(s->attack, s->attackSize, n->attackAt, n->attack) * v + 32) >> 6;
	if (n->release > 0 && s->release) v = (v * along(s->release, s->releaseSize, n->releaseAt, n->release) + 32) >> 6;
	return v;
}

static int note_pan(const MusicPlayer* p, const Note* n) {
	int pan = p->pan[n->channel];
	return pan < 8192 ? (n->pan * pan + 32) >> 6 : 16384 - (((128 - n->pan) * (16384 - pan) + 32) >> 6);
}

static void start_inside(MusicPlayer* p, Note* n, int repeats) {
	const PcmSound* s = n->sound;
	int length = s->length, offset = p->offset[n->channel], at;
	if (repeats && s->pingPong) {
		int mirrored = length + length - s->start;
		length <<= 8;
		at = (int)((int64_t)mirrored * offset >> 6);
		if (at >= length) {
			stream_reverse(&n->stream);
			at = length + length - at - 1;
		}
	} else at = (int)((int64_t)length * offset >> 6);
	stream_set_position(&n->stream, at);
}

static void note_off(MusicPlayer* p, int c, int key) {
	int i = p->down[c][key];
	if (i == NONE) return;
	p->down[c][key] = NONE;
	if (!(p->flags[c] & FLAG_SLIDE)) {
		p->notes[i].release = 0;
		return;
	}
	for (int k = p->head; k != NONE; k = p->notes[k].after) {
		if (p->notes[k].channel == c && p->notes[k].release < 0 && k != i) {
			p->notes[i].release = 0;
			break;
		}
	}
}

static const MidiInstrument* find_instrument(const MusicSong* s, int program) {
	for (int i = 0; i < s->instrumentCount; i++) if (s->instruments[i]->program == program) return s->instruments[i];
	return NULL;
}

static void note_on(MusicPlayer* p, int c, int key, int speed) {
	note_off(p, c, key);
	if (p->flags[c] & FLAG_SLIDE) {
		for (int i = p->tail; i != NONE; i = p->notes[i].before) {
			Note* n = &p->notes[i];
			if (n->channel != c || n->release >= 0) continue;
			p->down[c][n->key] = NONE;
			p->down[c][key] = (int16_t)i;
			int now = n->basePitch + (n->slide * n->slideFrom >> 12);
			n->slide = 4096;
			n->basePitch += (key - n->key) * 256;
			n->slideFrom = now - n->basePitch;
			n->key = key;
			return;
		}
	}
	const MidiInstrument* m = find_instrument(p->song, p->program[c]);
	if (!m || !m->sounds[key] || !m->shape[key]) return;
	int i = 0;
	while (i < NOTES && p->notes[i].used) i++;
	if (i == NOTES) return;
	Note* n = &p->notes[i];
	memset(n, 0, sizeof(*n));
	n->used = n->sounding = 1;
	n->sound = m->sounds[key];
	n->instrument = m;
	n->channel = c;
	n->shape = m->shape[key];
	n->group = m->group[key];
	n->key = key;
	n->gain = (m->strength[key] * speed * speed * m->volume + 1024) >> 11;
	n->pan = m->pan[key];
	n->basePitch = (key << 8) - (m->pitch[key] & 0x7FFF);
	n->release = -1;
	stream_start(&n->stream, n->sound, note_pitch(p, n), p->offset[c] == 0 ? note_volume(p, n) : 0, note_pan(p, n));
	if (p->offset[c] != 0) start_inside(p, n, m->pitch[key] < 0);
	if (m->pitch[key] < 0) n->stream.loops = -1;
	if (n->group >= 0) {
		int old = p->grouped[c][n->group];
		if (old != NONE && p->notes[old].release < 0) {
			p->down[c][p->notes[old].key] = NONE;
			p->notes[old].release = 0;
		}
		p->grouped[c][n->group] = (int16_t)i;
	}
	n->before = (int16_t)p->tail;
	n->after = NONE;
	if (p->tail == NONE) p->head = i;
	else p->notes[p->tail].after = (int16_t)i;
	p->tail = i;
	p->down[c][key] = (int16_t)i;
}

static void set_high(int* v, int b) {
	*v = (*v & ~0x3F80) + (b << 7);
}

static void set_low(int* v, int b) {
	*v = (*v & ~0x7F) + b;
}

static void control(MusicPlayer* p, int c, int a, int b) {
	switch (a) {
		case 0: p->bank[c] = (b << 14) + (p->bank[c] & 0xFFE03FFF); break;
		case 32: set_high(&p->bank[c], b); break;
		case 1: set_high(&p->modulation[c], b); break;
		case 33: set_low(&p->modulation[c], b); break;
		case 5: set_high(&p->slideTime[c], b); break;
		case 37: set_low(&p->slideTime[c], b); break;
		case 7: set_high(&p->level[c], b); break;
		case 39: set_low(&p->level[c], b); break;
		case 10: set_high(&p->pan[c], b); break;
		case 42: set_low(&p->pan[c], b); break;
		case 11: set_high(&p->expression[c], b); break;
		case 43: set_low(&p->expression[c], b); break;
		case 16: set_high(&p->offset[c], b); break;
		case 48: set_low(&p->offset[c], b); break;
		case 64:
			if (b >= 64) p->flags[c] |= FLAG_PEDAL;
			else p->flags[c] &= ~FLAG_PEDAL;
			break;
		case 65:
			if (b >= 64) p->flags[c] |= FLAG_SLIDE;
			else {
				release_slides(p, c);
				p->flags[c] &= ~FLAG_SLIDE;
			}
			break;
		case 81:
			if (b >= 64) p->flags[c] |= FLAG_RETRIGGER;
			else {
				reset_retrigger(p, c);
				p->flags[c] &= ~FLAG_RETRIGGER;
			}
			break;
		case 99: p->parameter[c] = (b << 7) + (p->parameter[c] & 0x7F); break;
		case 98: p->parameter[c] = (p->parameter[c] & 0x3F80) + b; break;
		case 101: p->parameter[c] = (b << 7) + (p->parameter[c] & 0x7F) + 16384; break;
		case 100: p->parameter[c] = b + (p->parameter[c] & 0x3F80) + 16384; break;
		case 6: if (p->parameter[c] == 16384) set_high(&p->wheelRange[c], b); break;
		case 38: if (p->parameter[c] == 16384) set_low(&p->wheelRange[c], b); break;
		case 17: set_retrigger(p, c, (b << 7) + (p->retriggerValue[c] & ~0x3F80)); break;
		case 49: set_retrigger(p, c, (p->retriggerValue[c] & ~0x7F) + b); break;
		case 120: sound_off(p, c); break;
		case 121: reset_controls(p, c); break;
		case 123: notes_off(p, c); break;
	}
}

static void dispatch(MusicPlayer* p, int event) {
	int c = event & 15, a = event >> 8 & 0x7F, b = event >> 16 & 0x7F;
	switch (event & 0xF0) {
		case 128: note_off(p, c, a); break;
		case 144:
			if (b > 0) note_on(p, c, a, b);
			else note_off(p, c, a);
			break;
		case 176: control(p, c, a, b); break;
		case 192: {
			int program = p->bank[c] + a;
			if (p->program[c] == program) break;
			p->program[c] = program;
			for (int i = 0; i < 128; i++) p->grouped[c][i] = NONE;
			break;
		}
		case 224: p->wheel[c] = (event >> 9 & 0x3F80) + ((event & 0x7FBE) >> 8); break;
		default: if ((event & 0xFF) == 255) stop_all(p);
	}
}

static void next_events(MusicPlayer* p) {
	Decoder* d = &p->decoder;
	int track = p->track, tick = p->tick;
	int64_t time = p->eventTime;
	while (p->tick == tick) {
		while (tick == d->time[track]) {
			int event = decoder_event(d, track);
			if (event == 1) {
				d->pos[track] = -1;
				if (decoder_over(d)) {
					stop_all(p);
					p->song = NULL;
					return;
				}
				break;
			}
			if (event & 0x80) dispatch(p, event);
			decoder_step(d, track);
		}
		track = decoder_next_track(d);
		tick = d->time[track];
		time = decoder_time(d, tick);
	}
	p->track = track;
	p->tick = tick;
	p->eventTime = time;
}

static int rate_of(double exponent) {
	return (int)(pow(2.0, exponent) * 128.0 + 0.5);
}

// Moves a note on by a hundredth of a second. Returns 1 once its sound is over, after putting out the last of it.
static int next_tick(MusicPlayer* p, int i, int32_t* out, int left) {
	Note* n = &p->notes[i];
	const NoteShape* s = n->shape;
	n->untilTick = TICK;
	if (n->release >= 0 && stream_out_of_bounds(&n->stream)) {
		unlink_note(p, i);
		return 1;
	}
	if (n->slide > 0) {
		n->slide -= (int)(pow(2.0, (double)p->slideTime[n->channel] * 4.921259842519685E-4) * 16.0 + 0.5);
		if (n->slide < 0) n->slide = 0;
	}
	stream_set_rate(&n->stream, note_pitch(p, n));
	n->vibrato += s->vibratoSpeed;
	n->ticks++;
	double height = (double)((n->key - 60) * 256 + (n->slide * n->slideFrom >> 12)) * 5.086263020833333E-6;
	int over = 0;
	if (s->decay > 0) {
		n->sustain += s->sustain > 0 ? rate_of(height * (double)s->sustain) : 128;
		if (n->sustain * s->decay >= 819200) over = 1;
	}
	if (s->attack) {
		n->attack += s->attackRate > 0 ? rate_of((double)s->attackRate * height) : 128;
		while (n->attackAt < s->attackSize - 2 && n->attack > s->attack[n->attackAt + 2] << 8) n->attackAt += 2;
		if (n->attackAt == s->attackSize - 2 && s->attack[n->attackAt + 1] == 0) over = 1;
	}
	if (n->release >= 0 && s->release && !(p->flags[n->channel] & FLAG_PEDAL) && (n->group < 0 || p->grouped[n->channel][n->group] != i)) {
		n->release += s->releaseRate > 0 ? rate_of((double)s->releaseRate * height) : 128;
		while (n->releaseAt < s->releaseSize - 2 && n->release > s->release[n->releaseAt + 2] << 8) n->releaseAt += 2;
		if (n->releaseAt == s->releaseSize - 2) over = 1;
	}
	if (!over) {
		stream_fade(&n->stream, n->untilTick, note_volume(p, n), note_pan(p, n));
		return 0;
	}
	stream_release(&n->stream, n->untilTick);
	stream_read(&n->stream, out, left);
	keep_tail(p, &n->stream);
	n->sounding = 0;
	if (n->release >= 0) unlink_note(p, i);
	return 1;
}

// Some channels start their notes over and over while the key is down.
static void read_note(MusicPlayer* p, Note* n, int32_t* out, int count, int whole) {
	if ((p->flags[n->channel] & FLAG_RETRIGGER) && n->release < 0) {
		int step = p->retriggerRate[n->channel] / SOUND_RATE, repeats = n->instrument->pitch[n->key] < 0;
		while (step > 0) {
			int until = (step + 1048575 - n->retrigger) / step;
			if (count < until) {
				n->retrigger += count * step;
				break;
			}
			count -= until;
			stream_read(&n->stream, out, until);
			int fade = SOUND_RATE / 100;
			if (262144 / step < fade) fade = 262144 / step;
			SoundStream old = n->stream;
			int volume = old.volume == SOUND_RELEASED ? 0 : old.volume;
			n->retrigger += step * until - 1048576;
			stream_start(&n->stream, n->sound, abs(old.rate), p->offset[n->channel] == 0 ? volume : 0, old.pan < 0 ? -1 : old.pan);
			if (p->offset[n->channel] != 0) {
				start_inside(p, n, repeats);
				stream_fade(&n->stream, fade, volume, n->stream.pan < 0 ? -1 : n->stream.pan);
			}
			if (repeats) n->stream.loops = -1;
			out += until * 2;
			whole -= until;
			stream_release(&old, fade);
			stream_read(&old, out, whole);
			keep_tail(p, &old);
		}
	}
	stream_read(&n->stream, out, count);
}

static void read_notes(MusicPlayer* p, int32_t* out, int count) {
	for (int i = 0; i < TAILS; i++) {
		if (!p->tailUsed[i]) continue;
		stream_read(&p->tails[i], out, count);
		if (p->tails[i].ended) p->tailUsed[i] = 0;
	}
	for (int i = p->head, next; i != NONE; i = next) {
		Note* n = &p->notes[i];
		next = n->after;
		if (!n->sounding) {
			if (n->release >= 0) unlink_note(p, i);
			continue;
		}
		int left = count;
		int32_t* to = out;
		for (;;) {
			if (left <= n->untilTick) {
				read_note(p, n, to, left, left);
				n->untilTick -= left;
				break;
			}
			int now = n->untilTick;
			read_note(p, n, to, now, left);
			left -= now;
			to += now * 2;
			if (next_tick(p, i, to, left)) break;
		}
	}
}

void music_read(MusicPlayer* p, int32_t* out, int count) {
	if (p->song) {
		int perSample = p->decoder.division * 1000000 / SOUND_RATE;
		do {
			int64_t end = p->elapsed + (int64_t)count * perSample;
			if (p->eventTime - end >= 0) {
				p->elapsed = end;
				break;
			}
			int now = (int)((p->eventTime + perSample - p->elapsed - 1) / perSample);
			p->elapsed += (int64_t)perSample * now;
			read_notes(p, out, now);
			count -= now;
			out += now * 2;
			next_events(p);
		} while (p->song);
	}
	read_notes(p, out, count);
}

MusicPlayer* music_player_new(void) {
	MusicPlayer* p = calloc(1, sizeof(*p));
	if (!p) return NULL;
	p->volume = 256;
	p->head = p->tail = NONE;
	p->firstProgram[9] = 128;
	memset(p->down, 0xFF, sizeof(p->down));
	memset(p->grouped, 0xFF, sizeof(p->grouped));
	stop_all(p);
	return p;
}

void music_player_free(MusicPlayer* p) {
	free(p);
}

void music_play(MusicPlayer* p, const MusicSong* s) {
	music_stop(p);
	p->song = s;
	p->elapsed = 0;
	decoder_init(&p->decoder, s->midi, s->midiSize);
	p->track = decoder_next_track(&p->decoder);
	if (p->track < 0 || p->decoder.division < 1) {
		p->song = NULL;
		return;
	}
	p->tick = p->decoder.time[p->track];
	p->eventTime = decoder_time(&p->decoder, p->tick);
}

void music_stop(MusicPlayer* p) {
	stop_all(p);
	p->song = NULL;
}

int music_playing(const MusicPlayer* p) {
	return p->song != NULL;
}

void music_set_volume(MusicPlayer* p, int volume) {
	p->volume = volume;
}

int music_volume(const MusicPlayer* p) {
	return p->volume;
}

int music_voices(const MusicPlayer* p) {
	int count = 0;
	for (int i = 0; i < NOTES; i++) count += p->notes[i].used && p->notes[i].sounding;
	for (int i = 0; i < TAILS; i++) count += p->tailUsed[i];
	return count;
}
