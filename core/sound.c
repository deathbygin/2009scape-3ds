#include "sound.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// The original relies on numbers wrapping around.
#pragma GCC optimize("wrapv")

#define PI 3.141592653589793

void sound_free(PcmSound* s) {
	free(s->samples);
	memset(s, 0, sizeof(*s));
}

// ---- sound effects ----

typedef struct {
	const uint8_t* data;
	size_t size, pos;
} Reader;

static int g1(Reader* r) {
	return r->pos < r->size ? r->data[r->pos++] : (r->pos++, 0);
}

static int g2(Reader* r) {
	int high = g1(r);
	return high << 8 | g1(r);
}

static int g4(Reader* r) {
	int high = g2(r);
	return (int)((uint32_t)high << 16 | (uint32_t)g2(r));
}

static int peek(const Reader* r) {
	return r->pos < r->size ? r->data[r->pos] : 0;
}

static int gsmart(Reader* r) {
	return peek(r) < 128 ? g1(r) - 64 : g2(r) - 0xc000;
}

static int gsmarts(Reader* r) {
	return peek(r) >= 128 ? g2(r) - 0x8000 : g1(r);
}

typedef struct {
	int wave, low, high;
	int stages;
	uint16_t times[256], levels[256];
	int phase, level, slope, nextTime, time;
} Envelope;

typedef struct {
	int pairs[2], unity[2];
	int gain[2][2][4], octave[2][2][4];
	float real[2][8], realInverse;
	int whole[2][8], inverse;
} Filter;

typedef struct {
	int used;
	Envelope phase, amplitude, phaseMod, phaseModAmp, ampMod, ampModAmp, gateClosed, gateOpen, filterEnvelope;
	int hasPhaseMod, hasAmpMod, hasGate;
	int volume[10], semitone[10], delay[10];
	int reverbDelay, reverbVolume, length, start;
	Filter filter;
} Instrument;

static int8_t* noise;
static int16_t* sine;

// The same made-up noise every time, from Java's random numbers started at 0.
static int load_waves(void) {
	if (sine) return 0;
	int8_t* n = malloc(32768);
	int16_t* s = malloc(32768 * sizeof(int16_t));
	if (!n || !s) {
		free(n);
		free(s);
		return -1;
	}
	uint64_t seed = 0x5DEECE66DULL;
	for (int i = 0; i < 32768; i++) {
		seed = (seed * 0x5DEECE66DULL + 0xB) & ((1ULL << 48) - 1);
		n[i] = (int8_t)(((int32_t)(seed >> 16) & 2) - 1);
		s[i] = (int16_t)(sin((double)i / 5215.1903) * 16384.0);
	}
	noise = n;
	sine = s;
	return 0;
}

static void envelope_stages(Envelope* e, Reader* r) {
	e->stages = g1(r);
	for (int i = 0; i < e->stages; i++) {
		e->times[i] = (uint16_t)g2(r);
		e->levels[i] = (uint16_t)g2(r);
	}
}

static void envelope_default(Envelope* e) {
	memset(e, 0, sizeof(*e));
	e->stages = 2;
	e->times[1] = e->levels[1] = 65535;
}

static void envelope_decode(Envelope* e, Reader* r) {
	envelope_default(e);
	e->wave = g1(r);
	e->low = g4(r);
	e->high = g4(r);
	envelope_stages(e, r);
}

static void envelope_reset(Envelope* e) {
	e->nextTime = e->phase = e->slope = e->level = e->time = 0;
}

static inline int envelope_next(Envelope* e, int duration) {
	if (e->time >= e->nextTime) {
		e->level = e->levels[e->phase++] << 15;
		if (e->phase >= e->stages) e->phase = e->stages - 1;
		e->nextTime = (int)((double)e->times[e->phase] / 65536.0 * (double)duration);
		if (e->nextTime > e->time) e->slope = ((e->levels[e->phase] << 15) - e->level) / (e->nextTime - e->time);
	}
	e->level += e->slope;
	e->time++;
	return (e->level - e->slope) >> 15;
}

static void filter_decode(Filter* f, Reader* r, Envelope* envelope) {
	int pairs = g1(r);
	memset(f, 0, sizeof(*f));
	f->pairs[0] = pairs >> 4;
	f->pairs[1] = pairs & 15;
	if (pairs == 0) return;
	if (f->pairs[0] > 4) f->pairs[0] = 4;
	if (f->pairs[1] > 4) f->pairs[1] = 4;
	f->unity[0] = g2(r);
	f->unity[1] = g2(r);
	int flags = g1(r);
	for (int c = 0; c < 2; c++) {
		for (int p = 0; p < f->pairs[c]; p++) {
			f->octave[c][0][p] = g2(r);
			f->gain[c][0][p] = g2(r);
		}
	}
	for (int c = 0; c < 2; c++) {
		for (int p = 0; p < f->pairs[c]; p++) {
			if ((flags & 1 << c * 4 << p) == 0) {
				f->octave[c][1][p] = f->octave[c][0][p];
				f->gain[c][1][p] = f->gain[c][0][p];
			} else {
				f->octave[c][1][p] = g2(r);
				f->gain[c][1][p] = g2(r);
			}
		}
	}
	if (flags != 0 || f->unity[1] != f->unity[0]) envelope_stages(envelope, r);
}

static float filter_amplitude(const Filter* f, int c, int p, float t) {
	float gain = (float)f->gain[c][0][p] + t * (float)(f->gain[c][1][p] - f->gain[c][0][p]);
	float db = gain * 0.0015258789f;
	return 1.0f - (float)pow(10.0, -db / 20.0f);
}

static float filter_phase(const Filter* f, int c, int p, float t) {
	float at = (float)f->octave[c][0][p] + t * (float)(f->octave[c][1][p] - f->octave[c][0][p]);
	float octave = at * 1.2207031E-4f;
	float frequency = (float)pow(2.0, octave) * 32.703197f;
	return frequency * 3.1415927f / 11025.0f;
}

static int filter_compute(Filter* f, int c, float t) {
	if (c == 0) {
		float gain = (float)f->unity[0] + (float)(f->unity[1] - f->unity[0]) * t;
		float db = gain * 0.0030517578f;
		f->realInverse = (float)pow(0.1, db / 20.0f);
		f->inverse = (int)(f->realInverse * 65536.0f);
	}
	if (f->pairs[c] == 0) return 0;
	float* k = f->real[c];
	float amplitude = filter_amplitude(f, c, 0, t);
	k[0] = -2.0f * amplitude * (float)cos(filter_phase(f, c, 0, t));
	k[1] = amplitude * amplitude;
	for (int i = 1; i < f->pairs[c]; i++) {
		amplitude = filter_amplitude(f, c, i, t);
		float linear = -2.0f * amplitude * (float)cos(filter_phase(f, c, i, t)), square = amplitude * amplitude;
		k[i * 2 + 1] = k[i * 2 - 1] * square;
		k[i * 2] = k[i * 2 - 1] * linear + k[i * 2 - 2] * square;
		for (int j = i * 2 - 1; j >= 2; j--) k[j] += k[j - 1] * linear + k[j - 2] * square;
		k[1] += k[0] * linear + square;
		k[0] += linear;
	}
	if (c == 0) for (int i = 0; i < f->pairs[0] * 2; i++) k[i] *= f->realInverse;
	for (int i = 0; i < f->pairs[c] * 2; i++) f->whole[c][i] = (int)(k[i] * 65536.0f);
	return f->pairs[c] * 2;
}

static void instrument_decode(Instrument* n, Reader* r) {
	memset(n, 0, sizeof(*n));
	n->used = 1;
	envelope_decode(&n->phase, r);
	envelope_decode(&n->amplitude, r);
	if ((n->hasPhaseMod = g1(r) != 0)) {
		r->pos--;
		envelope_decode(&n->phaseMod, r);
		envelope_decode(&n->phaseModAmp, r);
	}
	if ((n->hasAmpMod = g1(r) != 0)) {
		r->pos--;
		envelope_decode(&n->ampMod, r);
		envelope_decode(&n->ampModAmp, r);
	}
	if ((n->hasGate = g1(r) != 0)) {
		r->pos--;
		envelope_decode(&n->gateClosed, r);
		envelope_decode(&n->gateOpen, r);
	}
	for (int i = 0; i < 10; i++) {
		int volume = gsmarts(r);
		if (volume == 0) break;
		n->volume[i] = volume;
		n->semitone[i] = gsmart(r);
		n->delay[i] = gsmarts(r);
	}
	n->reverbDelay = gsmarts(r);
	n->reverbVolume = gsmarts(r);
	n->length = g2(r);
	n->start = g2(r);
	envelope_default(&n->filterEnvelope);
	filter_decode(&n->filter, r, &n->filterEnvelope);
}

static inline int wave_at(int phase, int amplitude, int wave) {
	if (wave == 1) return (phase & 0x7FFF) < 16384 ? amplitude : -amplitude;
	if (wave == 2) return sine[phase & 0x7FFF] * amplitude >> 14;
	if (wave == 3) return ((phase & 0x7FFF) * amplitude >> 14) - amplitude;
	if (wave == 4) return noise[phase / 2607 & 0x7FFF] * amplitude;
	return 0;
}

static inline int scaled(int sample, int by) {
	return (int)((int64_t)sample * by >> 16);
}

static void instrument_filter(Instrument* n, int* out, int count) {
	Filter* f = &n->filter;
	if (f->pairs[0] <= 0 && f->pairs[1] <= 0) return;
	envelope_reset(&n->filterEnvelope);
	int at = envelope_next(&n->filterEnvelope, count + 1);
	int ahead = filter_compute(f, 0, (float)at / 65536.0f), back = filter_compute(f, 1, (float)at / 65536.0f);
	if (count < ahead + back) return;
	const int *in = f->whole[0], *fed = f->whole[1];
	int i = 0, limit = back;
	if (back > count - ahead) limit = count - ahead;
	for (; i < limit; i++) {
		int v = scaled(out[i + ahead], f->inverse);
		for (int j = 0; j < ahead; j++) v += scaled(out[i + ahead - j - 1], in[j]);
		for (int j = 0; j < i; j++) v -= scaled(out[i - j - 1], fed[j]);
		out[i] = v;
		at = envelope_next(&n->filterEnvelope, count + 1);
	}
	limit = 128;
	for (;;) {
		if (limit > count - ahead) limit = count - ahead;
		for (; i < limit; i++) {
			int v = scaled(out[i + ahead], f->inverse);
			for (int j = 0; j < ahead; j++) v += scaled(out[i + ahead - j - 1], in[j]);
			for (int j = 0; j < back; j++) v -= scaled(out[i - j - 1], fed[j]);
			out[i] = v;
			at = envelope_next(&n->filterEnvelope, count + 1);
		}
		if (i >= count - ahead) break;
		ahead = filter_compute(f, 0, (float)at / 65536.0f);
		back = filter_compute(f, 1, (float)at / 65536.0f);
		limit += 128;
	}
	for (; i < count; i++) {
		int v = 0;
		for (int j = i + ahead - count; j < ahead; j++) v += scaled(out[i + ahead - j - 1], in[j]);
		for (int j = 0; j < back; j++) v -= scaled(out[i - j - 1], fed[j]);
		out[i] = v;
	}
}

static void instrument_render(Instrument* n, int* out, int count) {
	memset(out, 0, sizeof(int) * (size_t)count);
	if (n->length < 10) return;
	double perMs = (double)count / (double)n->length;
	int phaseRange = 0, phaseLow = 0, phaseAt = 0, ampRange = 0, ampLow = 0, ampAt = 0;
	envelope_reset(&n->phase);
	envelope_reset(&n->amplitude);
	if (n->hasPhaseMod) {
		envelope_reset(&n->phaseMod);
		envelope_reset(&n->phaseModAmp);
		phaseRange = (int)((double)(n->phaseMod.high - n->phaseMod.low) * 32.768 / perMs);
		phaseLow = (int)((double)n->phaseMod.low * 32.768 / perMs);
	}
	if (n->hasAmpMod) {
		envelope_reset(&n->ampMod);
		envelope_reset(&n->ampModAmp);
		ampRange = (int)((double)(n->ampMod.high - n->ampMod.low) * 32.768 / perMs);
		ampLow = (int)((double)n->ampMod.low * 32.768 / perMs);
	}
	int voices = 0, first[5], volume[5], range[5], low[5], at[5];
	for (int i = 0; i < 5; i++) {
		if (n->volume[i] == 0) continue;
		at[voices] = 0;
		first[voices] = (int)((double)n->delay[i] * perMs);
		volume[voices] = (n->volume[i] << 14) / 100;
		range[voices] = (int)((double)(n->phase.high - n->phase.low) * 32.768 * pow(1.0057929410678534, n->semitone[i]) / perMs);
		low[voices++] = (int)((double)n->phase.low * 32.768 / perMs);
	}
	for (int i = 0; i < count; i++) {
		int phase = envelope_next(&n->phase, count), amplitude = envelope_next(&n->amplitude, count);
		if (n->hasPhaseMod) {
			int level = envelope_next(&n->phaseMod, count), strength = envelope_next(&n->phaseModAmp, count);
			phase += wave_at(phaseAt, strength, n->phaseMod.wave) >> 1;
			phaseAt += (level * phaseRange >> 16) + phaseLow;
		}
		if (n->hasAmpMod) {
			int level = envelope_next(&n->ampMod, count), strength = envelope_next(&n->ampModAmp, count);
			amplitude = amplitude * ((wave_at(ampAt, strength, n->ampMod.wave) >> 1) + 32768) >> 15;
			ampAt += (level * ampRange >> 16) + ampLow;
		}
		for (int v = 0; v < voices; v++) {
			int to = i + first[v];
			if (to >= count) continue;
			out[to] += wave_at(at[v], amplitude * volume[v] >> 15, n->phase.wave);
			at[v] += (phase * range[v] >> 16) + low[v];
		}
	}
	if (n->hasGate) {
		envelope_reset(&n->gateClosed);
		envelope_reset(&n->gateOpen);
		int counter = 0, closed = 1;
		for (int i = 0; i < count; i++) {
			int shut = envelope_next(&n->gateClosed, count), open = envelope_next(&n->gateOpen, count);
			int until = n->gateClosed.low + ((n->gateClosed.high - n->gateClosed.low) * (closed ? shut : open) >> 8);
			counter += 256;
			if (counter >= until) {
				counter = 0;
				closed = !closed;
			}
			if (closed) out[i] = 0;
		}
	}
	if (n->reverbDelay > 0 && n->reverbVolume > 0) {
		int delay = (int)((double)n->reverbDelay * perMs);
		for (int i = delay; i < count; i++) out[i] += out[i - delay] * n->reverbVolume / 100;
	}
	instrument_filter(n, out, count);
	for (int i = 0; i < count; i++) {
		if (out[i] < -32768) out[i] = -32768;
		if (out[i] > 32767) out[i] = 32767;
	}
}

int sound_synth(const uint8_t* data, size_t size, PcmSound* out, int* lead) {
	Reader r = {data, size, 0};
	memset(out, 0, sizeof(*out));
	if (load_waves() != 0) return -1;
	Instrument* all = calloc(10, sizeof(Instrument));
	if (!all) return -1;
	for (int i = 0; i < 10; i++) {
		if (g1(&r) == 0) continue;
		r.pos--;
		instrument_decode(&all[i], &r);
	}
	int start = g2(&r), end = g2(&r), rc = -1;
	if (r.pos > size) goto done;
	if (lead) {
		int first = 9999999;
		for (int i = 0; i < 10; i++) if (all[i].used && all[i].start / 20 < first) first = all[i].start / 20;
		if (start < end && start / 20 < first) first = start / 20;
		if (first == 9999999) first = 0;
		*lead = first;
		for (int i = 0; i < 10; i++) if (all[i].used) all[i].start -= first * 20;
		if (start < end) {
			start -= first * 20;
			end -= first * 20;
		}
	}
	int longest = 0, total = 0;
	for (int i = 0; i < 10; i++) {
		if (!all[i].used) continue;
		if (all[i].length + all[i].start > total) total = all[i].length + all[i].start;
		if (all[i].length > longest) longest = all[i].length;
	}
	out->rate = SOUND_RATE;
	out->start = start * SOUND_RATE / 1000;
	out->end = end * SOUND_RATE / 1000;
	out->length = (int)((int64_t)total * SOUND_RATE / 1000);
	if (out->end > out->length) out->end = out->length;
	if (out->start > out->end) out->start = out->end;
	if (out->length == 0) {
		rc = 0;
		goto done;
	}
	int* work = malloc(sizeof(int) * (size_t)((int64_t)longest * SOUND_RATE / 1000 + 1));
	out->samples = calloc((size_t)out->length, 1);
	if (work && out->samples) {
		for (int i = 0; i < 10; i++) {
			if (!all[i].used) continue;
			int count = (int)((int64_t)all[i].length * SOUND_RATE / 1000), at = (int)((int64_t)all[i].start * SOUND_RATE / 1000);
			instrument_render(&all[i], work, count);
			for (int k = 0; k < count && k + at < out->length; k++) {
				int mixed = out->samples[k + at] + (work[k] >> 8);
				if (((mixed + 128) & 0xFFFFFF00) != 0) mixed = mixed >> 31 ^ 0x7F;
				out->samples[k + at] = (int8_t)mixed;
			}
		}
		rc = 0;
	} else sound_free(out);
	free(work);
done:
	free(all);
	return rc;
}

// ---- instrument samples ----

typedef struct {
	const uint8_t* data;
	size_t size, pos;
	int bit;
} Bits;

static inline int read_bit(Bits* b) {
	if (b->pos >= b->size) return 0;
	int bit = b->data[b->pos] >> b->bit & 1;
	if (++b->bit == 8) {
		b->bit = 0;
		b->pos++;
	}
	return bit;
}

static uint32_t read_bits(Bits* b, int count) {
	uint32_t v = 0;
	for (int shift = 0; count > 0;) {
		int have = 8 - b->bit, take = count < have ? count : have;
		uint32_t byte = b->pos < b->size ? b->data[b->pos] : 0;
		v |= (byte >> b->bit & ((1u << take) - 1)) << shift;
		shift += take;
		count -= take;
		b->bit += take;
		if (b->bit == 8) {
			b->bit = 0;
			b->pos++;
		}
	}
	return v;
}

static int bit_count(uint32_t v) { // how many bits are needed to write it
	int n = 0;
	for (; v; v >>= 1) n++;
	return n;
}

typedef struct {
	int dimensions, entries;
	int treeSize;
	int32_t* tree;
	float* values; // entries times dimensions, NULL if it has none
} Codebook;

typedef struct {
	int partitions, multiplier, count;
	uint8_t classOf[32], dimensions[16], subclasses[16], master[16];
	int16_t books[16][8];
	int x[65 + 192];
} Floor;

typedef struct {
	int type, begin, end, partition, classes, book;
	int16_t books[64 * 8];
} Residue;

typedef struct {
	int submaps, mux;
	uint8_t floor[16], residue[16];
} Mapping;

struct SoundTables {
	int block[2]; // the short and the long block
	float *a[2], *b[2], *c[2], *rise[2], *fall[2];
	int* reverse[2];
	float *vector, *previous;
	int bookCount, floorCount, residueCount, mappingCount, modeCount;
	Codebook* books;
	Floor* floors;
	Residue* residues;
	Mapping* mappings;
	uint8_t modeLong[64], modeMapping[64];
	int curX[257], curY[257];
	uint8_t curUsed[257];
	uint8_t* classification;
	int classificationSize;
};

static const float INVERSE_DB[256] = {
	1.0649863E-7f, 1.1341951E-7f, 1.2079015E-7f, 1.2863978E-7f, 1.369995E-7f, 1.459025E-7f, 1.5538409E-7f, 1.6548181E-7f,
	1.7623574E-7f, 1.8768856E-7f, 1.998856E-7f, 2.128753E-7f, 2.2670913E-7f, 2.4144197E-7f, 2.5713223E-7f, 2.7384212E-7f,
	2.9163792E-7f, 3.1059022E-7f, 3.307741E-7f, 3.5226967E-7f, 3.7516213E-7f, 3.995423E-7f, 4.255068E-7f, 4.5315863E-7f,
	4.8260745E-7f, 5.1397E-7f, 5.4737063E-7f, 5.829419E-7f, 6.208247E-7f, 6.611694E-7f, 7.041359E-7f, 7.4989464E-7f,
	7.98627E-7f, 8.505263E-7f, 9.057983E-7f, 9.646621E-7f, 1.0273513E-6f, 1.0941144E-6f, 1.1652161E-6f, 1.2409384E-6f,
	1.3215816E-6f, 1.4074654E-6f, 1.4989305E-6f, 1.5963394E-6f, 1.7000785E-6f, 1.8105592E-6f, 1.9282195E-6f, 2.053526E-6f,
	2.1869757E-6f, 2.3290977E-6f, 2.4804558E-6f, 2.6416496E-6f, 2.813319E-6f, 2.9961443E-6f, 3.1908505E-6f, 3.39821E-6f,
	3.619045E-6f, 3.8542307E-6f, 4.1047006E-6f, 4.371447E-6f, 4.6555283E-6f, 4.958071E-6f, 5.280274E-6f, 5.623416E-6f,
	5.988857E-6f, 6.3780467E-6f, 6.7925284E-6f, 7.2339453E-6f, 7.704048E-6f, 8.2047E-6f, 8.737888E-6f, 9.305725E-6f,
	9.910464E-6f, 1.0554501E-5f, 1.1240392E-5f, 1.1970856E-5f, 1.2748789E-5f, 1.3577278E-5f, 1.4459606E-5f, 1.5399271E-5f,
	1.6400005E-5f, 1.7465769E-5f, 1.8600793E-5f, 1.9809577E-5f, 2.1096914E-5f, 2.2467912E-5f, 2.3928002E-5f, 2.5482977E-5f,
	2.7139005E-5f, 2.890265E-5f, 3.078091E-5f, 3.2781227E-5f, 3.4911533E-5f, 3.718028E-5f, 3.9596467E-5f, 4.2169668E-5f,
	4.491009E-5f, 4.7828602E-5f, 5.0936775E-5f, 5.424693E-5f, 5.7772202E-5f, 6.152657E-5f, 6.552491E-5f, 6.9783084E-5f,
	7.4317984E-5f, 7.914758E-5f, 8.429104E-5f, 8.976875E-5f, 9.560242E-5f, 1.0181521E-4f, 1.0843174E-4f, 1.1547824E-4f,
	1.2298267E-4f, 1.3097477E-4f, 1.3948625E-4f, 1.4855085E-4f, 1.5820454E-4f, 1.6848555E-4f, 1.7943469E-4f, 1.9109536E-4f,
	2.0351382E-4f, 2.167393E-4f, 2.3082423E-4f, 2.4582449E-4f, 2.6179955E-4f, 2.7881275E-4f, 2.9693157E-4f, 3.1622787E-4f,
	3.3677815E-4f, 3.5866388E-4f, 3.8197188E-4f, 4.0679457E-4f, 4.3323037E-4f, 4.613841E-4f, 4.913675E-4f, 5.2329927E-4f,
	5.573062E-4f, 5.935231E-4f, 6.320936E-4f, 6.731706E-4f, 7.16917E-4f, 7.635063E-4f, 8.1312325E-4f, 8.6596457E-4f,
	9.2223985E-4f, 9.821722E-4f, 0.0010459992f, 0.0011139743f, 0.0011863665f, 0.0012634633f, 0.0013455702f, 0.0014330129f,
	0.0015261382f, 0.0016253153f, 0.0017309374f, 0.0018434235f, 0.0019632196f, 0.0020908006f, 0.0022266726f, 0.0023713743f,
	0.0025254795f, 0.0026895993f, 0.0028643848f, 0.0030505287f, 0.003248769f, 0.0034598925f, 0.0036847359f, 0.0039241905f,
	0.0041792067f, 0.004450795f, 0.004740033f, 0.005048067f, 0.0053761187f, 0.005725489f, 0.0060975635f, 0.0064938175f,
	0.0069158226f, 0.0073652514f, 0.007843887f, 0.008353627f, 0.008896492f, 0.009474637f, 0.010090352f, 0.01074608f,
	0.011444421f, 0.012188144f, 0.012980198f, 0.013823725f, 0.014722068f, 0.015678791f, 0.016697686f, 0.017782796f,
	0.018938422f, 0.020169148f, 0.021479854f, 0.022875736f, 0.02436233f, 0.025945531f, 0.027631618f, 0.029427277f,
	0.031339627f, 0.03337625f, 0.035545226f, 0.037855156f, 0.0403152f, 0.042935107f, 0.045725275f, 0.048696756f,
	0.05186135f, 0.05523159f, 0.05882085f, 0.062643364f, 0.06671428f, 0.07104975f, 0.075666964f, 0.08058423f,
	0.08582105f, 0.09139818f, 0.097337745f, 0.1036633f, 0.11039993f, 0.11757434f, 0.12521498f, 0.13335215f,
	0.14201812f, 0.15124726f, 0.16107617f, 0.1715438f, 0.18269168f, 0.19456401f, 0.20720787f, 0.22067343f,
	0.23501402f, 0.25028655f, 0.26655158f, 0.28387362f, 0.3023213f, 0.32196787f, 0.34289113f, 0.36517414f,
	0.3889052f, 0.41417846f, 0.44109413f, 0.4697589f, 0.50028646f, 0.53279793f, 0.5674221f, 0.6042964f,
	0.64356697f, 0.6853896f, 0.72993004f, 0.777365f, 0.8278826f, 0.88168305f, 0.9389798f, 1.0f
};

static float unpack_float(uint32_t x) {
	int mantissa = (int)(x & 0x1FFFFF);
	if (x & 0x80000000u) mantissa = -mantissa;
	return (float)((double)mantissa * pow(2.0, (int)(x >> 21 & 0x3FF) - 788));
}

// How many values each dimension may take when every entry is one combination of them.
static int lookup_values(int entries, int dimensions) {
	int n = (int)pow(entries, 1.0 / (double)dimensions) + 1;
	for (;; n--) {
		int64_t all = 1;
		for (int i = 0; i < dimensions && all <= entries; i++) all *= n;
		if (all <= entries) return n;
	}
}

static int codebook_tree(Codebook* k, const uint8_t* lengths) {
	uint32_t* words = calloc((size_t)k->entries, sizeof(uint32_t));
	uint32_t codes[33] = {0};
	if (!words) return -1;
	for (int i = 0; i < k->entries; i++) {
		int length = lengths[i];
		if (length == 0) continue;
		uint32_t high = 1u << (32 - length), code = codes[length], next;
		words[i] = code;
		if ((code & high) == 0) {
			next = code | high;
			for (int depth = length - 1; depth >= 1; depth--) {
				uint32_t before = codes[depth];
				if (before != code) break;
				uint32_t bit = 1u << (32 - depth);
				if (before & bit) {
					codes[depth] = codes[depth - 1];
					break;
				}
				codes[depth] = before | bit;
			}
		} else next = codes[length - 1];
		codes[length] = next;
		for (int depth = length + 1; depth <= 32; depth++) if (codes[depth] == code) codes[depth] = next;
	}
	int room = 8, used = 0;
	k->tree = calloc((size_t)room, sizeof(int32_t));
	for (int i = 0; i < k->entries && k->tree; i++) {
		if (lengths[i] == 0) continue;
		int node = 0;
		for (int d = 0; d < lengths[i]; d++) {
			if ((words[i] & 0x80000000u >> d) == 0) node++;
			else {
				if (k->tree[node] == 0) k->tree[node] = used;
				node = k->tree[node];
			}
			if (node >= room) {
				int32_t* bigger = realloc(k->tree, sizeof(int32_t) * (size_t)room * 2);
				if (!bigger || node >= room * 2) {
					free(bigger ? bigger : k->tree);
					k->tree = NULL;
					break;
				}
				memset(bigger + room, 0, sizeof(int32_t) * (size_t)room);
				k->tree = bigger;
				room *= 2;
			}
		}
		if (!k->tree) break;
		k->tree[node] = ~i;
		if (node >= used) used = node + 1;
	}
	free(words);
	k->treeSize = used;
	return k->tree ? 0 : -1;
}

static int codebook_decode(Codebook* k, Bits* b) {
	read_bits(b, 24);
	k->dimensions = (int)read_bits(b, 16);
	k->entries = (int)read_bits(b, 24);
	if (k->entries <= 0 || k->entries > 65536 || k->dimensions <= 0 || k->dimensions > 64) return -1;
	uint8_t* lengths = calloc((size_t)k->entries, 1);
	if (!lengths) return -1;
	if (read_bit(b)) {
		int length = (int)read_bits(b, 5) + 1;
		for (int at = 0; at < k->entries && length <= 32; length++) {
			int count = (int)read_bits(b, bit_count((uint32_t)(k->entries - at)));
			while (count-- > 0 && at < k->entries) lengths[at++] = (uint8_t)length;
		}
	} else {
		int sparse = read_bit(b);
		for (int i = 0; i < k->entries; i++) lengths[i] = sparse && !read_bit(b) ? 0 : (uint8_t)(read_bits(b, 5) + 1);
	}
	int rc = codebook_tree(k, lengths);
	free(lengths);
	if (rc != 0) return -1;
	int lookup = (int)read_bits(b, 4);
	if (lookup == 0) return 0;
	float low = unpack_float(read_bits(b, 32)), step = unpack_float(read_bits(b, 32));
	int bits = (int)read_bits(b, 4) + 1, sequence = read_bit(b);
	int count = lookup == 1 ? lookup_values(k->entries, k->dimensions) : k->entries * k->dimensions;
	uint16_t* many = malloc(sizeof(uint16_t) * (size_t)count);
	k->values = malloc(sizeof(float) * (size_t)(k->entries * k->dimensions));
	if (!many || !k->values) {
		free(many);
		return -1;
	}
	for (int i = 0; i < count; i++) many[i] = (uint16_t)read_bits(b, bits);
	for (int i = 0; i < k->entries; i++) {
		float last = 0;
		int divisor = 1;
		for (int d = 0; d < k->dimensions; d++) {
			int at = lookup == 1 ? i / divisor % count : i * k->dimensions + d;
			float v = (float)many[at] * step + low + last;
			k->values[i * k->dimensions + d] = v;
			if (sequence) last = v;
			if (lookup == 1 && divisor <= k->entries) divisor *= count;
		}
	}
	free(many);
	return 0;
}

static inline int decode_scalar(const Codebook* k, Bits* b) {
	const int32_t* tree = k->tree;
	int node = 0;
	while (tree[node] >= 0) {
		node = read_bit(b) ? tree[node] : node + 1;
		if (node >= k->treeSize) return 0;
	}
	return ~tree[node];
}

static int floor_decode(Floor* f, Bits* b) {
	if (read_bits(b, 16) != 1) return -1;
	int classes = 0;
	f->partitions = (int)read_bits(b, 5);
	for (int i = 0; i < f->partitions; i++) {
		f->classOf[i] = (uint8_t)read_bits(b, 4);
		if (f->classOf[i] >= classes) classes = f->classOf[i] + 1;
	}
	for (int i = 0; i < classes; i++) {
		f->dimensions[i] = (uint8_t)(read_bits(b, 3) + 1);
		f->subclasses[i] = (uint8_t)read_bits(b, 2);
		if (f->subclasses[i]) f->master[i] = (uint8_t)read_bits(b, 8);
		for (int j = 0; j < 1 << f->subclasses[i]; j++) f->books[i][j] = (int16_t)((int)read_bits(b, 8) - 1);
	}
	f->multiplier = (int)read_bits(b, 2) + 1;
	int bits = (int)read_bits(b, 4);
	f->x[0] = 0;
	f->x[1] = 1 << bits;
	f->count = 2;
	for (int i = 0; i < f->partitions; i++) {
		for (int d = 0; d < f->dimensions[f->classOf[i]]; d++) f->x[f->count++] = (int)read_bits(b, bits);
	}
	return 0;
}

static void residue_decode(Residue* r, Bits* b) {
	int cascades[64];
	r->type = (int)read_bits(b, 16);
	r->begin = (int)read_bits(b, 24);
	r->end = (int)read_bits(b, 24);
	r->partition = (int)read_bits(b, 24) + 1;
	r->classes = (int)read_bits(b, 6) + 1;
	r->book = (int)read_bits(b, 8);
	for (int i = 0; i < r->classes; i++) {
		int low = (int)read_bits(b, 3);
		cascades[i] = (read_bit(b) ? (int)read_bits(b, 5) << 3 : 0) | low;
	}
	for (int i = 0; i < r->classes * 8; i++) r->books[i] = cascades[i >> 3] & 1 << (i & 7) ? (int16_t)read_bits(b, 8) : -1;
}

static void mapping_decode(Mapping* m, Bits* b) {
	read_bits(b, 16);
	m->submaps = read_bit(b) ? (int)read_bits(b, 4) + 1 : 1;
	if (read_bit(b)) read_bits(b, 8);
	read_bits(b, 2);
	if (m->submaps > 1) m->mux = (int)read_bits(b, 4);
	for (int i = 0; i < m->submaps; i++) {
		read_bits(b, 8);
		m->floor[i] = (uint8_t)read_bits(b, 8);
		m->residue[i] = (uint8_t)read_bits(b, 8);
	}
}

void sound_free_tables(SoundTables* t) {
	if (!t) return;
	for (int i = 0; i < 2; i++) {
		free(t->a[i]);
		free(t->b[i]);
		free(t->c[i]);
		free(t->rise[i]);
		free(t->fall[i]);
		free(t->reverse[i]);
	}
	for (int i = 0; i < t->bookCount && t->books; i++) {
		free(t->books[i].tree);
		free(t->books[i].values);
	}
	free(t->books);
	free(t->floors);
	free(t->residues);
	free(t->mappings);
	free(t->vector);
	free(t->previous);
	free(t->classification);
	free(t);
}

static int tables_block(SoundTables* t, int which) {
	int n = t->block[which], half = n >> 1, quarter = n >> 2, eighth = n >> 3;
	float *a = t->a[which] = malloc(sizeof(float) * (size_t)half), *b = t->b[which] = malloc(sizeof(float) * (size_t)half);
	float *c = t->c[which] = malloc(sizeof(float) * (size_t)quarter);
	float *rise = t->rise[which] = malloc(sizeof(float) * (size_t)half), *fall = t->fall[which] = malloc(sizeof(float) * (size_t)half);
	int* reverse = t->reverse[which] = malloc(sizeof(int) * (size_t)eighth);
	if (!a || !b || !c || !rise || !fall || !reverse) return -1;
	for (int i = 0; i < quarter; i++) {
		a[i * 2] = (float)cos((double)(i * 4) * PI / (double)n);
		a[i * 2 + 1] = -(float)sin((double)(i * 4) * PI / (double)n);
		b[i * 2] = (float)cos((double)(i * 2 + 1) * PI / (double)(n * 2));
		b[i * 2 + 1] = (float)sin((double)(i * 2 + 1) * PI / (double)(n * 2));
	}
	int bits = bit_count((uint32_t)eighth - 1);
	for (int i = 0; i < eighth; i++) {
		c[i * 2] = (float)cos((double)(i * 4 + 2) * PI / (double)n);
		c[i * 2 + 1] = -(float)sin((double)(i * 4 + 2) * PI / (double)n);
		reverse[i] = 0;
		for (int k = 0; k < bits; k++) if (i & 1 << k) reverse[i] |= 1 << (bits - 1 - k);
	}
	for (int i = 0; i < half; i++) {
		float s = (float)sin(((double)i + 0.5) / (double)half * 0.5 * PI);
		rise[i] = (float)sin((double)s * (PI / 2) * (double)s);
		s = (float)sin(((double)i + 0.5) / (double)half * 0.5 * PI + PI / 2);
		fall[i] = (float)sin((double)s * (PI / 2) * (double)s);
	}
	return 0;
}

SoundTables* sound_load_tables(Js5Cache* cache) {
	Js5Buffer data = {0};
	if (js5_read_group(cache, SOUND_SAMPLE_ARCHIVE, 0, NULL, &data) != 0) return NULL;
	SoundTables* t = calloc(1, sizeof(*t));
	Bits bits = {data.data, data.size, 0, 0}, *b = &bits;
	int ok = 0;
	if (!t) goto done;
	t->block[0] = 1 << read_bits(b, 4);
	t->block[1] = 1 << read_bits(b, 4);
	if (t->block[0] < 16 || t->block[1] < t->block[0] || t->block[1] > 8192) goto done;
	t->vector = calloc((size_t)t->block[1], sizeof(float));
	t->previous = calloc((size_t)t->block[1], sizeof(float));
	if (!t->vector || !t->previous || tables_block(t, 0) != 0 || tables_block(t, 1) != 0) goto done;
	t->bookCount = (int)read_bits(b, 8) + 1;
	if (!(t->books = calloc((size_t)t->bookCount, sizeof(Codebook)))) goto done;
	for (int i = 0; i < t->bookCount; i++) if (codebook_decode(&t->books[i], b) != 0) goto done;
	for (int i = (int)read_bits(b, 6); i >= 0; i--) read_bits(b, 16);
	t->floorCount = (int)read_bits(b, 6) + 1;
	if (!(t->floors = calloc((size_t)t->floorCount, sizeof(Floor)))) goto done;
	for (int i = 0; i < t->floorCount; i++) if (floor_decode(&t->floors[i], b) != 0) goto done;
	t->residueCount = (int)read_bits(b, 6) + 1;
	if (!(t->residues = calloc((size_t)t->residueCount, sizeof(Residue)))) goto done;
	for (int i = 0; i < t->residueCount; i++) {
		residue_decode(&t->residues[i], b);
		int parts = (t->residues[i].end - t->residues[i].begin) / t->residues[i].partition;
		if (parts > t->classificationSize) t->classificationSize = parts;
		if (t->residues[i].end > t->block[1]) goto done;
	}
	if (!(t->classification = malloc((size_t)t->classificationSize + 1))) goto done;
	t->mappingCount = (int)read_bits(b, 6) + 1;
	if (!(t->mappings = calloc((size_t)t->mappingCount, sizeof(Mapping)))) goto done;
	for (int i = 0; i < t->mappingCount; i++) mapping_decode(&t->mappings[i], b);
	t->modeCount = (int)read_bits(b, 6) + 1;
	for (int i = 0; i < t->modeCount; i++) {
		t->modeLong[i] = (uint8_t)read_bit(b);
		read_bits(b, 16);
		read_bits(b, 16);
		t->modeMapping[i] = (uint8_t)read_bits(b, 8);
	}
	ok = b->pos <= b->size;
done:
	free(data.data);
	if (ok) return t;
	sound_free_tables(t);
	return NULL;
}

static const int RANGES[4] = {256, 128, 86, 64};

static int floor_packet(SoundTables* t, const Floor* f, Bits* b) {
	if (!read_bit(b)) return 0;
	memcpy(t->curX, f->x, sizeof(int) * (size_t)f->count);
	int bits = bit_count((uint32_t)RANGES[f->multiplier - 1] - 1), at = 2;
	t->curY[0] = (int)read_bits(b, bits);
	t->curY[1] = (int)read_bits(b, bits);
	for (int i = 0; i < f->partitions; i++) {
		int c = f->classOf[i], mask = (1 << f->subclasses[c]) - 1;
		int word = f->subclasses[c] ? decode_scalar(&t->books[f->master[c]], b) : 0;
		for (int d = 0; d < f->dimensions[c]; d++) {
			int book = f->books[c][word & mask];
			word >>= f->subclasses[c];
			t->curY[at++] = book >= 0 ? decode_scalar(&t->books[book], b) : 0;
		}
	}
	return 1;
}

static void floor_line(int x0, int y0, int x1, int y1, float* out, int limit) {
	int dy = y1 - y0, dx = x1 - x0, slope = dy / dx, y = y0, error = 0;
	int steeper = dy < 0 ? slope - 1 : slope + 1, add = abs(dy) - abs(slope) * dx;
	if (x0 >= limit) return;
	out[x0] *= INVERSE_DB[y0 & 255];
	if (x1 > limit) x1 = limit;
	for (int x = x0 + 1; x < x1; x++) {
		error += add;
		if (error >= dx) {
			error -= dx;
			y += steeper;
		} else y += slope;
		out[x] *= INVERSE_DB[y & 255];
	}
}

static void floor_apply(SoundTables* t, const Floor* f, float* out, int size) {
	int *x = t->curX, *y = t->curY, count = f->count, range = RANGES[f->multiplier - 1];
	uint8_t* used = t->curUsed;
	used[0] = used[1] = 1;
	for (int i = 2; i < count; i++) {
		int low = 0, high = 1, lowX = INT32_MIN, highX = INT32_MAX;
		for (int k = 0; k < i; k++) {
			if (x[k] < x[i] && x[k] > lowX) {
				low = k;
				lowX = x[k];
			}
			if (x[k] > x[i] && x[k] < highX) {
				high = k;
				highX = x[k];
			}
		}
		int dy = y[high] - y[low], along = abs(dy) * (x[i] - x[low]) / (x[high] - x[low]);
		int guess = dy < 0 ? y[low] - along : y[low] + along;
		int actual = y[i], above = range - guess, room = (above < guess ? above : guess) << 1;
		if (actual == 0) {
			used[i] = 0;
			y[i] = guess;
			continue;
		}
		used[low] = used[high] = used[i] = 1;
		if (actual >= room) y[i] = above > guess ? actual : guess - actual + above - 1;
		else y[i] = (actual & 1) == 0 ? guess + actual / 2 : guess - (actual + 1) / 2;
	}
	for (int i = 1; i < count; i++) { // in order from left to right
		int keyX = x[i], keyY = y[i], k = i - 1;
		uint8_t keyUsed = used[i];
		for (; k >= 0 && x[k] > keyX; k--) {
			x[k + 1] = x[k];
			y[k + 1] = y[k];
			used[k + 1] = used[k];
		}
		x[k + 1] = keyX;
		y[k + 1] = keyY;
		used[k + 1] = keyUsed;
	}
	int fromX = 0, fromY = y[0] * f->multiplier;
	for (int i = 1; i < count; i++) {
		if (!used[i]) continue;
		int toY = y[i] * f->multiplier;
		floor_line(fromX, fromY, x[i], toY, out, size);
		if (x[i] >= size) return;
		fromX = x[i];
		fromY = toY;
	}
	for (int i = fromX; i < size; i++) out[i] *= INVERSE_DB[fromY & 255];
}

static void residue_read(SoundTables* t, const Residue* r, Bits* b, float* out, int size, int skip) {
	memset(out, 0, sizeof(float) * (size_t)size);
	if (skip) return;
	const Codebook* classes = &t->books[r->book];
	int parts = (r->end - r->begin) / r->partition;
	uint8_t* kind = t->classification;
	for (int pass = 0; pass < 8; pass++) {
		for (int part = 0; part < parts;) {
			if (pass == 0) {
				int word = decode_scalar(classes, b);
				for (int j = classes->dimensions - 1; j >= 0; j--) {
					if (part + j < parts) kind[part + j] = (uint8_t)(word % r->classes);
					word /= r->classes;
				}
			}
			for (int w = 0; w < classes->dimensions && part < parts; w++, part++) {
				int id = r->books[kind[part] * 8 + pass];
				if (id < 0 || id >= t->bookCount || !t->books[id].values) continue;
				const Codebook* k = &t->books[id];
				float* to = out + r->begin + part * r->partition;
				if (r->type == 0) {
					int steps = r->partition / k->dimensions;
					for (int s = 0; s < steps; s++) {
						const float* v = k->values + decode_scalar(k, b) * k->dimensions;
						for (int d = 0; d < k->dimensions; d++) to[s + d * steps] += v[d];
					}
				} else {
					for (int s = 0; s < r->partition;) {
						const float* v = k->values + decode_scalar(k, b) * k->dimensions;
						for (int d = 0; d < k->dimensions && s < r->partition; d++) to[s++] += v[d];
					}
				}
			}
		}
	}
}

// Back from frequencies to a wave.
static void inverse_transform(float* v, int n, const float* trigA, const float* trigB, const float* trigC, const int* reverse) {
	int n2 = n >> 1, n4 = n >> 2, n8 = n >> 3;
	for (int k = 0; k < n2; k++) v[k] *= 0.5f;
	for (int k = n2; k < n; k++) v[k] = -v[n - k - 1];
	for (int k = 0; k < n4; k++) {
		float a = v[k * 4] - v[n - k * 4 - 1], b = v[k * 4 + 2] - v[n - k * 4 - 3], c = trigA[k * 2], d = trigA[k * 2 + 1];
		v[n - k * 4 - 1] = a * c - b * d;
		v[n - k * 4 - 3] = a * d + b * c;
	}
	for (int k = 0; k < n8; k++) {
		float a = v[n2 + k * 4 + 3], b = v[n2 + k * 4 + 1], c = v[k * 4 + 3], d = v[k * 4 + 1];
		v[n2 + k * 4 + 3] = a + c;
		v[n2 + k * 4 + 1] = b + d;
		float e = trigA[n2 - k * 4 - 4], f = trigA[n2 - k * 4 - 3];
		v[k * 4 + 3] = (a - c) * e - (b - d) * f;
		v[k * 4 + 1] = (b - d) * e + (a - c) * f;
	}
	int logN = bit_count((uint32_t)n - 1);
	for (int stage = 0; stage < logN - 3; stage++) {
		int stride = n >> (stage + 2), half = 8 << stage;
		for (int block = 0; block < 2 << stage; block++) {
			float *one = v + n - stride * 2 * block, *two = v + n - stride * (block * 2 + 1);
			for (int j = 0; j < n >> (stage + 4); j++) {
				int at = j * 4;
				float p = one[-at - 1], q = one[-at - 3], r = two[-at - 1], t = two[-at - 3];
				float w1 = trigA[j * half], w2 = trigA[j * half + 1];
				one[-at - 1] = p + r;
				one[-at - 3] = q + t;
				two[-at - 1] = (p - r) * w1 - (q - t) * w2;
				two[-at - 3] = (q - t) * w1 + (p - r) * w2;
			}
		}
	}
	for (int i = 1; i < n8 - 1; i++) {
		if (i >= reverse[i]) continue;
		float *one = v + i * 8, *two = v + reverse[i] * 8;
		for (int k = 1; k < 8; k += 2) {
			float e = one[k];
			one[k] = two[k];
			two[k] = e;
		}
	}
	for (int i = 0; i < n2; i++) v[i] = v[i * 2 + 1];
	for (int i = 0; i < n8; i++) {
		v[n - i * 2 - 1] = v[i * 4];
		v[n - i * 2 - 2] = v[i * 4 + 1];
		v[n - n4 - i * 2 - 1] = v[i * 4 + 2];
		v[n - n4 - i * 2 - 2] = v[i * 4 + 3];
	}
	for (int i = 0; i < n8; i++) {
		float b = trigC[i * 2], c = trigC[i * 2 + 1];
		float d = v[n2 + i * 2], e = v[n2 + i * 2 + 1], f = v[n - i * 2 - 2], g = v[n - i * 2 - 1];
		float cross1 = c * (d - f) + b * (e + g), cross2 = c * (e + g) - b * (d - f);
		v[n2 + i * 2] = (d + f + cross1) * 0.5f;
		v[n - i * 2 - 2] = (d + f - cross1) * 0.5f;
		v[n2 + i * 2 + 1] = (e + cross2 - g) * 0.5f;
		v[n - i * 2 - 1] = (g + cross2 - e) * 0.5f;
	}
	for (int i = 0; i < n4; i++) {
		v[i] = v[i * 2 + n2] * trigB[i * 2] + v[i * 2 + n2 + 1] * trigB[i * 2 + 1];
		v[n2 - i - 1] = v[i * 2 + n2] * trigB[i * 2 + 1] - v[i * 2 + n2 + 1] * trigB[i * 2];
	}
	for (int i = 0; i < n4; i++) v[n + i - n4] = -v[i];
	for (int i = 0; i < n4; i++) v[i] = v[n4 + i];
	for (int i = 0; i < n4; i++) v[n4 + i] = -v[n4 - i - 1];
	for (int i = 0; i < n4; i++) v[n2 + i] = v[n - i - 1];
}

typedef struct {
	int n, quarter, silent;
} LastBlock;

// Decodes one packet and writes what it completes. Returns how many samples that is.
static int decode_packet(SoundTables* t, Bits* b, LastBlock* last, int8_t* out, int room) {
	read_bit(b);
	int mode = (int)read_bits(b, bit_count((uint32_t)t->modeCount - 1));
	if (mode >= t->modeCount) return -1;
	int isLong = t->modeLong[mode], n = t->block[isLong], small = t->block[0], before = 0, after = 0;
	if (isLong) {
		before = read_bit(b);
		after = read_bit(b);
	}
	int half = n >> 1, riseFrom = 0, riseTo = half, fallFrom = half, fallTo = n;
	int riseBlock = isLong && before, fallBlock = isLong && after;
	if (isLong && !before) {
		riseFrom = (n >> 2) - (small >> 2);
		riseTo = (n >> 2) + (small >> 2);
	}
	if (isLong && !after) {
		fallFrom = n - (n >> 2) - (small >> 2);
		fallTo = n - (n >> 2) + (small >> 2);
	}
	if (t->modeMapping[mode] >= t->mappingCount) return -1;
	const Mapping* m = &t->mappings[t->modeMapping[mode]];
	if (m->floor[m->mux] >= t->floorCount) return -1;
	const Floor* f = &t->floors[m->floor[m->mux]];
	float* v = t->vector;
	int silent = !floor_packet(t, f, b);
	for (int i = 0; i < m->submaps; i++) {
		if (m->residue[i] >= t->residueCount) return -1;
		residue_read(t, &t->residues[m->residue[i]], b, v, half, silent);
	}
	if (!silent) {
		floor_apply(t, f, v, half);
		inverse_transform(v, n, t->a[isLong], t->b[isLong], t->c[isLong], t->reverse[isLong]);
		const float *rise = t->rise[riseBlock], *fall = t->fall[fallBlock];
		for (int i = riseFrom; i < riseTo; i++) v[i] *= rise[i - riseFrom];
		for (int i = fallFrom; i < fallTo; i++) v[i] *= fall[i - fallFrom];
	}
	int made = 0;
	if (last->n > 0) {
		made = (last->n + n) >> 2;
		const float* old = t->previous + (last->n >> 1);
		int shift = half - made; // where the new block's sample for the first one lies
		for (int i = 0; i < made && i < room; i++) {
			float s = 0;
			if (!last->silent && i < last->quarter) s += old[i];
			int at = i + shift;
			if (!silent && at >= riseFrom && at < half) s += v[at];
			int sample = (int)(s * 128.0f + 128.0f);
			if (sample & 0xFFFFFF00) sample = ~sample >> 31;
			out[i] = (int8_t)(sample - 128);
		}
		if (made > room) made = room;
	}
	t->vector = t->previous;
	t->previous = v;
	last->n = n;
	last->quarter = fallTo - half;
	last->silent = silent;
	return made;
}

int sound_vorbis(SoundTables* t, const uint8_t* data, size_t size, PcmSound* out) {
	Reader r = {data, size, 0};
	memset(out, 0, sizeof(*out));
	out->rate = g4(&r);
	out->length = g4(&r);
	out->start = g4(&r);
	out->end = g4(&r);
	if (out->end < 0) {
		out->end = ~out->end;
		out->pingPong = 1;
	}
	int packets = g4(&r), at = 0;
	if (out->length <= 0 || out->length > 16 * 1024 * 1024 || out->rate <= 0) return -1;
	if (out->end > out->length) out->end = out->length;
	if (out->start < 0 || out->start > out->end) out->start = out->end;
	out->samples = calloc((size_t)out->length, 1);
	if (!out->samples) return -1;
	LastBlock last = {0, 0, 0};
	for (int i = 0; i < packets && r.pos < size; i++) {
		size_t length = 0;
		int n;
		do {
			n = g1(&r);
			length += (size_t)n;
		} while (n >= 255);
		if (r.pos + length > size) break;
		Bits b = {data + r.pos, length, 0, 0};
		int made = decode_packet(t, &b, &last, out->samples + at, out->length - at);
		if (made < 0) {
			sound_free(out);
			return -1;
		}
		at += made;
		r.pos += length;
	}
	return 0;
}

// ---- playing ----

static int right_of(int volume, int pan) {
	return pan < 0 ? -volume : (int)((double)volume * sqrt((double)pan * 1.220703125E-4) + 0.5);
}

static int left_of(int volume, int pan) {
	return pan < 0 ? volume : (int)((double)volume * sqrt((double)(16384 - pan) * 1.220703125E-4) + 0.5);
}

static void settle(SoundStream* s) {
	s->current = s->volume;
	s->left = left_of(s->volume, s->pan);
	s->right = right_of(s->volume, s->pan);
}

static void set_both(SoundStream* s, int volume, int pan) {
	s->volume = volume;
	s->pan = pan;
	s->fade = 0;
	settle(s);
}

void stream_start(SoundStream* s, const PcmSound* sound, int rate, int volume, int pan) {
	memset(s, 0, sizeof(*s));
	s->sound = sound;
	s->rate = rate;
	set_both(s, volume, pan);
}

void stream_start_effect(SoundStream* s, const PcmSound* sound, int volume, int loops) {
	stream_start(s, sound, (int)((int64_t)sound->rate * 256 / SOUND_RATE), volume << 6, 8192);
	s->loops = loops;
}

void stream_set_volume(SoundStream* s, int volume) {
	set_both(s, volume << 6, s->pan < 0 ? -1 : s->pan);
}

void stream_set_rate(SoundStream* s, int rate) {
	s->rate = s->rate < 0 ? -rate : rate;
}

void stream_set_position(SoundStream* s, int position) {
	int most = s->sound->length << 8;
	s->position = position < -1 ? -1 : position > most ? most : position;
}

void stream_reverse(SoundStream* s) {
	s->rate = -abs(s->rate);
}

int stream_out_of_bounds(const SoundStream* s) {
	return s->position < 0 || s->position >= s->sound->length << 8;
}

void stream_release(SoundStream* s, int samples) {
	if (samples == 0) {
		set_both(s, 0, s->pan);
		s->ended = 1;
	} else if (s->left == 0 && s->right == 0) {
		s->fade = s->volume = s->current = 0;
		s->ended = 1;
	} else {
		int most = abs(s->current);
		if (abs(s->left) > most) most = abs(s->left);
		if (abs(s->right) > most) most = abs(s->right);
		if (samples > most) samples = most;
		s->fade = samples;
		s->volume = SOUND_RELEASED;
		s->currentStep = -s->current / samples;
		s->leftStep = -s->left / samples;
		s->rightStep = -s->right / samples;
	}
}

void stream_fade(SoundStream* s, int samples, int volume, int pan) {
	if (samples == 0) {
		set_both(s, volume, pan);
		return;
	}
	int left = left_of(volume, pan), right = right_of(volume, pan);
	if (s->left == left && s->right == right) {
		s->fade = 0;
		return;
	}
	int most = abs(volume - s->current);
	if (abs(left - s->left) > most) most = abs(left - s->left);
	if (abs(right - s->right) > most) most = abs(right - s->right);
	if (samples > most) samples = most;
	s->fade = samples;
	s->volume = volume;
	s->pan = pan;
	s->currentStep = (volume - s->current) / samples;
	s->leftStep = (left - s->left) / samples;
	s->rightStep = (right - s->right) / samples;
}

static void cancel_fade(SoundStream* s) {
	if (s->fade == 0) return;
	if (s->volume == SOUND_RELEASED) s->volume = 0;
	s->fade = 0;
	settle(s);
}

static void fade_side(int* step, int* fade, int now, int target) {
	*step = now < target ? 1 : now > target ? -1 : 0;
	int left = abs(target - now);
	if (left && (*fade == 0 || *fade > left)) *fade = left;
}

// What the steps left over is made up one at a time. Returns 1 if the stream has faded out for good.
static int next_fade(SoundStream* s) {
	int volume = s->volume, left = 0, right = 0;
	if (volume == SOUND_RELEASED) volume = 0;
	else {
		left = left_of(volume, s->pan);
		right = right_of(volume, s->pan);
	}
	if (s->current != volume || s->left != left || s->right != right) {
		s->currentStep = s->current < volume ? 1 : s->current > volume ? -1 : 0;
		if (s->currentStep) s->fade = abs(volume - s->current);
		fade_side(&s->leftStep, &s->fade, s->left, left);
		fade_side(&s->rightStep, &s->fade, s->right, right);
		return 0;
	}
	if (s->volume == SOUND_RELEASED) {
		s->volume = s->current = s->left = s->right = 0;
		s->ended = 1;
		return 1;
	}
	settle(s);
	return 0;
}

static inline void put(int32_t* out, int at, int value, int left, int right) {
	out[at * 2] += value * left >> 6;
	out[at * 2 + 1] += value * right >> 6;
}

// Mixes up to one end of the sound or of the output, whichever is nearer. Stepping volumes are the same loop with
// steps of 0. Returns the place reached in the output.
static int mix(SoundStream* s, int32_t* out, int at, int end, int most, int edge, int stepLeft, int stepRight) {
	const int8_t* samples = s->sound->samples;
	int position = s->position, rate = s->rate, left = s->left, right = s->right, limit;
	if (rate == -256 && (position & 255) == 0) { // backwards at its own speed, one sample is used as it is
		limit = at + (position >> 8) + 1 - (end >> 8);
		if (limit > most) limit = most;
		for (position >>= 8; at < limit; at++, position--) {
			put(out, at, samples[position] << 8, left, right);
			left += stepLeft;
			right += stepRight;
		}
		position <<= 8;
	} else {
		int back = rate < 0;
		limit = rate == 0 ? most : at + (back ? end + rate + 256 - position : end + rate - position - 257) / rate;
		if (limit > most) limit = most;
		const int8_t* from = back ? samples - 1 : samples;
		for (; at < limit; at++) {
			const int8_t* here = from + (position >> 8);
			int sample = here[0];
			put(out, at, (sample << 8) + (here[1] - sample) * (position & 255), left, right);
			left += stepLeft;
			right += stepRight;
			position += rate;
		}
		limit = rate == 0 ? most : at + (back ? end + rate - position : end + rate - position - 1) / rate;
		if (limit > most) limit = most;
		for (; at < limit; at++) {
			int sample = samples[position >> 8], first = back ? edge : sample, second = back ? sample : edge;
			put(out, at, (first << 8) + (second - first) * (position & 255), left, right);
			left += stepLeft;
			right += stepRight;
			position += rate;
		}
	}
	s->position = position;
	s->left = left;
	s->right = right;
	return at;
}

static int read_run(SoundStream* s, int32_t* out, int at, int end, int most, int edge) {
	while (s->fade > 0) {
		int stop = at + s->fade, from = at;
		if (stop > most) stop = most;
		at = mix(s, out, at, end, stop, edge, s->leftStep, s->rightStep);
		s->current += s->currentStep * (at - from);
		s->fade -= at - from;
		if (s->fade != 0) return at;
		if (next_fade(s)) return most;
	}
	return mix(s, out, at, end, most, edge, 0, 0);
}

// Turns round at an end of the part that repeats.
static void bounce(SoundStream* s, int edge) {
	s->position = edge + edge - s->position - 1;
	s->rate = -s->rate;
}

static int step_inside(SoundStream* s, int length) {
	if (s->position < 0) {
		if (s->rate <= 0) goto over;
		s->position = 0;
	}
	if (s->position >= length) {
		if (s->rate >= 0) goto over;
		s->position = length - 1;
	}
	return 1;
over:
	cancel_fade(s);
	s->ended = 1;
	return 0;
}

static void check_end(SoundStream* s, int length) {
	if (s->rate < 0 ? s->position >= 0 : s->position < length) return;
	s->position = s->rate < 0 ? -1 : length;
	cancel_fade(s);
	s->ended = 1;
}

// Reads with out, or only moves on without. The two are the same but for the sound itself.
static int run(SoundStream* s, int32_t* out, int at, int end, int most, int edge) {
	return out ? read_run(s, out, at, end, most, edge) : most;
}

static void advance(SoundStream* s, int32_t* out, int count) {
	const PcmSound* sound = s->sound;
	int from = sound->start << 8, to = sound->end << 8, length = sound->length << 8, span = to - from, at = 0;
	if (span <= 0) s->loops = 0;
	if (!step_inside(s, length)) return;
	if (!out) s->position += s->rate * count;
	if (sound->pingPong && s->loops != 0) {
		int first = sound->samples[sound->start], last = sound->samples[sound->end - 1];
		while (s->loops != 0) {
			if (s->rate < 0) {
				at = run(s, out, at, from, count, first);
				if (s->position >= from) return;
				bounce(s, from);
			} else {
				at = run(s, out, at, to, count, last);
				if (s->position < to) return;
				bounce(s, to);
			}
			if (s->loops > 0) s->loops--;
		}
	} else {
		while (s->loops != 0) {
			int skips;
			if (s->rate < 0) {
				at = run(s, out, at, from, count, sound->samples[sound->end - 1]);
				if (s->position >= from) return;
				skips = (to - s->position - 1) / span;
				if (s->loops > 0 && skips > s->loops) skips = s->loops;
				s->position += span * skips;
			} else {
				at = run(s, out, at, to, count, sound->samples[sound->start]);
				if (s->position < to) return;
				skips = (s->position - from) / span;
				if (s->loops > 0 && skips > s->loops) skips = s->loops;
				s->position -= span * skips;
			}
			if (s->loops > 0) s->loops -= skips;
		}
	}
	run(s, out, at, s->rate < 0 ? 0 : length, count, 0);
	check_end(s, length);
}

void stream_skip(SoundStream* s, int count) {
	if (s->fade > 0) {
		if (count >= s->fade) {
			if (s->volume == SOUND_RELEASED) {
				s->volume = 0;
				s->ended = 1;
				count = s->fade;
			}
			s->fade = 0;
			settle(s);
		} else {
			s->current += s->currentStep * count;
			s->left += s->leftStep * count;
			s->right += s->rightStep * count;
			s->fade -= count;
		}
	}
	advance(s, NULL, count);
}

void stream_read(SoundStream* s, int32_t* out, int count) {
	if (s->volume == 0 && s->fade == 0) stream_skip(s, count);
	else advance(s, out, count);
}
