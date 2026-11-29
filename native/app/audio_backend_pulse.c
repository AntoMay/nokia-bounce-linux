/*
 * audio_backend_pulse.c -- PipeWire desktop-audio backend implementation.
 *
 * The ONLY file in the audio path that includes <pulse/...>. It is confined here
 * by design so the portable backend interface stays free of platform headers.
 *
 * Target B PCM, all ENGINEERING PARAMETERS and not recovered Nokia values:
 *     44100 Hz   S16_LE   mono (1 channel)   interleaved
 *
 * This file is handed finished int16 frames. It knows nothing about RTPL, notes,
 * gameplay or the original MIDlet. The desktop server may resample to its own
 * sink format; that is a server property, not a decision made here.
 *
 * ERROR POLICY
 *   A failed connect/write/drain is reported through BounceAudioBackendStatus
 *   with Pulse's own explanation in last_error(). There is no retry against a
 *   second sink, no ALSA substitution and no Null degradation. The caller owns
 *   the decision, exactly as with the ALSA backend.
 *
 * THREADING
 *   pa_simple_write may block. The player calls it only from its audio worker.
 */

#include "audio_backend_pulse.h"

/* Platform headers: confined to this file by design. */
#include <pulse/context.h>
#include <pulse/error.h>
#include <pulse/introspect.h>
#include <pulse/mainloop.h>
#include <pulse/operation.h>
#include <pulse/proplist.h>
#include <pulse/simple.h>
#include <pulse/volume.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Application and stream names are diagnostic labels in the desktop mixer. */
#define BOUNCE_AUDIO_PULSE_APP_NAME "Nokia Bounce Linux"
#define BOUNCE_AUDIO_PULSE_STREAM_NAME "game audio"

static void bounce_audio_pulse_copy(char *dst, size_t capacity,
                                    const char *src)
{
    size_t i;

    if (dst == NULL || capacity == 0u) {
        return;
    }
    if (src == NULL) {
        src = "";
    }
    for (i = 0u; i + 1u < capacity && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

static void bounce_audio_pulse_error(BounceAudioPulseState *state,
                                     const char *context, int pulse_error)
{
    const char *detail;

    if (state == NULL) {
        return;
    }
    detail = (pulse_error != 0) ? pa_strerror(pulse_error) : NULL;
    if (detail != NULL && detail[0] != '\0') {
        (void)snprintf(state->error, sizeof(state->error), "%s: %s",
                       context, detail);
    } else {
        bounce_audio_pulse_copy(state->error, sizeof(state->error), context);
    }
}

static void bounce_audio_pulse_clear_error(BounceAudioPulseState *state)
{
    if (state != NULL) {
        state->error[0] = '\0';
    }
}

/* -------------------------------------------------------------------------
 * Desktop mixer mirroring.
 *
 * pa_simple deliberately exposes no sink-input index and no volume control. To
 * keep the playback path simple we open a SHORT-LIVED second connection, find
 * this process's stream by its exact application/media labels and PID, and set
 * that sink-input's volume. Nothing is read from or written to the playback
 * stream here, so the worker and this UI-side operation never share state.
 * ------------------------------------------------------------------------- */

typedef struct BouncePulseSinkMatch {
    uint32_t index;
    uint32_t sink_index;
    unsigned int channels;
    int found;
} BouncePulseSinkMatch;

/* A named sink must exist, and the new stream must actually land on it. */
typedef struct BouncePulseSinkByName {
    const char *name;
    uint32_t index;
    int found;
} BouncePulseSinkByName;

static void bounce_audio_pulse_sink_info_cb(pa_context *context,
                                            const pa_sink_input_info *info,
                                            int eol,
                                            void *userdata)
{
    BouncePulseSinkMatch *match = (BouncePulseSinkMatch *)userdata;
    const char *application;
    const char *media;
    const char *pid_text;
    long pid;

    (void)context;
    if (eol != 0 || info == NULL || match == NULL || match->found) {
        return;
    }
    application = pa_proplist_gets(info->proplist, PA_PROP_APPLICATION_NAME);
    media = pa_proplist_gets(info->proplist, PA_PROP_MEDIA_NAME);
    pid_text = pa_proplist_gets(info->proplist, "application.process.id");
    if (application == NULL || media == NULL || pid_text == NULL) {
        return;
    }
    if (strcmp(application, BOUNCE_AUDIO_PULSE_APP_NAME) != 0
        || strcmp(media, BOUNCE_AUDIO_PULSE_STREAM_NAME) != 0) {
        return; /* Never touch Brave or any other application's stream. */
    }
    pid = strtol(pid_text, NULL, 10);
    if (pid != (long)getpid()) {
        return;
    }
    match->index = info->index;
    match->sink_index = info->sink;
    match->channels = info->volume.channels;
    match->found = 1;
}

static void bounce_audio_pulse_sink_by_name_cb(pa_context *context,
                                               const pa_sink_info *info,
                                               int eol, void *userdata)
{
    BouncePulseSinkByName *match = (BouncePulseSinkByName *)userdata;

    (void)context;
    if (eol != 0 || info == NULL || match == NULL || match->found
        || match->name == NULL || info->name == NULL) {
        return;
    }
    if (strcmp(info->name, match->name) != 0) {
        return;
    }
    match->index = info->index;
    match->found = 1;
}

static void bounce_audio_pulse_op_done_cb(pa_context *context, int success,
                                          void *userdata)
{
    int *done = (int *)userdata;

    (void)context;
    (void)success;
    if (done != NULL) {
        *done = 1;
    }
}

/*
 * Bound every wait: the game's UI thread calls this on a volume change, so a
 * sick server must not be able to hang the frame loop. A fixed iteration count
 * was too small here -- PipeWire goes through AUTHORIZING/SETTING_NAME before
 * READY, and those transitions consume events without completing the request.
 * Wait on the state/operation flag with a wall-clock deadline instead.
 */
#define BOUNCE_AUDIO_PULSE_WAIT_MS 3000L

static int bounce_audio_pulse_wait(pa_mainloop *loop, pa_operation *operation,
                                   int *flag)
{
    struct timespec start;
    struct timespec now;
    long elapsed_ms;

    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0) {
        return 0;
    }
    for (;;) {
        if ((flag != NULL && *flag != 0)
            || (operation != NULL
                && pa_operation_get_state(operation) != PA_OPERATION_RUNNING)) {
            return 1;
        }
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
            return 0;
        }
        elapsed_ms = (now.tv_sec - start.tv_sec) * 1000L
                   + (now.tv_nsec - start.tv_nsec) / 1000000L;
        if (elapsed_ms >= BOUNCE_AUDIO_PULSE_WAIT_MS) {
            return 0;
        }
        if (pa_mainloop_iterate(loop, 1, NULL) < 0) {
            return 0;
        }
    }
}

static void bounce_audio_pulse_state_cb(pa_context *context, void *userdata)
{
    int *settled = (int *)userdata;
    pa_context_state_t state;

    if (settled == NULL) {
        return;
    }
    state = pa_context_get_state(context);
    if (state == PA_CONTEXT_READY || state == PA_CONTEXT_FAILED
        || state == PA_CONTEXT_TERMINATED) {
        *settled = 1;
    }
}

/*
 * An explicit sink ID is a promise, not a hint. Some Pulse-compatible servers
 * accept pa_simple_new() with an unknown device and silently connect the stream
 * to their default sink; that would leave the UI showing a device that is not
 * carrying the audio. Ask the server for the named sink, then ask it which sink
 * our stream actually landed on. Both queries are short-lived and bounded.
 */
static int bounce_audio_pulse_stream_on_named_sink(const char *name)
{
    pa_mainloop *loop;
    pa_mainloop_api *api;
    pa_context *context;
    pa_operation *operation;
    BouncePulseSinkByName named;
    BouncePulseSinkMatch match;
    int attempt;
    int settled = 0;
    int verified = 0;

    if (name == NULL || name[0] == '\0') {
        return 1; /* System Default: anything the server chooses is correct. */
    }
    loop = pa_mainloop_new();
    if (loop == NULL) {
        return 0;
    }
    api = pa_mainloop_get_api(loop);
    context = pa_context_new(api, "Nokia Bounce Linux device check");
    if (context == NULL) {
        pa_mainloop_free(loop);
        return 0;
    }
    pa_context_set_state_callback(context, bounce_audio_pulse_state_cb,
                                  &settled);
    if (pa_context_connect(context, NULL, PA_CONTEXT_NOFLAGS, NULL) < 0) {
        goto cleanup;
    }
    (void)bounce_audio_pulse_wait(loop, NULL, &settled);
    if (pa_context_get_state(context) != PA_CONTEXT_READY) {
        goto cleanup;
    }

    memset(&named, 0, sizeof(named));
    named.name = name;
    operation = pa_context_get_sink_info_list(
        context, bounce_audio_pulse_sink_by_name_cb, &named);
    if (operation == NULL) {
        goto cleanup;
    }
    (void)bounce_audio_pulse_wait(loop, operation, NULL);
    pa_operation_unref(operation);
    if (!named.found) {
        goto cleanup; /* The chosen sink does not exist on this server. */
    }

    memset(&match, 0, sizeof(match));
    for (attempt = 0; attempt < 20 && !match.found; ++attempt) {
        operation = pa_context_get_sink_input_info_list(
            context, bounce_audio_pulse_sink_info_cb, &match);
        if (operation == NULL) {
            goto cleanup;
        }
        (void)bounce_audio_pulse_wait(loop, operation, NULL);
        pa_operation_unref(operation);
        if (match.found) {
            break;
        }
        if (pa_mainloop_prepare(loop, 50000) >= 0) {
            (void)pa_mainloop_poll(loop);
            (void)pa_mainloop_dispatch(loop);
        }
    }
    verified = match.found && match.sink_index == named.index;

cleanup:
    pa_context_disconnect(context);
    pa_context_unref(context);
    pa_mainloop_free(loop);
    return verified;
}

static int bounce_audio_pulse_apply_sink_volume(unsigned int volume)
{
    pa_mainloop *loop;
    pa_mainloop_api *api;
    pa_context *context;
    pa_context_state_t state;
    pa_operation *operation;
    BouncePulseSinkMatch match;
    pa_cvolume cvolume;
    int attempt;
    int settled = 0;
    int done = 0;
    int applied = 0;

    if (volume > 100u) {
        volume = 100u;
    }
    loop = pa_mainloop_new();
    if (loop == NULL) {
        return 0;
    }
    api = pa_mainloop_get_api(loop);
    context = pa_context_new(api, "Nokia Bounce Linux volume");
    if (context == NULL) {
        pa_mainloop_free(loop);
        return 0;
    }
    pa_context_set_state_callback(context, bounce_audio_pulse_state_cb,
                                  &settled);
    if (pa_context_connect(context, NULL, PA_CONTEXT_NOFLAGS, NULL) < 0) {
        goto cleanup;
    }
    (void)bounce_audio_pulse_wait(loop, NULL, &settled);
    state = pa_context_get_state(context);
    if (state != PA_CONTEXT_READY) {
        goto cleanup;
    }

    /*
     * pa_simple_new() returns before PipeWire has necessarily published the
     * sink input, and stream-restore can apply its own value just after that.
     * Retry the LIST for a short bounded window so a startup volume (restored
     * from record 6) reaches the stream that is actually playing.
     */
    memset(&match, 0, sizeof(match));
    for (attempt = 0; attempt < 20 && !match.found; ++attempt) {
        operation = pa_context_get_sink_input_info_list(
            context, bounce_audio_pulse_sink_info_cb, &match);
        if (operation == NULL) {
            goto cleanup;
        }
        (void)bounce_audio_pulse_wait(loop, operation, NULL);
        pa_operation_unref(operation);
        if (match.found) {
            break;
        }
        if (pa_mainloop_prepare(loop, 50000) >= 0) {
            (void)pa_mainloop_poll(loop);
            (void)pa_mainloop_dispatch(loop);
        }
    }
    if (!match.found || match.channels == 0u) {
        goto cleanup; /* Not ready or already gone: report, do not guess. */
    }

    pa_cvolume_reset(&cvolume, match.channels);
    pa_cvolume_set(&cvolume, match.channels,
                   (pa_volume_t)(((uint32_t)PA_VOLUME_NORM * volume) / 100u));
    operation = pa_context_set_sink_input_volume(
        context, match.index, &cvolume, bounce_audio_pulse_op_done_cb, &done);
    if (operation == NULL) {
        goto cleanup;
    }
    (void)bounce_audio_pulse_wait(loop, operation, &done);
    pa_operation_unref(operation);
    applied = done ? 1 : 0;

cleanup:
    pa_context_disconnect(context);
    pa_context_unref(context);
    pa_mainloop_free(loop);
    return applied;
}

int bounce_audio_backend_pulse_set_volume(BounceAudioPulseState *state,
                                          unsigned int volume)
{
    if (state == NULL) {
        return 0;
    }
    if (volume > 100u) {
        volume = 100u;
    }
    state->volume = volume;
    if (!state->open || state->stream == NULL) {
        return 0; /* Stored for a later open; no stream to mirror yet. */
    }
    return bounce_audio_pulse_apply_sink_volume(volume);
}

static const char *bounce_audio_pulse_last_error(
    const BounceAudioBackend *self)
{
    const BounceAudioPulseState *state;

    if (self == NULL || self->state == NULL) {
        return "";
    }
    state = (const BounceAudioPulseState *)self->state;
    return state->error;
}

static const char *bounce_audio_pulse_name(const BounceAudioBackend *self)
{
    (void)self;
    return "pipewire";
}

static pa_sample_spec bounce_audio_pulse_spec(
    const BounceAudioBackendFormat *format)
{
    pa_sample_spec spec;

    spec.format = PA_SAMPLE_S16LE;
    spec.rate = format->sample_rate_hz;
    spec.channels = (uint8_t)format->channels;
    return spec;
}

/*
 * Connect to the default sink (or the explicitly named Pulse sink). This is a
 * real blocking connection, but it is made from the player's worker thread.
 */
static BounceAudioBackendStatus bounce_audio_pulse_open(
    BounceAudioBackend *self,
    const BounceAudioBackendFormat *format,
    const char *device_name)
{
    BounceAudioPulseState *state;
    pa_sample_spec spec;
    int pulse_error = 0;

    if (self == NULL || self->state == NULL || format == NULL) {
        return BOUNCE_AUDIO_BACKEND_ERR_NULL_ARGUMENT;
    }
    state = (BounceAudioPulseState *)self->state;
    if (state->open) {
        bounce_audio_pulse_error(state, "backend is already open", 0);
        return BOUNCE_AUDIO_BACKEND_ERR_STATE;
    }
    if (!bounce_audio_backend_format_is_valid(format)) {
        bounce_audio_pulse_error(state, "unsupported PCM format requested", 0);
        return BOUNCE_AUDIO_BACKEND_ERR_UNSUPPORTED_FORMAT;
    }

    bounce_audio_pulse_copy(state->device, sizeof(state->device),
                            (device_name != NULL) ? device_name
                                                  : state->device);
    state->sample_rate_hz = format->sample_rate_hz;
    state->channels = format->channels;
    spec = bounce_audio_pulse_spec(format);
    if (!pa_sample_spec_valid(&spec)) {
        bounce_audio_pulse_error(state, "Pulse rejected the PCM format", 0);
        return BOUNCE_AUDIO_BACKEND_ERR_CONFIGURE;
    }

    state->stream = pa_simple_new(NULL, BOUNCE_AUDIO_PULSE_APP_NAME,
                                  PA_STREAM_PLAYBACK,
                                  state->device[0] != '\0' ? state->device
                                                           : NULL,
                                  BOUNCE_AUDIO_PULSE_STREAM_NAME, &spec,
                                  NULL, NULL, &pulse_error);
    if (state->stream == NULL) {
        bounce_audio_pulse_error(state, "pa_simple_new failed", pulse_error);
        return BOUNCE_AUDIO_BACKEND_ERR_OPEN;
    }

    if (!bounce_audio_pulse_stream_on_named_sink(state->device)) {
        pa_simple_free(state->stream);
        state->stream = NULL;
        bounce_audio_pulse_error(state, "requested sink was not used", 0);
        return BOUNCE_AUDIO_BACKEND_ERR_OPEN;
    }

    state->open = 1;
    bounce_audio_pulse_clear_error(state);
    /* Apply the stored volume at first open as well as on later UI changes. */
    (void)bounce_audio_backend_pulse_set_volume(state, state->volume);
    return BOUNCE_AUDIO_BACKEND_OK;
}

static BounceAudioBackendStatus bounce_audio_pulse_write(
    BounceAudioBackend *self,
    const int16_t *samples,
    size_t frames)
{
    BounceAudioPulseState *state;
    BounceAudioBackendStatus precheck;
    size_t frame_bytes;
    size_t bytes;
    int pulse_error = 0;

    precheck = bounce_audio_backend_precheck_write(self, samples, frames);
    if (precheck != BOUNCE_AUDIO_BACKEND_OK) {
        return precheck;
    }
    state = (BounceAudioPulseState *)self->state;
    if (!state->open || state->stream == NULL) {
        bounce_audio_pulse_error(state, "write before open", 0);
        return BOUNCE_AUDIO_BACKEND_ERR_STATE;
    }
    if (frames == 0u) {
        return BOUNCE_AUDIO_BACKEND_OK; /* Documented no-op. */
    }

    frame_bytes = state->channels * sizeof(int16_t);
    if (frame_bytes == 0u || frames > SIZE_MAX / frame_bytes) {
        bounce_audio_pulse_error(state, "PCM byte count overflow", 0);
        return BOUNCE_AUDIO_BACKEND_ERR_WRITE;
    }
    bytes = frames * frame_bytes;
    if (pa_simple_write(state->stream, samples, bytes, &pulse_error) < 0) {
        bounce_audio_pulse_error(state, "pa_simple_write failed", pulse_error);
        return BOUNCE_AUDIO_BACKEND_ERR_WRITE;
    }
    bounce_audio_pulse_clear_error(state);
    return BOUNCE_AUDIO_BACKEND_OK;
}

static BounceAudioBackendStatus bounce_audio_pulse_drain(
    BounceAudioBackend *self)
{
    BounceAudioPulseState *state;
    int pulse_error = 0;

    if (self == NULL || self->state == NULL) {
        return BOUNCE_AUDIO_BACKEND_ERR_NULL_ARGUMENT;
    }
    state = (BounceAudioPulseState *)self->state;
    if (!state->open || state->stream == NULL) {
        bounce_audio_pulse_error(state, "drain before open", 0);
        return BOUNCE_AUDIO_BACKEND_ERR_STATE;
    }
    if (pa_simple_drain(state->stream, &pulse_error) < 0) {
        bounce_audio_pulse_error(state, "pa_simple_drain failed", pulse_error);
        return BOUNCE_AUDIO_BACKEND_ERR_WRITE;
    }
    bounce_audio_pulse_clear_error(state);
    return BOUNCE_AUDIO_BACKEND_OK;
}

static void bounce_audio_pulse_close(BounceAudioBackend *self)
{
    BounceAudioPulseState *state;

    if (self == NULL || self->state == NULL) {
        return;
    }
    state = (BounceAudioPulseState *)self->state;
    if (state->stream != NULL) {
        (void)pa_simple_free(state->stream);
        state->stream = NULL;
    }
    state->open = 0;
}

void bounce_audio_backend_pulse_reset(BounceAudioPulseState *state)
{
    if (state == NULL) {
        return;
    }
    state->stream = NULL;
    state->sample_rate_hz = 0u;
    state->channels = 0u;
    state->volume = 100u;
    state->open = 0;
    state->device[0] = '\0';
    state->error[0] = '\0';
}

int bounce_audio_backend_pulse_server_available(void)
{
    BounceAudioBackendFormat format;
    pa_sample_spec spec;
    pa_simple *stream;
    int pulse_error = 0;

    bounce_audio_backend_default_format(&format);
    spec = bounce_audio_pulse_spec(&format);
    if (!pa_sample_spec_valid(&spec)) {
        return 0;
    }
    stream = pa_simple_new(NULL, "Nokia Bounce probe", PA_STREAM_PLAYBACK,
                           NULL, "availability probe", &spec, NULL, NULL,
                           &pulse_error);
    if (stream == NULL) {
        return 0;
    }
    (void)pa_simple_free(stream);
    return 1;
}

BounceAudioBackendStatus bounce_audio_backend_pulse_init(
    BounceAudioBackend *backend,
    BounceAudioPulseState *state,
    const char *device_name)
{
    if (backend == NULL || state == NULL) {
        return BOUNCE_AUDIO_BACKEND_ERR_NULL_ARGUMENT;
    }

    bounce_audio_backend_pulse_reset(state);
    bounce_audio_pulse_copy(state->device, sizeof(state->device),
                            (device_name != NULL) ? device_name : "");

    backend->open = bounce_audio_pulse_open;
    backend->write_pcm = bounce_audio_pulse_write;
    backend->drain = bounce_audio_pulse_drain;
    backend->close = bounce_audio_pulse_close;
    backend->name = bounce_audio_pulse_name;
    backend->last_error = bounce_audio_pulse_last_error;
    backend->state = state;
    return BOUNCE_AUDIO_BACKEND_OK;
}
