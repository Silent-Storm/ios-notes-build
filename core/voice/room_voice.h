// ROOM voice: text in, 24 kHz sound out. Everything runs on the device.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct room_voice room_voice;
// models: folder with voice.onnx, voice.json, marks-encoder.onnx, marks-decoder.onnx.
// scripts: folder with room_text.py, tiny_voca/ and tiny_voca_neural_onnx.py. python_home: folder of the Python library, or NULL for the system's.
room_voice * room_voice_open(const char * models, const char * scripts, const char * python_home, char * err, int32_t err_len);
void          room_voice_close(room_voice * v);
// Samples in -1..1, NULL when nothing can be said. speed 1 is normal. Release with room_voice_free. One call at a time.
float *       room_voice_speak(room_voice * v, const char * utf8, float speed, int32_t * count, char * err, int32_t err_len);
void          room_voice_free(float * samples);
// The text with vowel marks, for tests. Release with free().
char *        room_voice_marks(room_voice * v, const char * utf8);
#ifdef __cplusplus
}
#endif
