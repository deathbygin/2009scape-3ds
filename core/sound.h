// Turns the cache's sound effects and instrument samples into plain sound, and plays and mixes it.
// Ported from the client's SynthSound, VorbisSound and SoundPcmStream so that every sample comes out the same.
#ifndef SOUND_H
#define SOUND_H

#include "js5.h"

#define SOUND_RATE 22050
#define SOUND_EFFECT_ARCHIVE 4
#define SOUND_SAMPLE_ARCHIVE 14

typedef struct {
	int8_t* samples;
	int length, rate;
	int start, end; // the part that repeats
	int pingPong;   // the repeat runs forwards and backwards
} PcmSound;

void sound_free(PcmSound* s);

// Builds a sound effect from its group in the effect archive. If lead is given, silence at the front is left out and
// its length is stored there in client cycles of 20 ms. Returns 0 on success.
int sound_synth(const uint8_t* data, size_t size, PcmSound* out, int* lead);

// The tables that all instrument samples share.
typedef struct SoundTables SoundTables;
SoundTables* sound_load_tables(Js5Cache* cache);
void sound_free_tables(SoundTables* t);

// Decodes one instrument sample. Returns 0 on success.
int sound_vorbis(SoundTables* t, const uint8_t* data, size_t size, PcmSound* out);

// One sound being played.
#define SOUND_RELEASED INT32_MIN // as a volume: the stream ends once it has faded out
typedef struct {
	const PcmSound* sound;
	int loops; // -1 repeats for ever
	int rate;  // in 256ths of a sample for each one put out, negative while running backwards
	int volume, pan, position;
	int current, left, right;
	int currentStep, leftStep, rightStep, fade;
	int ended; // the original takes it off the list of what is playing
} SoundStream;

void stream_start(SoundStream* s, const PcmSound* sound, int rate, int volume, int pan);
// As the client plays effects: volume runs from 0 to 255.
void stream_start_effect(SoundStream* s, const PcmSound* sound, int volume, int loops);
void stream_set_volume(SoundStream* s, int volume);
void stream_set_rate(SoundStream* s, int rate);
void stream_set_position(SoundStream* s, int position);
void stream_reverse(SoundStream* s);
void stream_fade(SoundStream* s, int samples, int volume, int pan);
void stream_release(SoundStream* s, int samples);
int stream_out_of_bounds(const SoundStream* s);
// Adds to pairs of left and right.
void stream_read(SoundStream* s, int32_t* out, int count);
void stream_skip(SoundStream* s, int count);

#endif
