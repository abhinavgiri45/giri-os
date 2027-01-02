#include "girisys/girisys.h"
#include "giri_bounded_copy.h"

#include <errno.h>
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
        int prc;
        if (monotonic_ms() - start >= timeout_ms) {
            return false;
        }
        if (pa_mainloop_prepare(ml, 20000) < 0) {
            return false;
        }
        prc = pa_mainloop_poll(ml);
        if (prc < 0) {
            if (errno == EINTR) {
                continue;
            }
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
    const char *sink = (i && i->default_sink_name && i->default_sink_name[0] != '\0')
        ? i->default_sink_name
        : "@DEFAULT_SINK@";
    pa_operation *op;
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
        if (!q->done) {
            q->failed = true;
            q->done = true;
        }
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
        if (!op_ctx->done) {
            op_ctx->failed = true;
            op_ctx->done = true;
        }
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
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    if (!run_pulse_loop(ml, &q.done, 1500ULL)) {
        pa_context_set_state_callback(ctx, NULL, NULL);
        pa_context_disconnect(ctx);
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }

    const bool ok = (!q.failed && q.result.available);
    pa_context_set_state_callback(ctx, NULL, NULL);
    pa_context_disconnect(ctx);
    pa_context_unref(ctx);
    pa_mainloop_free(ml);

    if (!ok) {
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
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    if (!run_pulse_loop(ml, &op_ctx.done, 1500ULL)) {
        pa_context_set_state_callback(ctx, NULL, NULL);
        pa_context_disconnect(ctx);
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }

    const bool failed = op_ctx.failed;
    pa_context_set_state_callback(ctx, NULL, NULL);
    pa_context_disconnect(ctx);
    pa_context_unref(ctx);
    pa_mainloop_free(ml);
    return failed ? GIRI_SYS_ERR_UNAVAILABLE : GIRI_SYS_OK;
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

#ifdef GIRI_HAVE_PULSE
typedef struct mic_query_ctx {
    bool done;
    bool failed;
    bool fallback_used;
    char default_source[128];
    giri_sys_mic_t result;
} mic_query_ctx_t;

typedef struct mic_mute_ctx {
    bool done;
    bool failed;
    bool target_mute;
    bool matched;
    char default_source[128];
} mic_mute_ctx_t;

static bool is_real_capture_source(const pa_source_info *i) {
    if (!i || !i->name || i->name[0] == '\0') {
        return false;
    }
    if (i->monitor_of_sink != PA_INVALID_INDEX) {
        return false;
    }
    if (strstr(i->name, ".monitor") != NULL) {
        return false;
    }
    return true;
}

static void fill_mic_from_source(giri_sys_mic_t *dst, const pa_source_info *i) {
    pa_volume_t avg = pa_cvolume_avg(&i->volume);
    double pct = ((double)avg / (double)PA_VOLUME_NORM) * 100.0;
    if (pct < 0.0) {
        pct = 0.0;
    }
    if (pct > 150.0) {
        pct = 150.0;
    }
    dst->available = true;
    dst->volume_pct = (uint32_t)(pct + 0.5);
    dst->muted = (i->mute != 0);
    snprintf(dst->source_name, sizeof(dst->source_name), "%s",
             i->description ? i->description : i->name);
}

static void on_mic_fallback_list(pa_context *c, const pa_source_info *i, int eol, void *userdata) {
    mic_query_ctx_t *q = (mic_query_ctx_t *)userdata;
    (void)c;
    if (eol > 0) {
        if (!q->result.available) {
            q->failed = true;
        }
        q->done = true;
        return;
    }
    if (eol < 0 || !i) {
        if (!q->result.available) {
            q->failed = true;
        }
        q->done = true;
        return;
    }
    if (!q->result.available && is_real_capture_source(i)) {
        snprintf(q->default_source, sizeof(q->default_source), "%s", i->name);
        fill_mic_from_source(&q->result, i);
    }
}

static void on_source_info(pa_context *c, const pa_source_info *i, int eol, void *userdata) {
    mic_query_ctx_t *q = (mic_query_ctx_t *)userdata;
    if (eol > 0) {
        if (!q->result.available && !q->fallback_used) {
            pa_operation *op;
            q->fallback_used = true;
            op = pa_context_get_source_info_list(c, on_mic_fallback_list, q);
            if (!op) {
                q->failed = true;
                q->done = true;
            } else {
                pa_operation_unref(op);
            }
            return;
        }
        q->done = true;
        return;
    }
    if (eol < 0 || !i) {
        q->failed = true;
        q->done = true;
        return;
    }
    /* Never report an output loopback monitor source as an operational microphone;
       fall back to enumerating real capture sources when default is a monitor. */
    if (!is_real_capture_source(i)) {
        if (!q->fallback_used) {
            pa_operation *op;
            q->fallback_used = true;
            op = pa_context_get_source_info_list(c, on_mic_fallback_list, q);
            if (!op) {
                q->failed = true;
                q->done = true;
            } else {
                pa_operation_unref(op);
            }
            return;
        }
        return;
    }
    fill_mic_from_source(&q->result, i);
    q->done = true;
}

static void on_mic_server_info(pa_context *c, const pa_server_info *i, void *userdata) {
    mic_query_ctx_t *q = (mic_query_ctx_t *)userdata;
    const char *src = (i && i->default_source_name && i->default_source_name[0] != '\0')
        ? i->default_source_name
        : "";
    pa_operation *op;
    if (src[0] == '\0' || strstr(src, ".monitor") != NULL) {
        q->fallback_used = true;
        op = pa_context_get_source_info_list(c, on_mic_fallback_list, q);
        if (!op) {
            q->failed = true;
            q->done = true;
        } else {
            pa_operation_unref(op);
        }
        return;
    }
    snprintf(q->default_source, sizeof(q->default_source), "%s", src);
    op = pa_context_get_source_info_by_name(c, src, on_source_info, q);
    if (!op) {
        q->failed = true;
        q->done = true;
        return;
    }
    pa_operation_unref(op);
}

static void on_mic_query_state(pa_context *c, void *userdata) {
    mic_query_ctx_t *q = (mic_query_ctx_t *)userdata;
    pa_context_state_t st = pa_context_get_state(c);
    if (st == PA_CONTEXT_READY) {
        pa_operation *op = pa_context_get_server_info(c, on_mic_server_info, q);
        if (!op) {
            q->failed = true;
            q->done = true;
        } else {
            pa_operation_unref(op);
        }
    } else if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) {
        if (!q->done) {
            q->failed = true;
            q->done = true;
        }
    }
}

static void on_mic_mute_success(pa_context *c, int success, void *userdata) {
    mic_mute_ctx_t *m = (mic_mute_ctx_t *)userdata;
    (void)c;
    m->failed = (success == 0);
    m->done = true;
}

static void on_mic_mute_fallback_list(pa_context *c, const pa_source_info *i, int eol, void *userdata) {
    mic_mute_ctx_t *m = (mic_mute_ctx_t *)userdata;
    if (eol > 0) {
        if (!m->matched) {
            m->failed = true;
            m->done = true;
        }
        return;
    }
    if (eol < 0 || !i) {
        if (!m->matched) {
            m->failed = true;
            m->done = true;
        }
        return;
    }
    if (!m->matched && is_real_capture_source(i)) {
        pa_operation *op;
        m->matched = true;
        snprintf(m->default_source, sizeof(m->default_source), "%s", i->name);
        op = pa_context_set_source_mute_by_name(c, i->name, m->target_mute ? 1 : 0, on_mic_mute_success, m);
        if (!op) {
            m->failed = true;
            m->done = true;
        } else {
            pa_operation_unref(op);
        }
    }
}

static void on_mic_mute_server_info(pa_context *c, const pa_server_info *i, void *userdata) {
    mic_mute_ctx_t *m = (mic_mute_ctx_t *)userdata;
    const char *src = (i && i->default_source_name && i->default_source_name[0] != '\0')
        ? i->default_source_name
        : "";
    pa_operation *op;
    if (src[0] == '\0' || strstr(src, ".monitor") != NULL) {
        op = pa_context_get_source_info_list(c, on_mic_mute_fallback_list, m);
        if (!op) {
            m->failed = true;
            m->done = true;
        } else {
            pa_operation_unref(op);
        }
        return;
    }
    snprintf(m->default_source, sizeof(m->default_source), "%s", src);
    op = pa_context_set_source_mute_by_name(c, src, m->target_mute ? 1 : 0, on_mic_mute_success, m);
    if (!op) {
        m->failed = true;
        m->done = true;
        return;
    }
    pa_operation_unref(op);
}

static void on_mic_mute_state(pa_context *c, void *userdata) {
    mic_mute_ctx_t *m = (mic_mute_ctx_t *)userdata;
    pa_context_state_t st = pa_context_get_state(c);
    if (st == PA_CONTEXT_READY) {
        pa_operation *op = pa_context_get_server_info(c, on_mic_mute_server_info, m);
        if (!op) {
            m->failed = true;
            m->done = true;
        } else {
            pa_operation_unref(op);
        }
    } else if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) {
        if (!m->done) {
            m->failed = true;
            m->done = true;
        }
    }
}
#endif

giri_sys_status_t giri_sys_query_mic(giri_sys_mic_t *out) {
#ifdef GIRI_HAVE_PULSE
    pa_mainloop *ml;
    pa_context *ctx;
    mic_query_ctx_t q;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    memset(&q, 0, sizeof(q));

    ml = pa_mainloop_new();
    if (!ml) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    ctx = pa_context_new(pa_mainloop_get_api(ml), "girisys-mic");
    if (!ctx) {
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    pa_context_set_state_callback(ctx, on_mic_query_state, &q);
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (!run_pulse_loop(ml, &q.done, 1500ULL)) {
        pa_context_set_state_callback(ctx, NULL, NULL);
        pa_context_disconnect(ctx);
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }
    const bool ok = (!q.failed && q.result.available);
    pa_context_set_state_callback(ctx, NULL, NULL);
    pa_context_disconnect(ctx);
    pa_context_unref(ctx);
    pa_mainloop_free(ml);

    if (!ok) {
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

giri_sys_status_t giri_sys_set_mic_mute(bool muted) {
#ifdef GIRI_HAVE_PULSE
    pa_mainloop *ml;
    pa_context *ctx;
    mic_mute_ctx_t m;

    memset(&m, 0, sizeof(m));
    m.target_mute = muted;

    ml = pa_mainloop_new();
    if (!ml) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    ctx = pa_context_new(pa_mainloop_get_api(ml), "girisys-mic-ctrl");
    if (!ctx) {
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    pa_context_set_state_callback(ctx, on_mic_mute_state, &m);
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (!run_pulse_loop(ml, &m.done, 1500ULL)) {
        pa_context_set_state_callback(ctx, NULL, NULL);
        pa_context_disconnect(ctx);
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }
    const bool failed = m.failed;
    pa_context_set_state_callback(ctx, NULL, NULL);
    pa_context_disconnect(ctx);
    pa_context_unref(ctx);
    pa_mainloop_free(ml);
    return failed ? GIRI_SYS_ERR_UNAVAILABLE : GIRI_SYS_OK;
#else
    (void)muted;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

#ifdef GIRI_HAVE_PULSE
typedef struct audio_list_ctx {
    bool is_sink;
    char default_name[128];
    giri_sys_audio_dev_t *out;
    size_t max_devs;
    size_t count;
    bool done;
    bool failed;
} audio_list_ctx_t;

static void on_list_sink_cb(pa_context *ctx, const pa_sink_info *info, int eol, void *ud) {
    audio_list_ctx_t *l = (audio_list_ctx_t *)ud;
    (void)ctx;
    if (eol > 0) { l->done = true; return; }
    if (eol < 0 || !info) { l->failed = true; l->done = true; return; }
    if (l->count < l->max_devs) {
        giri_sys_audio_dev_t *d = &l->out[l->count++];
        memset(d, 0, sizeof(*d));
        if (info->name) giri_bounded_copy(d->name, sizeof(d->name), info->name);
        if (info->description) giri_bounded_copy(d->description, sizeof(d->description), info->description);
        d->is_default = (info->name && strcmp(info->name, l->default_name) == 0);
        d->muted = info->mute != 0;
        d->volume_pct = (int)((pa_cvolume_avg(&info->volume) * 100ULL + PA_VOLUME_NORM / 2ULL) / PA_VOLUME_NORM);
    }
}

static void on_list_source_cb(pa_context *ctx, const pa_source_info *info, int eol, void *ud) {
    audio_list_ctx_t *l = (audio_list_ctx_t *)ud;
    (void)ctx;
    if (eol > 0) { l->done = true; return; }
    if (eol < 0 || !info) { l->failed = true; l->done = true; return; }
    if (info->monitor_of_sink != PA_INVALID_INDEX) return;
    if (info->name && strstr(info->name, ".monitor") != NULL) return;
    if (l->count < l->max_devs) {
        giri_sys_audio_dev_t *d = &l->out[l->count++];
        memset(d, 0, sizeof(*d));
        if (info->name) giri_bounded_copy(d->name, sizeof(d->name), info->name);
        if (info->description) giri_bounded_copy(d->description, sizeof(d->description), info->description);
        d->is_default = (info->name && strcmp(info->name, l->default_name) == 0);
        d->muted = info->mute != 0;
        d->volume_pct = (int)((pa_cvolume_avg(&info->volume) * 100ULL + PA_VOLUME_NORM / 2ULL) / PA_VOLUME_NORM);
    }
}

static void on_list_server_cb(pa_context *ctx, const pa_server_info *info, void *ud) {
    audio_list_ctx_t *l = (audio_list_ctx_t *)ud;
    if (!info) { l->failed = true; l->done = true; return; }
    if (l->is_sink) {
        if (info->default_sink_name) giri_bounded_copy(l->default_name, sizeof(l->default_name), info->default_sink_name);
        pa_operation *op = pa_context_get_sink_info_list(ctx, on_list_sink_cb, l);
        if (!op) { l->failed = true; l->done = true; } else pa_operation_unref(op);
    } else {
        if (info->default_source_name) giri_bounded_copy(l->default_name, sizeof(l->default_name), info->default_source_name);
        pa_operation *op = pa_context_get_source_info_list(ctx, on_list_source_cb, l);
        if (!op) { l->failed = true; l->done = true; } else pa_operation_unref(op);
    }
}

static void on_list_state_cb(pa_context *ctx, void *ud) {
    audio_list_ctx_t *l = (audio_list_ctx_t *)ud;
    pa_context_state_t st = pa_context_get_state(ctx);
    if (st == PA_CONTEXT_READY) {
        pa_operation *op = pa_context_get_server_info(ctx, on_list_server_cb, l);
        if (!op) { l->failed = true; l->done = true; } else pa_operation_unref(op);
    } else if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) {
        l->failed = true;
        l->done = true;
    }
}

static giri_sys_status_t list_audio_devs(bool is_sink, giri_sys_audio_dev_t *out_devs, size_t max_devs, size_t *out_count) {
    pa_mainloop *ml;
    pa_context *ctx;
    audio_list_ctx_t l;
    if (!out_devs || !out_count || max_devs == 0) return GIRI_SYS_ERR_INVALID_ARG;
    *out_count = 0;
    memset(&l, 0, sizeof(l));
    l.is_sink = is_sink;
    l.out = out_devs;
    l.max_devs = max_devs;
    ml = pa_mainloop_new();
    if (!ml) return GIRI_SYS_ERR_UNAVAILABLE;
    ctx = pa_context_new(pa_mainloop_get_api(ml), "girisys-audio-list");
    if (!ctx) { pa_mainloop_free(ml); return GIRI_SYS_ERR_UNAVAILABLE; }
    pa_context_set_state_callback(ctx, on_list_state_cb, &l);
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        pa_context_unref(ctx); pa_mainloop_free(ml); return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (!run_pulse_loop(ml, &l.done, 1500ULL)) {
        pa_context_set_state_callback(ctx, NULL, NULL);
        pa_context_disconnect(ctx); pa_context_unref(ctx); pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }
    pa_context_set_state_callback(ctx, NULL, NULL);
    pa_context_disconnect(ctx); pa_context_unref(ctx); pa_mainloop_free(ml);
    if (l.failed) return GIRI_SYS_ERR_UNAVAILABLE;
    *out_count = l.count;
    return GIRI_SYS_OK;
}

typedef struct audio_simple_ctx {
    bool is_sink;
    bool is_mic_vol;
    uint32_t level_pct;
    const char *target_name;
    bool matched;
    bool done;
    bool failed;
} audio_simple_ctx_t;

static void on_simple_success_cb(pa_context *ctx, int success, void *ud) {
    audio_simple_ctx_t *s = (audio_simple_ctx_t *)ud;
    (void)ctx;
    s->failed = (success == 0);
    s->done = true;
}

static void on_mic_vol_source_cb(pa_context *ctx, const pa_source_info *info, int eol, void *ud) {
    audio_simple_ctx_t *s = (audio_simple_ctx_t *)ud;
    if (eol > 0 || !info) {
        if (!s->done) { s->failed = true; s->done = true; }
        return;
    }
    pa_cvolume cv = info->volume;
    uint32_t clamped = s->level_pct > 100U ? 100U : s->level_pct;
    pa_volume_t pv = (pa_volume_t)(((unsigned long long)clamped * (unsigned long long)PA_VOLUME_NORM) / 100ULL);
    pa_cvolume_set(&cv, cv.channels > 0 ? cv.channels : 1, pv);
    pa_operation *op = pa_context_set_source_volume_by_name(ctx, info->name, &cv, on_simple_success_cb, s);
    if (!op) { s->failed = true; s->done = true; } else pa_operation_unref(op);
}

static void on_mic_vol_fallback_list_cb(pa_context *ctx, const pa_source_info *info, int eol, void *ud) {
    audio_simple_ctx_t *s = (audio_simple_ctx_t *)ud;
    if (eol > 0 || eol < 0 || !info) {
        if (!s->matched && !s->done) {
            s->failed = true;
            s->done = true;
        }
        return;
    }
    if (!s->matched && is_real_capture_source(info)) {
        pa_cvolume cv = info->volume;
        uint32_t clamped = s->level_pct > 100U ? 100U : s->level_pct;
        pa_volume_t pv = (pa_volume_t)(((unsigned long long)clamped * (unsigned long long)PA_VOLUME_NORM) / 100ULL);
        s->matched = true;
        pa_cvolume_set(&cv, cv.channels > 0 ? cv.channels : 1, pv);
        pa_operation *op = pa_context_set_source_volume_by_name(ctx, info->name, &cv, on_simple_success_cb, s);
        if (!op) { s->failed = true; s->done = true; } else pa_operation_unref(op);
    }
}

static void on_simple_server_cb(pa_context *ctx, const pa_server_info *info, void *ud) {
    audio_simple_ctx_t *s = (audio_simple_ctx_t *)ud;
    const char *src = (info && info->default_source_name && info->default_source_name[0] != '\0')
        ? info->default_source_name
        : "";
    pa_operation *op;
    if (src[0] == '\0' || strstr(src, ".monitor") != NULL) {
        op = pa_context_get_source_info_list(ctx, on_mic_vol_fallback_list_cb, s);
        if (!op) { s->failed = true; s->done = true; } else pa_operation_unref(op);
        return;
    }
    op = pa_context_get_source_info_by_name(ctx, src, on_mic_vol_source_cb, s);
    if (!op) { s->failed = true; s->done = true; } else pa_operation_unref(op);
}

static void on_simple_state_cb(pa_context *ctx, void *ud) {
    audio_simple_ctx_t *s = (audio_simple_ctx_t *)ud;
    pa_context_state_t st = pa_context_get_state(ctx);
    if (st == PA_CONTEXT_READY) {
        pa_operation *op = NULL;
        if (s->is_mic_vol) {
            op = pa_context_get_server_info(ctx, on_simple_server_cb, s);
        } else if (s->is_sink) {
            op = pa_context_set_default_sink(ctx, s->target_name, on_simple_success_cb, s);
        } else {
            op = pa_context_set_default_source(ctx, s->target_name, on_simple_success_cb, s);
        }
        if (!op) { s->failed = true; s->done = true; } else pa_operation_unref(op);
    } else if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) {
        s->failed = true;
        s->done = true;
    }
}
#endif

giri_sys_status_t giri_sys_list_audio_sinks(giri_sys_audio_dev_t *out_devs, size_t max_devs, size_t *out_count) {
#ifdef GIRI_HAVE_PULSE
    return list_audio_devs(true, out_devs, max_devs, out_count);
#else
    (void)out_devs; (void)max_devs;
    if (out_count) *out_count = 0;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_list_audio_sources(giri_sys_audio_dev_t *out_devs, size_t max_devs, size_t *out_count) {
#ifdef GIRI_HAVE_PULSE
    return list_audio_devs(false, out_devs, max_devs, out_count);
#else
    (void)out_devs; (void)max_devs;
    if (out_count) *out_count = 0;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_set_default_sink(const char *sink_name) {
#ifdef GIRI_HAVE_PULSE
    pa_mainloop *ml; pa_context *ctx; audio_simple_ctx_t s;
    if (!sink_name || sink_name[0] == '\0') return GIRI_SYS_ERR_INVALID_ARG;
    memset(&s, 0, sizeof(s)); s.is_sink = true; s.target_name = sink_name;
    ml = pa_mainloop_new(); if (!ml) return GIRI_SYS_ERR_UNAVAILABLE;
    ctx = pa_context_new(pa_mainloop_get_api(ml), "girisys-def-sink");
    if (!ctx) { pa_mainloop_free(ml); return GIRI_SYS_ERR_UNAVAILABLE; }
    pa_context_set_state_callback(ctx, on_simple_state_cb, &s);
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        pa_context_unref(ctx); pa_mainloop_free(ml); return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (!run_pulse_loop(ml, &s.done, 1500ULL)) {
        pa_context_set_state_callback(ctx, NULL, NULL);
        pa_context_disconnect(ctx); pa_context_unref(ctx); pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }
    pa_context_set_state_callback(ctx, NULL, NULL);
    pa_context_disconnect(ctx); pa_context_unref(ctx); pa_mainloop_free(ml);
    return s.failed ? GIRI_SYS_ERR_UNAVAILABLE : GIRI_SYS_OK;
#else
    (void)sink_name; return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_set_default_source(const char *source_name) {
#ifdef GIRI_HAVE_PULSE
    pa_mainloop *ml; pa_context *ctx; audio_simple_ctx_t s;
    if (!source_name || source_name[0] == '\0') return GIRI_SYS_ERR_INVALID_ARG;
    memset(&s, 0, sizeof(s)); s.is_sink = false; s.target_name = source_name;
    ml = pa_mainloop_new(); if (!ml) return GIRI_SYS_ERR_UNAVAILABLE;
    ctx = pa_context_new(pa_mainloop_get_api(ml), "girisys-def-src");
    if (!ctx) { pa_mainloop_free(ml); return GIRI_SYS_ERR_UNAVAILABLE; }
    pa_context_set_state_callback(ctx, on_simple_state_cb, &s);
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        pa_context_unref(ctx); pa_mainloop_free(ml); return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (!run_pulse_loop(ml, &s.done, 1500ULL)) {
        pa_context_set_state_callback(ctx, NULL, NULL);
        pa_context_disconnect(ctx); pa_context_unref(ctx); pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }
    pa_context_set_state_callback(ctx, NULL, NULL);
    pa_context_disconnect(ctx); pa_context_unref(ctx); pa_mainloop_free(ml);
    return s.failed ? GIRI_SYS_ERR_UNAVAILABLE : GIRI_SYS_OK;
#else
    (void)source_name; return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_set_mic_volume(uint32_t level_pct) {
#ifdef GIRI_HAVE_PULSE
    pa_mainloop *ml; pa_context *ctx; audio_simple_ctx_t s;
    memset(&s, 0, sizeof(s)); s.is_mic_vol = true; s.level_pct = level_pct;
    ml = pa_mainloop_new(); if (!ml) return GIRI_SYS_ERR_UNAVAILABLE;
    ctx = pa_context_new(pa_mainloop_get_api(ml), "girisys-mic-vol");
    if (!ctx) { pa_mainloop_free(ml); return GIRI_SYS_ERR_UNAVAILABLE; }
    pa_context_set_state_callback(ctx, on_simple_state_cb, &s);
    if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
        pa_context_unref(ctx); pa_mainloop_free(ml); return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (!run_pulse_loop(ml, &s.done, 1500ULL)) {
        pa_context_set_state_callback(ctx, NULL, NULL);
        pa_context_disconnect(ctx); pa_context_unref(ctx); pa_mainloop_free(ml);
        return GIRI_SYS_ERR_TIMEOUT;
    }
    pa_context_set_state_callback(ctx, NULL, NULL);
    pa_context_disconnect(ctx); pa_context_unref(ctx); pa_mainloop_free(ml);
    return s.failed ? GIRI_SYS_ERR_UNAVAILABLE : GIRI_SYS_OK;
#else
    (void)level_pct; return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}
