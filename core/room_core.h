// ROOM core: a small C interface over llama.cpp, shared by every platform.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct room_engine room_engine;

typedef struct {
    int32_t  n_ctx;        // context size in tokens
    int32_t  n_threads;    // CPU threads
    int32_t  n_gpu_layers; // -1 = all, 0 = CPU only
    int32_t  max_reply;    // max tokens in one reply
    float    temperature;
    uint32_t seed;         // 0 = random
} room_options;

typedef enum {
    ROOM_OK = 0,          // finished normally
    ROOM_CANCELLED = 1,   // stopped by the user
    ROOM_TRUNCATED = 2,   // hit max_reply or the end of the context
    ROOM_TOO_LONG = 3,    // the message does not fit in the context
    ROOM_ERROR = 4        // the engine failed
} room_status;

typedef struct {
    int32_t prompt_tokens;
    int32_t reply_tokens;
    double  first_token_ms;    // from the call until the first token
    double  tokens_per_second; // generation only
    int32_t context_used;
    int32_t context_size;
    bool    history_trimmed;   // old turns were dropped to make room
} room_stats;

typedef void (*room_piece_cb)(const char * utf8, void * user); // always whole UTF-8 characters

room_options  room_default_options(void);
// The sample exchanges that set her dialect and texting style are built in and never part of the conversation.
room_engine * room_open(const char * model_path, const char * system_prompt,
                          room_options opts, char * err, int32_t err_len);
void           room_close(room_engine * e);
room_status   room_reply(room_engine * e, const char * user_text,
                           room_piece_cb cb, void * user, room_stats * stats);
// text carries hidden notes for this one answer; plain is what the conversation will say he wrote.
room_status   room_reply_as(room_engine * e, const char * text, const char * plain,
                              room_piece_cb cb, void * user, room_stats * stats);
// Up to ROOM_MOST_DRAFTS answers to one message at once, one per heat. The conversation stays as it was before the message.
// The callback names the draft; a NULL piece means that draft is finished.
#define ROOM_MOST_DRAFTS 4
typedef void (*room_draft_cb)(int32_t which, const char * utf8, void * user);
room_status   room_drafts(room_engine * e, const char * text, const float * heats, int32_t n,
                            room_draft_cb cb, void * user, room_stats * stats);
room_status   room_warm(room_engine * e); // reads the conversation in advance, so the next answer starts at once
void           room_cancel(room_engine * e); // safe from any thread
// How much room the next work leaves for the screen, which is drawn by the same chip: 0 he waits for her answer, 1 read in advance
// while he types, 2 on the side: small steps, and a stop as long as his finger or his words are there. Safe from any thread.
void           room_pace(room_engine * e, int32_t pace);
void           room_touched(room_engine * e); // he is at the screen just now; side work waits where it is. Safe from any thread
void           room_enough(room_engine * e); // ends the current answer here and keeps the conversation; safe from any thread
void           room_set_heat(room_engine * e, float temperature); // how freely the next answers pick their words
void           room_set_again(room_engine * e, float weight); // 0 lets her say the same words again, 0.5 is the usual
void           room_reset(room_engine * e);  // forget the conversation
void           room_set_system(room_engine * e, const char * system_prompt); // cheap when unchanged
// Replaces the built-in sample exchanges. n = 0 brings them back. Cheap when unchanged.
void           room_set_samples(room_engine * e, const char * const * users, const char * const * replies, int32_t n);
// Makes the engine remember exactly these turns. Cheap when it already does. An empty user text means she wrote first.
void           room_set_history(room_engine * e, const char * const * users, const char * const * replies, int32_t n);
// One separate task outside the conversation. grammar (GBNF, root "root") may be NULL. The history is kept.
room_status   room_ask(room_engine * e, const char * system_prompt, const char * prompt, const char * grammar,
                         float temperature, int32_t max_tokens, room_piece_cb cb, void * user);
// Looks at one picture (rgb, 3 bytes per point) with whatever brain is open, outside the conversation. `text` is a page with the
// byte \x1e where the picture stands; what the brain writes after it, until one of the stops, is what it sees. The eyes are read
// from their own file for this one look and given back at once, so they never fill the memory while she talks.
room_status   room_look(room_engine * e, const char * eyes_path, const uint8_t * rgb, int32_t width, int32_t height,
                          const char * text, const char * stops, int32_t max_tokens, room_piece_cb cb, void * user);
// Goes on writing a page: what comes after `text`, until one of the stops (separated by \x1f), the end mark or max_tokens.
// special: the page holds turn marks of the brain. What was read before and still stands at the beginning is not read again.
room_status   room_page(room_engine * e, const char * text, bool special, const char * stops, float temperature, int32_t max_tokens,
                          room_piece_cb cb, void * user, room_stats * stats);
int32_t        room_describe(room_engine * e, char * buf, int32_t len);

#ifdef __cplusplus
}
#endif
