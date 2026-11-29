#ifndef BOUNCE_AUDIO_DEVICE_ENUM_H
#define BOUNCE_AUDIO_DEVICE_ENUM_H

/*
 * Output-device choices for the Audio settings page.
 *
 * This is deliberately NOT an SDL wrapper. The shipping game is strict C11 on
 * X11 with its own backend boundary (audio_backend.h); adding SDL only for
 * enumeration would violate AGENTS.md and would not match the backends the
 * player actually uses. Enumeration therefore asks the two backends we ship:
 *   - the PulseAudio-compatible server (PipeWire on current desktops), and
 *   - ALSA's own PCM name hints.
 * Neither path opens a playback stream, changes host configuration, or uses a
 * hard-coded device list.
 *
 * IDs are namespaced with a stable prefix because a Pulse sink name and an
 * ALSA PCM name are not guaranteed to be unique against each other. The empty
 * ID is the portable "System Default" choice and is always entry 0.
 */

#include <stddef.h>

#define BOUNCE_AUDIO_OUTPUT_DEVICE_ID_MAX 128u
#define BOUNCE_AUDIO_OUTPUT_DEVICE_LABEL_MAX 128u
#define BOUNCE_AUDIO_OUTPUT_DEVICE_MAX 32u

#define BOUNCE_AUDIO_OUTPUT_DEVICE_PULSE_PREFIX "pulse:"
#define BOUNCE_AUDIO_OUTPUT_DEVICE_ALSA_PREFIX "alsa:"

typedef struct BounceAudioOutputDevice {
    char id[BOUNCE_AUDIO_OUTPUT_DEVICE_ID_MAX];
    char label[BOUNCE_AUDIO_OUTPUT_DEVICE_LABEL_MAX];
} BounceAudioOutputDevice;

typedef struct BounceAudioOutputDeviceList {
    BounceAudioOutputDevice items[BOUNCE_AUDIO_OUTPUT_DEVICE_MAX];
    size_t count;
} BounceAudioOutputDeviceList;

/* Always succeeds; count is at least one (System Default). */
int bounce_audio_output_devices_enumerate(BounceAudioOutputDeviceList *out);

/*
 * Split a stored ID into its backend flag and the raw device name.
 * Returns 0 for a valid ID, including the empty System Default ID.
 * *use_pulse is 1 for a pulse: ID and 0 for an alsa: ID.
 */
int bounce_audio_output_device_parse(const char *id, char *raw,
                                     size_t raw_capacity, int *use_pulse);

/* Find the display label for an ID; falls back to "System Default". */
const char *bounce_audio_output_device_label(
    const BounceAudioOutputDeviceList *list, const char *id);

#endif
