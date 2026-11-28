/*
 * audio_device_recommend.h -- vendor/device-aware ALSA output recommendation.
 *
 * WHAT THIS IS (AND IS NOT)
 *   This is a NATIVE-ONLY convenience, not a recovered Java rule and not an
 *   external-source claim. The original MIDlet asked the platform for its
 *   default sound; the Linux port has to name an ALSA PCM instead. On hosts
 *   with several cards -- HDMI, USB, analog -- ALSA's bare "default" often
 *   points at the one a desktop sound server already holds. This module reads
 *   what the kernel already publishes about playback devices and RANKS them,
 *   so the game can suggest a sensible PCM name when the player gave no name.
 *
 *   It is a RECOMMENDATION, not a policy imposed on the player:
 *     - --audio-device=NAME is still exact and never replaced;
 *     - --audio-backend=null never probes anything;
 *     - when no candidate is found the caller keeps the previous behaviour
 *       (a NULL name, i.e. ALSA's own "default");
 *     - nothing here opens a PCM, writes a sample, or falls back to a second
 *       device after a failed open.
 *
 * WHERE THE FACTS COME FROM
 *   /proc/asound/card<N>/pcm<D>p/info gives the playback stream's `id`, e.g.
 *   "ALC897 Analog" or "HDMI 0". /sys/class/sound/card<N>/device/vendor gives
 *   the PCI/USB vendor ID of the controller when the kernel exposes one. Both
 *   are kernel interfaces, not guesses and not network data. Roots are
 *   parameters so the ranking can be tested against a fixture without audio
 *   hardware.
 */
#ifndef BOUNCE_NATIVE_APP_AUDIO_DEVICE_RECOMMEND_H
#define BOUNCE_NATIVE_APP_AUDIO_DEVICE_RECOMMEND_H

#define BOUNCE_AUDIO_DEVICE_NAME_CAPACITY 96u
#define BOUNCE_AUDIO_DEVICE_LABEL_CAPACITY 128u

typedef struct BounceAudioDeviceRecommendation {
    /* ALSA plug name of the best playback stream, e.g. "plughw:2,0". */
    char pcm_name[BOUNCE_AUDIO_DEVICE_NAME_CAPACITY];
    /* The kernel's own `id` line, e.g. "ALC897 Analog". */
    char label[BOUNCE_AUDIO_DEVICE_LABEL_CAPACITY];
    unsigned int card_index;
    unsigned int device_index;
    /* PCI/USB vendor ID, or -1 when the kernel does not publish one. */
    int vendor_id;
    /* Higher is better; negative means the device is not recommended at all. */
    int score;
} BounceAudioDeviceRecommendation;

/*
 * Rank one device from facts already gathered. Exposed so the policy can be
 * asserted with synthetic labels and vendor IDs on any host.
 *
 * The documented order, from best to worst:
 *   1. analogue / headphone / speaker / USB audio streams;
 *   2. streams whose label names a known audio-silicon vendor (Realtek ALC,
 *      Creative, C-Media);
 *   3. every other real playback stream;
 *   4. HDMI / DisplayPort / S/PDIF streams, which on desktop hosts are usually
 *      claimed by a sound server and are not the device a game player expects;
 *   -1. loopback / virtual / null streams, which produce no audible output.
 *
 * Vendor IDs add a small bonus for known audio silicon; they never demote a
 * device on its own, because an AMD/Intel PCI controller can legitimately
 * carry a Realtek codec.
 */
int bounce_audio_device_score(const char *label, int vendor_id);

/*
 * Scan `proc_root` (normally "/proc/asound") for playback streams and fill
 * `out` with the highest-scoring one. `sysfs_root` (normally
 * "/sys/class/sound") supplies the vendor ID when present; either root may be
 * NULL, in which case that half of the evidence is simply absent.
 *
 * Returns 1 with `out` filled when a candidate exists, 0 when none exists,
 * and -1 for a NULL `out`. It never opens or changes an audio device.
 */
int bounce_audio_device_recommend(const char *proc_root,
                                  const char *sysfs_root,
                                  BounceAudioDeviceRecommendation *out);

#endif /* BOUNCE_NATIVE_APP_AUDIO_DEVICE_RECOMMEND_H */
