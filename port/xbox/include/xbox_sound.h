/* The console's sound (port/xbox/src/xbox_sound.c): a bank of a few of the map's sounds in ADPCM (maps\<map>.h3s,
   made by port/xbox/tools/h3x_sound.py), the token the sound cache puts where such a sound's data would be
   (port/xbox/override/tu/blamlibxbox/xbox_sound_cache.cpp), the blocks the XAudio engine mixes them from
   (port/sdk/audio/xaudio_engine.cpp) and the output it fills (nx_audio.c, nx_apu.c). Plain C: the engine is built
   with the game's flags, the rest with nxdk's; i386 has one calling convention for both. */
#ifndef XBOX_SOUND_H
#define XBOX_SOUND_H

#ifdef __cplusplus
extern "C" {
#endif

#define XBOX_SOUND_TOKEN_MAGIC 0x54533348UL /* "H3ST" */
#define XBOX_SOUND_BLOCK_FRAMES 64

/* what a voice plays instead of the chunk's XMA: the bank's stream, the samples of it that the chunk plays (from
   `first`, `count` of them), the chunk's own first sample in the game's timeline (PlayBegin) and its sound's rate,
   the stream's rate and channels; `serial` is the bank's, so a token outliving its map plays nothing; `ticket` is
   the claim on a ring a streamed stream's first blocks are read into before it starts (0: none, it is resident) */
typedef struct xbox_sound_token {
	unsigned long magic, check; /* XBOX_SOUND_TOKEN_MAGIC and its complement */
	unsigned long stream, first, count, begin, native_rate, data_rate, channels, serial, ticket;
} xbox_sound_token;

/* 1 when the console plays sound: the setting is on and an output started */
int xbox_sound_playing(void);
/* 1 when sound is on by the settings (HALO3_XBOX_AUDIO); the sound cache's choices follow this */
int xbox_sound_wanted(void);
/* 1 for the small set (a console of 64 MB, or HALO3_XBOX_SOUND_SET=small) */
int xbox_sound_small(void);
/* the token for one of the game's sound chunks (the sound tag's absolute index and the chunk's file_offset), 1 if
   the map's bank has it */
int xbox_sound_token_make(unsigned long tag_index, unsigned long chunk_offset, xbox_sound_token *token);
/* 1 when the token is the loaded bank's */
int xbox_sound_token_current(const xbox_sound_token *token);
/* whether the token can start (the sound cache keeps a streamed one pending until then; any thread, no lock):
   1 yes (resident, or its ring has its first blocks), 0 not yet (its ring is being filled), -1 never (no ring could
   be had for it in time, or its bank is gone: the game stops the sound) */
int xbox_sound_token_state(const xbox_sound_token *token);
/* the map that has just loaded (its header's name), or 0 when its tags are unloaded */
void xbox_sound_map_loaded(const char *name);
/* starts the output: fill is called from the output's thread for frames of 48 kHz 16-bit stereo, a multiple of 256 */
int xbox_sound_output_start(void (*fill)(short *stereo, unsigned long frames));
/* the engine's frame: the bank's lock is held between these (a map load waits for the frame to end) */
void xbox_sound_frame_begin(void);
void xbox_sound_frame_end(unsigned long voices_mixed);
/* one block (64 frames) of a stream, interleaved 16-bit, into out (64 x the stream's channels), for the voice `owner`
   (a streamed stream is read into a ring of the voice's own, so two voices can play one stream at two places); 0 if
   it is not there (a streamed block not read yet: the caller plays silence) */
int xbox_sound_block(const void *owner, unsigned long stream, unsigned long block, short *out);
/* the voice `owner` plays a streamed stream from this block on (its ring follows); with `ahead`, a packet queued
   behind the one it plays starts there (a ring is claimed for it, read before the voice gets there) */
void xbox_sound_prefetch(const void *owner, unsigned long stream, unsigned long block, int ahead);
/* HALO3_XBOX_SOUND_AUDIT=1: the log names the sound tags the game asked for, played or refused */
void xbox_sound_audit(unsigned long tag_index, int played);
/* the master volume, 0 to 256 (HALO3_XBOX_VOLUME 0 to 100) */
int xbox_sound_volume(void);
/* the voices the engine mixes in a frame at most, the loudest (HALO3_XBOX_SOUND_VOICES, 0: all) */
int xbox_sound_voice_budget(void);
/* the engine's voices' memory, for the log */
void xbox_sound_engine_memory(unsigned long voices, unsigned long bytes);
/* the game's sound cache block (xbox_sound_cache.cpp sound_cache_new): with the sound on, its first 96 KB hold the
   tokens, in pages of 1 KB (the page count the cache is made with: xbox_sound_cache_pages), and the rest, when there
   is a rest (the 1 MB block of a 128 MB console), holds the map's bank (xbox_sound_cache_given) */
unsigned long xbox_sound_cache_pages(unsigned long block_bytes);
void xbox_sound_cache_given(void *block, unsigned long block_bytes);
/* port (night camp 02): the block's size on a console of 128 MB (it also holds the streamed sound's tables and rings;
   HALO3_XBOX_SOUND_BLOCK_KB) */
unsigned long xbox_sound_cache_block_bytes(unsigned long block_bytes);

#ifdef __cplusplus
}
#endif

#endif
