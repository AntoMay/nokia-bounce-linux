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
#include <pulse/error.h>
#include <pulse/simple.h>

#include <limits.h>
#include <stdio.h>
#include <string.h>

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

    state->open = 1;
    bounce_audio_pulse_clear_error(state);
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
