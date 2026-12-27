// ROOM pictures: one call loads the drawing model, draws, and frees it again.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    const char * model, * text_model, * vae; // files
    const char * prompt;
    const uint8_t * ref;                     // RGB picture that keeps her face, or NULL
    int32_t ref_width, ref_height;
    int32_t width, height, steps;
    int64_t seed;
} room_paint_job;
typedef void (*room_paint_progress)(const char * stage, int32_t done, int32_t total, void * user);
// RGB pixels (width * height * 3), or NULL. Release with room_paint_free. One at a time.
uint8_t * room_paint(const room_paint_job * job, room_paint_progress cb, void * user, char * err, int32_t err_len);
void      room_paint_cancel(void); // safe from any thread
void      room_paint_free(uint8_t * pixels);
#ifdef __cplusplus
}
#endif
