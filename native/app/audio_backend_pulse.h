/*
 * audio_backend_pulse.h -- PipeWire desktop-audio backend.
 *
 * WHAT IT IS
 *   A portable-declaration / platform-implementation pair like the ALSA and
 *   Null backends. It talks to the PipeWire PulseAudio-compatible server via
 *   libpulse-simple, so rendered PCM reaches the session's DEFAULT SINK -- the
 *   same sink Brave uses -- instead of opening an ALSA PCM directly. That is the
 *   property the desktop capture path (SoundPush's sink monitor) needs.
 *
 * WHAT IT IS NOT
 *   Not a fallback and not an auto-detection mechanism. Nothing here opens a
 *   connection until the player calls open(), and a failed open is reported to
 *   the caller. No device is substituted and no Null downgrade occurs.
 *
 * PLATFORM SEPARATION
 *   This header has no <pulse/...> include. The only Pulse type visible here is
 *   a forward declaration matching `typedef struct pa_simple pa_simple;`.
 *   Everything else lives in audio_backend_pulse.c, so a build without libpulse
 *   can still compile this header, the player and the Null backend.
 *
 * DEVICE SELECTION
 *   An empty device name means the Pulse/PipeWire default sink. A non-empty name
 *   is a SINK name in Pulse's namespace (e.g.
 *   `alsa_output.pci-0000_30_00.1.hdmi-stereo`), never an ALSA `plughw:` name.
 *   The vendor-aware ALSA recommender deliberately does not supply a name when
 *   this backend is selected.
 *
 * ALLOCATION / THREADING
 *   None in the interface: the caller owns the state. write_pcm may block, so
 *   the player's dedicated audio thread is the only caller, as with ALSA.
 */
#ifndef BOUNCE_NATIVE_APP_AUDIO_BACKEND_PULSE_H
#define BOUNCE_NATIVE_APP_AUDIO_BACKEND_PULSE_H

#include <stddef.h>
#include <stdint.h>

#include "audio_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Mirrors Pulse's own opaque handle without exposing its header here. */
typedef struct pa_simple pa_simple;

#define BOUNCE_AUDIO_PULSE_DEVICE_CAPACITY 128u
#define BOUNCE_AUDIO_PULSE_ERROR_CAPACITY  256u

typedef struct BounceAudioPulseState {
    pa_simple *stream; /* NULL until a successful open */
    unsigned int sample_rate_hz;
    unsigned int channels;
    unsigned int volume; /* 0..100, mirrored to the sink-input's slider */
    int open;
    char device[BOUNCE_AUDIO_PULSE_DEVICE_CAPACITY]; /* "" = default sink */
    char error[BOUNCE_AUDIO_PULSE_ERROR_CAPACITY];
} BounceAudioPulseState;

/*
 * Wire `backend` to the PipeWire implementation using caller-owned `state`.
 * `device_name` may be NULL or "" for the default sink; a non-empty value is
 * remembered verbatim as a Pulse sink name. No connection is opened here.
 */
BounceAudioBackendStatus bounce_audio_backend_pulse_init(
    BounceAudioBackend *backend,
    BounceAudioPulseState *state,
    const char *device_name);

/*
 * Non-zero when a Pulse/PipeWire server accepted a short-lived playback stream
 * with the Target B format. Opens and closes it without writing a sample, so a
 * check can REPORT host availability without asserting it or making noise.
 */
int bounce_audio_backend_pulse_server_available(void);

/*
 * Mirror the game's 0..100 volume onto the desktop sink-input slider. The value
 * is always stored; it is applied to the Pulse/PipeWire server only when a
 * stream is open AND this process's "Nokia Bounce Linux" sink input is found.
 * Returns 1 when the server was actually updated, 0 when only local state
 * changed (closed backend, no matching stream, or a server failure). A failed
 * update is reported, never retried against another stream.
 *
 * When this returns 1 the audio player stops applying its own software gain:
 * the desktop mixer becomes the single gain stage, so the slider matches the
 * in-game number instead of attenuating the PCM twice.
 */
int bounce_audio_backend_pulse_set_volume(BounceAudioPulseState *state,
                                          unsigned int volume);

/* Zero the state, closing nothing. Safe with NULL. */
void bounce_audio_backend_pulse_reset(BounceAudioPulseState *state);

#ifdef __cplusplus
}
#endif

#endif /* BOUNCE_NATIVE_APP_AUDIO_BACKEND_PULSE_H */
