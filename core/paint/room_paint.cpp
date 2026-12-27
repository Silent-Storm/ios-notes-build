#include "room_paint.h"
#if __has_include(<RoomSD/stable-diffusion.h>)
#include <RoomSD/stable-diffusion.h>
#else
#include "stable-diffusion.h"
#endif
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace {
std::mutex        one, guard;
sd_ctx_t *        running = nullptr;
std::atomic<bool> stop{false};
struct listener { room_paint_progress cb; void * user; };
void progress(const sd_generation_progress_t * p, void * d) {
    auto * l = (listener *) d;
    if (l->cb) l->cb(p->stage ? p->stage : "", (int32_t) p->completed, (int32_t) p->total, l->user);
}
}

uint8_t * room_paint(const room_paint_job * j, room_paint_progress cb, void * user, char * err, int32_t n) {
    std::lock_guard<std::mutex> l(one);
    stop = false;
    uint8_t * out = nullptr;
    sd_ctx_t * ctx = nullptr; sd_result_t * res = nullptr; sd_tensor_t * ref = nullptr;
    sd_ctx_opt_t * co = sd_ctx_opt_create(); sd_img_gen_opt_t * o = sd_img_gen_opt_create();
    listener who{cb, user};
    auto ok = [](sd_status_t s) { return s == SD_STATUS_OK; };
    std::string why;
    do {
        // Every part is read, used and released in turn, so they are never all in memory together.
        if (!(ok(sd_opt_set_string(co, "diffusion_model_path", j->model)) && ok(sd_opt_set_string(co, "llm_path", j->text_model)) && ok(sd_opt_set_string(co, "vae_path", j->vae)) &&
              ok(sd_opt_set_bool(co, "run_once", true)) && ok(sd_opt_set_bool(co, "enable_mmap", true)) && ok(sd_opt_set_bool(co, "diffusion_flash_attn", true)) && ok(sd_opt_set_int(co, "n_threads", 4)) &&
              ok(sd_ctx_create(co, &ctx)))) break;
        if (cb) sd_ctx_set_progress_callback(ctx, progress, &who, nullptr);
        if (!(ok(sd_opt_set_string(o, "prompt", j->prompt)) && ok(sd_opt_set_int(o, "width", j->width)) && ok(sd_opt_set_int(o, "height", j->height)) && ok(sd_opt_set_int(o, "seed", j->seed)) &&
              ok(sd_opt_set_int(o, "sample.steps", j->steps)) && ok(sd_opt_set_string(o, "sample.method", "euler")) && ok(sd_opt_set_float(o, "sample.guidance.txt_cfg", 1.0)))) break;
        if (j->ref) {
            const int64_t shape[] = {3, j->ref_width, j->ref_height};
            ref = sd_tensor_create(SD_TENSOR_U8, 3, shape, j->ref, (size_t) j->ref_width * j->ref_height * 3);
            const sd_tensor_t * refs[] = {ref};
            if (!ref || !ok(sd_opt_set_tensors(o, "ref_images", refs, 1))) break;
        }
        { std::lock_guard<std::mutex> g(guard); running = ctx; }
        if (stop) { why = "cancelled"; break; }
        const sd_status_t s = sd_generate_image(ctx, o, &res);
        { std::lock_guard<std::mutex> g(guard); running = nullptr; }
        if (s == SD_STATUS_CANCELLED) { why = "cancelled"; break; }
        if (!ok(s)) break;
        const sd_tensor_t * t = sd_result_get_image(res, 0);
        const size_t size = (size_t) j->width * j->height * 3;
        if (!t || sd_tensor_byte_size(t) != size) { why = "size"; break; }
        out = (uint8_t *) malloc(size);
        memcpy(out, sd_tensor_data(t), size);
    } while (false);
    if (!out && err && n > 0) { if (why.empty()) why = sd_get_last_error(); strncpy(err, why.c_str(), (size_t) n - 1); err[n - 1] = 0; }
    { std::lock_guard<std::mutex> g(guard); running = nullptr; }
    sd_result_free(res); sd_tensor_free(ref); sd_ctx_free(ctx); sd_opt_free(co); sd_opt_free(o);
    return out;
}
void room_paint_cancel(void) {
    stop = true;
    std::lock_guard<std::mutex> g(guard);
    if (running) sd_cancel_generation(running, SD_CANCEL_ALL);
}
void room_paint_free(uint8_t * p) { free(p); }
