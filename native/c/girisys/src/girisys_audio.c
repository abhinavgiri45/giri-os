#include "girisys/girisys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef GIRI_HAVE_PULSE
#  include <pulse/pulseaudio.h>

typedef struct audio_query_ctx {
    bool done;
    bool failed;
    char default_sink[128];
    giri_sys_audio_t result;
} audio_query_ctx_t;

typedef struct audio_op_ctx {
    bool done;
    bool failed;
    bool is_volume_set;
    uint32_t target_pct;
    bool target_mute;
    char default_sink[128];
} audio_op_ctx_t;

static uint64_t monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static bool run_pulse_loop(pa_mainloop *ml, const bool *done_flag, uint64_t timeout_ms) {
    uint64_t start = monotonic_ms();
    while (!(*done_flag)) {
        if (monotonic_ms() - start >= timeout_ms) {
            return false;
        }
        if (pa_mainloop_prepare(ml, 20000) < 0) {
            return false;
        }
        if (pa_mainloop_poll(ml) < 0) {
            return false;
        }
        if (pa_mainloop_dispatch(ml) < 0) {
            return false;
        }
    }
    return true;
}

static void on_sink_info(pa_context *c, const pa_sink_info *i, int eol, void *userdata) {
    audio_query_ctx_t *q = (audio_query_ctx_t *)userdata;
    (void)c;
    if (eol > 0) {
        q->done = true;
        return;
    }
    if (eol < 0 || !i) {
        q->failed = true;
        q->done = true;
        return;
    }
    {
        pa_volume_t avg = pa_cvolume_avg(&i->volume);
        double pct = ((double)avg / (double)PA_VOLUME_NORM) * 100.0;
        if (pct < 0.0) {
            pct = 0.0;
        }
        if (pct > 150.0) {
            pct = 150.0;
        }
        q->result.available = true;
        q->result.volume_pct = (uint32_t)(pct + 0.5);
        q->result.muted = (i->mute != 0);
        snprintf(q->result.sink_name, sizeof(q->result.sink_name), "%s",
                 i->description ? i->description : (i->name ? i->name : "Default"));
        q->done = true;
    }
}

static void on_server_info(pa_context *c, const pa_server_info *i, void *userdata) {
    audio_query_ctx_t *q = (audio_query_ctx_t *)userdata;
    const char *sink;
    pa_operation *op;
    if (!i || !i->default_sink_name) {
        q->failed = true;
        q->done = true;
        return;
    }
    sink = i->default_sink_name;
    snprintf(q->default_sink, sizeof(q->default_sink), "%s", sink);
    op = pa_context_get_sink_info_by_name(c, sink, on_sink_info, q);
    if (!op) {
        q->failed = true;
        q->done = true;
        return;
    }
    pa_operation_unref(op);
}

static void on_query_ctx_state(pa_context *c, void *userdata) {
    audio_query_ctx_t *q = (audio_query_ctx_t *)userdata;
    pa_context_state_t st = pa_context_get_state(c);
    if (st == PA_CONTEXT_READY) {
        pa_operation *op = pa_context_get_server_info(c, on_server_info, q);
        if (!op) {
            q->failed = true;
            q->done = true;
        } else {
            pa_operation_unref(op);
        }
    } else if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) {
        q->failed = true;
        q->done = true;
    }
}

static void on_op_success(pa_context *c, int success, void *userdata) {
    audio_op_ctx_t *op_ctx = (audio_op_ctx_t *)userdata;
    (void)c;
    op_ctx->failed = (success == 0);
    op_ctx->done = true;
}

static void on_op_sink_for_vol(pa_context *c, const pa_sink_info *i, int eol, void *userdata) {
    audio_op_ctx_t *op_ctx = (audio_op_ctx_t *)userdata;
    if (eol > 0) {
        if (!op_ctx->done) {
            op_ctx->failed = true;
            op_ctx->done = true;
        }
        return;
    }
    if (eol < 0 || !i) {
        op_ctx->failed = true;
        op_ctx->done = true;
        return;
    }
    {
        pa_cvolume cv = i->volume;
        pa_volume_t target = (pa_volume_t)(((double)op_ctx->target_pct / 100.0) * (double)PA_VOLUME_NORM);
        pa_operation *op;
        pa_cvolume_set(&cv, cv.channels > 0 ? cv.channels : 2U, target);
        op = pa_context_set_sink_volume_by_name(c, op_ctx->default_sink, &cv, on_op_success, op_ctx);
        if (!op) {
            op_ctx->failed = true;
            op_ctx->done = true;
        } else {
            pa_operation_unref(op);
        }
    }
}

static void on_op_server_info(pa_context *c, const pa_server_info *i, void *userdata) {
    audio_op_ctx_t *op_ctx = (audio_op_ctx_t *)userdata;
    pa_operation *op;
    if (!i || !i->default_sink_name) {
        op_ctx->failed = true;
        op_ctx->done = true;
        return;
    }
    snprintf(op_ctx->default_sink, sizeof(op_ctx->default_sink), "%s", i->default_sink_name);
    if (op_ctx->is_volume_set) {
        op = pa_context_get_sink_info_by_name(c, op_ctx->default_sink, on_op_sink_for_vol, op_ctx);
    } else {
        op = pa_context_set_sink_mute_by_name(c, op_ctx->default_sink, op_ctx->target_mute ? 1 : 0,
                                              on_op_success, op_ctx);
    }
    if (!op) {
        op_ctx->failed = true;
        op_ctx->done = true;
    } else {
        pa_operation_unref(op);
    }
}

static void on_op_ctx_state(pa_context *c, void *userdata) {
    audio_op_ctx_t *op_ctx = (audio_op_ctx_t *)userdata;
    pa_context_state_t st = pa_context_get_state(c);
    if (st == PA_CONTEXT_READY) {
        pa_operation *op = pa_context_get_server_info(c, on_op_server_info, op_ctx);
        if (!op) {
            op_ctx->failed = true;
            op_ctx->done = true;
        } else {
            pa_operation_unref(op);
        }
    } else if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) {
        op_ctx->failed = true;
        op_ctx->done = true;
    }
}
#endif

giri_sys_status_t giri_sys_query_audio(giri_sys_audio_t *out) {
#ifdef GIRI_HAVE_PULSE
    pa_mainloop *ml;
    pa_context *ctx;
    audio_query_ctx_t q;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    memset(&q, 0, sizeof(q));

    ml = pa_mainloop_new();
    if (!ml) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    ctx = pa_context_new(pa_mainloop_get_api(ml), "girisys");
    if (!ctx) {
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    pa_context_set_state_callback(ctx, on_query_ctx_state, &q);
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN | PA_CONTEXT_NOFAIL, NULL) < 0) {
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    if (!run_pulse_loop(ml, &q.done, 400ULL)) {
        pa_context_disconnect(ctx);
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }

    pa_context_disconnect(ctx);
    pa_context_unref(ctx);
    pa_mainloop_free(ml);

    if (q.failed || !q.result.available) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    *out = q.result;
    return GIRI_SYS_OK;
#else
    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

static giri_sys_status_t execute_audio_op(bool is_volume_set, uint32_t pct, bool mute) {
#ifdef GIRI_HAVE_PULSE
    pa_mainloop *ml;
    pa_context *ctx;
    audio_op_ctx_t op_ctx;

    memset(&op_ctx, 0, sizeof(op_ctx));
    op_ctx.is_volume_set = is_volume_set;
    op_ctx.target_pct = (pct > 100U) ? 100U : pct;
    op_ctx.target_mute = mute;

    ml = pa_mainloop_new();
    if (!ml) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    ctx = pa_context_new(pa_mainloop_get_api(ml), "girisys-ctrl");
    if (!ctx) {
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    pa_context_set_state_callback(ctx, on_op_ctx_state, &op_ctx);
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN | PA_CONTEXT_NOFAIL, NULL) < 0) {
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    if (!run_pulse_loop(ml, &op_ctx.done, 400ULL)) {
        pa_context_disconnect(ctx);
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }

    pa_context_disconnect(ctx);
    pa_context_unref(ctx);
    pa_mainloop_free(ml);
    return op_ctx.failed ? GIRI_SYS_ERR_UNAVAILABLE : GIRI_SYS_OK;
#else
    (void)is_volume_set;
    (void)pct;
    (void)mute;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_set_audio_volume(uint32_t level_pct) {
    return execute_audio_op(true, level_pct, false);
}

giri_sys_status_t giri_sys_set_audio_mute(bool muted) {
    return execute_audio_op(false, 0U, muted);
}
