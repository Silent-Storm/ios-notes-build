// ROOM mind: what she remembers, her mood, and when she writes. Local SQLite, no network, no model needed.
// Every call takes and returns JSON, so any platform can use it and it can be tested without the app.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct room_mind room_mind;
room_mind * room_mind_open(const char * db_path); // NULL on failure
void         room_mind_close(room_mind * m);
// {"do": "<command>", "now": <unix seconds>, "utc_offset": <seconds>, ...} -> {"ok": true, ...} or {"ok": false, "error": "..."}
// The result must be released with room_mind_free.
char *       room_mind_call(room_mind * m, const char * request_json);
void         room_mind_free(char * result);
#ifdef __cplusplus
}
#endif
