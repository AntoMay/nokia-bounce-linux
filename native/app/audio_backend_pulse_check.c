/*
 * audio_backend_pulse_check.c -- PipeWire backend state-machine self-test.
 *
 * It links libpulse-simple but never writes a sample: construction, format
 * rejection, pre-open errors, reset and the server probe are exercised. The
 * probe result is REPORTED, never asserted, because a host with no desktop
 * sound server is still a valid build/run environment. The audible routing
 * check is a separate live run inspected with `pactl`.
 */
#include "audio_backend_pulse.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect(int condition, const char *description)
{
    if (condition) {
        (void)printf("      ok   %s\n", description);
    } else {
        (void)printf("      FAIL %s\n", description);
        ++failures;
    }
}

int main(void)
{
    BounceAudioBackend backend;
    BounceAudioPulseState state;
    BounceAudioBackendFormat format;

    (void)printf("PipeWire backend (libpulse-simple, no sample written)\n");

    expect(bounce_audio_backend_pulse_init(NULL, &state, NULL)
               == BOUNCE_AUDIO_BACKEND_ERR_NULL_ARGUMENT,
           "init refuses a NULL backend");
    expect(bounce_audio_backend_pulse_init(&backend, NULL, NULL)
               == BOUNCE_AUDIO_BACKEND_ERR_NULL_ARGUMENT,
           "init refuses a NULL state");
    bounce_audio_backend_pulse_reset(NULL); /* documented no-op */
    expect(1, "reset(NULL) is safe");

    expect(bounce_audio_backend_pulse_init(&backend, &state, "sink-X")
               == BOUNCE_AUDIO_BACKEND_OK,
           "init wires a caller-owned state");
    expect(bounce_audio_backend_is_complete(&backend),
           "the backend table is complete before any connection");
    expect(strcmp(backend.name(&backend), "pipewire") == 0,
           "the backend identifies itself as pipewire");
    expect(strcmp(state.device, "sink-X") == 0,
           "an explicit sink name is remembered verbatim");
    expect(state.stream == NULL && state.open == 0,
           "init opens no connection");
    expect(state.volume == 100u, "init defaults to full volume");
    expect(bounce_audio_backend_pulse_set_volume(&state, 40u) == 0
               && state.volume == 40u,
           "a closed backend stores the volume without connecting");
    expect(bounce_audio_backend_pulse_set_volume(&state, 250u) == 0
               && state.volume == 100u,
           "an out-of-range volume is clamped, never wrapped");
    expect(bounce_audio_backend_pulse_set_volume(&state, 0u) == 0
               && state.volume == 0u,
           "stored zero is a valid mute, not an absent value");
    expect(bounce_audio_backend_pulse_set_volume(NULL, 50u) == 0,
           "set_volume(NULL, ...) is a safe no-op");

    bounce_audio_backend_default_format(&format);
    expect(backend.write_pcm(&backend, NULL, 1)
               == BOUNCE_AUDIO_BACKEND_ERR_NULL_ARGUMENT,
           "a NULL sample buffer with frames is refused");
    expect(backend.write_pcm(&backend, NULL, 0)
               == BOUNCE_AUDIO_BACKEND_ERR_STATE,
           "a zero-frame write still requires an open backend (as ALSA does)");
    {
        int16_t sample = 0;

        expect(backend.write_pcm(&backend, &sample, 1)
                   == BOUNCE_AUDIO_BACKEND_ERR_STATE,
               "writing before open is refused");
    }
    expect(backend.drain(&backend) == BOUNCE_AUDIO_BACKEND_ERR_STATE,
           "draining before open is refused");
    expect(strlen(backend.last_error(&backend)) > 0u,
           "a refused operation records a readable error");

    format.channels = 0u;
    expect(backend.open(&backend, &format, NULL)
               == BOUNCE_AUDIO_BACKEND_ERR_UNSUPPORTED_FORMAT,
           "an invalid PCM format is rejected before connecting");

    bounce_audio_backend_pulse_reset(&state);
    expect(state.device[0] == '\0' && state.error[0] == '\0'
               && state.open == 0 && state.stream == NULL
               && state.volume == 100u,
           "reset clears name, error, open flag and volume");

    (void)printf("  live server observation (not an assertion)\n");
    (void)printf("      ..   pulse/pipeWire server reachable: %s\n",
                 bounce_audio_backend_pulse_server_available()
                     ? "yes" : "no");

    (void)printf("PipeWire backend: %s (%d failure(s))\n",
                 failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
