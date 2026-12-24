// Plays the cache's songs: a packed score, instruments made of short samples, and the sequencer that puts them together.
// Ported from the client's Song, MidiInstrument, MidiDecoder, MidiNoteStream and MidiPcmStream.
#ifndef MUSIC_H
#define MUSIC_H

#include "sound.h"

#define MUSIC_SONG_ARCHIVE 6
#define MUSIC_JINGLE_ARCHIVE 11
#define MUSIC_INSTRUMENT_ARCHIVE 15

typedef struct MusicSong MusicSong;

// Reads a song with everything needed to play it. This takes a while, so it belongs on a thread of its own. It stops
// early and returns NULL once *cancel is set. limit is the most memory its samples may take, and what does not fit is
// left silent.
MusicSong* music_load(Js5Cache* cache, SoundTables** tables, int archive, int group, size_t limit, int (*stop)(void));
void music_free(MusicSong* s);
size_t music_song_bytes(const MusicSong* s);
int music_song_missing(const MusicSong* s); // samples that could not be read or did not fit

typedef struct MusicPlayer MusicPlayer;
MusicPlayer* music_player_new(void);
void music_player_free(MusicPlayer* p);

// What is left of a song's notes fades out over a hundredth of a second after it stops or ends. The song must stay
// until music_voices gives 0.
void music_play(MusicPlayer* p, const MusicSong* s);
void music_stop(MusicPlayer* p);
int music_playing(const MusicPlayer* p); // false once the song has run out
void music_set_volume(MusicPlayer* p, int volume); // 0 to 255
int music_volume(const MusicPlayer* p);
int music_voices(const MusicPlayer* p);

// Adds to pairs of left and right, in 24 bits: the client puts out the top 16.
void music_read(MusicPlayer* p, int32_t* out, int count);

#endif
