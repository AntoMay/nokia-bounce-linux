/*
 * audio_player.h -- STEP 14B-34-D audio integration layer (Target B).
 *
 * WHAT THIS FILE IS
 *   The seam that finally connects Layer B to the portable backend:
 *
 *       gameplay --emit--> Layer B sink --(enqueue)--> bounded FIFO
 *                    --> dedicated audio thread --(render, write)--> backend
 *
 *   It exists for one overriding reason: a real audio device can block, so
 *   nothing that might block may run on the gameplay thread. The sink therefore
 *   does only O(1) work -- validate an identity, copy a small descriptor, signal
 *   a condition variable -- and every decode, render, and device write happens
 *   on the audio thread.
 *
 * WHAT IT IS NOT
 *   It is not a renderer, a decoder, a scheduler, or a mixer.
 *
 *     It does not decide what a sound should be. That is Layer B's identity and
 *       Layer A's / the renderer's job, and neither file is touched.
 *     It does not parse RTPL, choose a waveform, derive a frequency, size a
 *       rest, or shape an envelope. It calls the STEP 14B-34-B renderer
 *       unchanged.
 *     It is not a mixer. Overlapping plays are played sequentially, which is an
 *       IMPLEMENTATION POLICY, not a recovered behaviour.
 *     It is not a queue of unlimited growth. The FIFO is bounded, pre-allocated
 *       once, and freed at shutdown.
 *
 * THREADING
 *   One producer (the gameplay thread, through the Layer B sink) and one
 *   consumer (the audio thread). A single mutex guards the FIFO, the stop flag,
 *   and the counters. A single condition variable signals the consumer.
 *
 *   The mutex is held only for pointer and counter work. The blocking backend
 *   write is deliberately performed with the mutex RELEASED, so a slow device
 *   cannot stall the producer. Shutdown therefore joins the thread before the
 *   backend is closed, which is what makes the close safe.
 *
 * PCM OWNERSHIP
 *   Every queued slot owns a pre-allocated PCM buffer that was allocated once,
 *   at create time, and freed once, at destroy time. No buffer ever crosses a
 *   thread boundary as a borrowed pointer: the producer stores only an event
 *   identity, and the audio thread fills and writes the slot's own buffer. No
 *   caller's stack buffer is retained, so there is no dangling pointer and no
 *   use-after-free.
 *
 * EVIDENCE
 *   The waveform, the hardware timbre, and the Natural rest magnitude remain
 *   UNKNOWN / EVIDENCE EXHAUSTED. The queue capacity, the drop policy, the drain
 *   policy, and the pre-decode cache are IMPLEMENTATION POLICY chosen for this
 *   layer, and are labelled as such at their definitions.
 */

#ifndef BOUNCE_NATIVE_APP_AUDIO_PLAYER_H
#define BOUNCE_NATIVE_APP_AUDIO_PLAYER_H

#include <stddef.h>
#include <stdio.h>

#include "audio_backend.h"
#include "audio_event.h"

/*
 * Whether this translation unit may reference the ALSA backend.
 *
 * The default is 0, so a plain compile of this module is portable to a host with
 * no audio library at all. The game build defines it to 1 when pkg-config finds
 * ALSA, which is the only place the dependency is wanted. With it at 0, the
 * AUTO and ALSA backend choices both resolve to "unavailable" and audio is
 * simply off, which is a correct outcome rather than a build failure.
 */
#ifndef BOUNCE_AUDIO_HAVE_ALSA
#define BOUNCE_AUDIO_HAVE_ALSA 0
#endif

/*
 * Owner-authorized PipeWire path. It speaks to PipeWire's PulseAudio-compatible
 * server through libpulse-simple, so the game lands in the SAME default sink as
 * other desktop applications (and is visible to the sink monitor that SoundPush
 * records). Like ALSA it is optional: at 0 the backend is simply unavailable.
 */
#ifndef BOUNCE_AUDIO_HAVE_PULSE
#define BOUNCE_AUDIO_HAVE_PULSE 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Which backend to use.
 *
 * AUTO is the runtime default. It prefers a reachable desktop audio server
 * (PipeWire through its PulseAudio-compatible socket) and falls back to ALSA
 * only when that server is unavailable or refuses the stream. This is a real
 * backend fallback, not a silent downgrade to Null: when both fail the player
 * reports unavailable and the caller installs no sink. NULL is available only
 * when asked for by name, for tests, headless hosts and debugging. PIPEWIRE and
 * ALSA are explicit choices: an explicitly chosen device is never replaced by a
 * different backend.
 */
typedef enum BounceAudioPlayerBackend {
    BOUNCE_AUDIO_PLAYER_BACKEND_AUTO = 0,     /* desktop server, then ALSA */
    BOUNCE_AUDIO_PLAYER_BACKEND_NULL = 1,     /* explicit, for tests/headless */
    BOUNCE_AUDIO_PLAYER_BACKEND_ALSA = 2,     /* force ALSA, never fall back */
    BOUNCE_AUDIO_PLAYER_BACKEND_PIPEWIRE = 3  /* force desktop sink, no fallback */
} BounceAudioPlayerBackend;

/*
 * IMPLEMENTATION POLICY -- the layer's own tuning, not a recovered value.
 *
 * QUEUE_CAPACITY: how many pending events may exist at once. A tick is 40 ms and
 * a rendered sound is 300-750 ms, so the audio thread consumes roughly one
 * sound per 19 ticks; sustained rapid triggering therefore WILL fill the queue
 * and will drop, which is correct and bounded rather than growing without limit.
 * Eight covers one full burst of a single tick's footprint walk.
 *
 * NO FRAME CONSTANT IS HARDCODED: the per-slot buffer size is derived at create
 * time from the largest planned song plus 25% headroom, so memory tracks the
 * data instead of a guessed constant.
 */
#define BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY 8u
#define BOUNCE_AUDIO_PLAYER_HEADROOM_PERCENT 25u

/*
 * Shutdown policy. The original behaviour is UNKNOWN, so this is declared
 * rather than inferred.
 *
 * DISCARD (the default) drops anything still queued at shutdown, so the game
 * never waits. DRAIN waits up to `drain_timeout_ms` for the worker to finish
 * what is already queued, so a sound in flight is allowed to finish. DRAIN
 * with a zero timeout is DISCARD: zero means "do not wait", not "wait forever".
 */
typedef enum BounceAudioPlayerShutdown {
    BOUNCE_AUDIO_PLAYER_SHUTDOWN_DISCARD = 0,
    BOUNCE_AUDIO_PLAYER_SHUTDOWN_DRAIN = 1
} BounceAudioPlayerShutdown;

typedef struct BounceAudioPlayerConfig {
    /* Filesystem root holding sounds/up.ott, pickup.ott, pop.ott. */
    const char *resource_root;
    BounceAudioPlayerBackend backend;
    /* NULL means the backend's own default, which is ALSA "default". */
    const char *device_name;
    BounceAudioPlayerShutdown shutdown;
    /* Only consulted for DRAIN. 0 means DISCARD behaviour (do not wait). */
    unsigned int drain_timeout_ms;
} BounceAudioPlayerConfig;

typedef struct BounceAudioPlayerStats {
    /* Identities the sink accepted and queued. */
    unsigned long long events_enqueued;
    /* NONE, an unknown identity, or an event with no asset: rejected, not queued. */
    unsigned long long events_rejected;
    /* Events discarded because the FIFO was full (drop-oldest policy). */
    unsigned long long events_dropped;
    /* Events the audio thread rendered and handed to the backend. */
    unsigned long long events_played;
    unsigned long long frames_played;
    /* Every failure the backend or the renderer reported. */
    unsigned long long render_errors;
    unsigned long long backend_errors;
    /* Events still queued when the worker stopped. */
    unsigned long long discarded_on_shutdown;
    /*
     * M2 -- the backend flush at teardown. Only DRAIN with a non-zero timeout
     * calls backend.drain(), so these are 0 for DISCARD and for DRAIN+0.
     */
    unsigned long long drains_called;
    unsigned long long drain_errors;
    /* 0 while work may be queued, 1 once the player is shutting down. */
    int accepting;
} BounceAudioPlayerStats;

/*
 * BL-004 -- VOLUME CONTROL.
 *
 * The reference mod (BounceUI.java:90) exposes a volume value 0-100 with a
 * default of 100, applied at playback time via VolumeControl.setLevel()
 * (BounceCanvas.java:667-669). The native system has no volume control; this
 * type and the accompanying API add one.
 *
 * THE VALUE IS AN INTEGER PERCENTAGE, 0..100 INCLUSIVE. It is stored as
 * unsigned because the range is bounded and a negative value is meaningless;
 * the setter clamps rather than wrapping, so a caller can never produce an
 * out-of-range value by arithmetic.
 *
 * DEFAULT IS 100, matching the reference mod's mVolume = 100. A fresh player
 * therefore behaves exactly as it did before this feature existed: full gain.
 *
 * THREAD SAFETY: the volume is read by the audio worker thread at render time
 * and written by the gameplay thread through the setter. A single unsigned
 * int write is atomic on every supported platform, and the value is only
 * ever read as a whole, so no lock is needed for the volume itself. The
 * worker reads it after dequeuing an event, so a volume change takes effect
 * on the next rendered sound, which is the same "applies to already-playing
 * audio" semantics the reference mod has.
 */
#define BOUNCE_AUDIO_VOLUME_MIN 0u
#define BOUNCE_AUDIO_VOLUME_MAX 100u
#define BOUNCE_AUDIO_VOLUME_DEFAULT 100u

typedef struct BounceAudioPlayer BounceAudioPlayer;

/* Fill `out` with the documented defaults: AUTO backend, DISCARD shutdown. */
void bounce_audio_player_default_config(BounceAudioPlayerConfig *out);

/*
 * Create the player, pre-decode the three ORIGINAL assets, open the backend, and
 * start the audio thread.
 *
 * Returns NULL on any failure -- a missing asset, a decode error, an unopenable
 * backend, a thread that could not be started. It never aborts, never exits,
 * and never reports success while being unusable. On failure it cleans up
 * everything it had already built, so the caller needs no partial teardown.
 *
 * A NULL result is NORMAL on a host with no audio device, and the correct
 * response is to carry on without audio.
 */
BounceAudioPlayer *bounce_audio_player_create(
    const BounceAudioPlayerConfig *config);

/*
 * Install this player's sink as Layer B's consumer and remove it again on
 * destroy. Safe to call when no sink was installed.
 */
int bounce_audio_player_attach_sink(BounceAudioPlayer *player);
int bounce_audio_player_detach_sink(BounceAudioPlayer *player);

/* Non-zero once the player is running and accepting events. */
int bounce_audio_player_is_running(const BounceAudioPlayer *player);

/* The backend actually in use, e.g. "alsa" or "null". Never NULL. */
const char *bounce_audio_player_backend_name(const BounceAudioPlayer *player);

/* Copy the current counters under the lock. Safe with NULL. */
int bounce_audio_player_stats(BounceAudioPlayer *player,
                              BounceAudioPlayerStats *out);

/*
 * BL-004 -- set the volume, 0..100 inclusive.
 *
 * Values outside the range are CLAMPED, not rejected: a caller that passes
 * -1 or 255 gets 0 or 100 respectively, which is the safe direction for a
 * user-facing control. The value takes effect on the next rendered sound,
 * so a change applies to audio that is already queued or playing.
 *
 * H1 -- safe to call while the audio worker is rendering: the value is held
 * in an atomic and read with a relaxed load at the gain point. No queue lock
 * is taken, so a slow device never blocks the caller.
 *
 * Returns 0 on success, -1 for a NULL player.
 */
int bounce_audio_player_set_volume(BounceAudioPlayer *player,
                                   unsigned int volume);

/*
 * BL-004 -- read the current volume, 0..100 inclusive.
 *
 * Returns BOUNCE_AUDIO_VOLUME_DEFAULT for a NULL player, so a caller with no
 * player attached behaves as "full volume" and the pre-existing path is
 * preserved.
 */
unsigned int bounce_audio_player_get_volume(const BounceAudioPlayer *player);

/*
 * AUDIO SETTINGS -- switch the output device at runtime.
 *
 * `backend` is the namespace of `raw`:
 *   AUTO     -- `raw` is ignored; the desktop server is preferred, then ALSA;
 *   PIPEWIRE -- `raw` is a Pulse sink name, or NULL/"" for the default sink;
 *   ALSA     -- `raw` is an ALSA PCM name, or NULL/"" for ALSA's default;
 *   NULL     -- `raw` is ignored (test/headless path).
 *
 * The caller parses the namespaced ID from audio_device_enum.h; this layer
 * deliberately has no dependency on the enumerator so its existing check
 * binaries keep linking only the audio modules they already use.
 *
 * SAFETY: this stops accepting events, discards what is still queued, joins the
 * worker, closes the old backend, opens the new one, reapplies the current
 * volume and starts a fresh worker. No backend call is ever made while the
 * worker can still write to it. The sink stays installed; events arriving during
 * the swap are rejected rather than written to a closed device.
 *
 * Returns 1 on success, 0 if the requested device could not be opened (the
 * player is then left with NO audio backend and no worker), -1 for a NULL
 * player. A caller should immediately retry with AUTO to get System Default,
 * which preserves the user's stored preference for a later restart.
 */
int bounce_audio_player_set_output_device(BounceAudioPlayer *player,
                                          BounceAudioPlayerBackend backend,
                                          const char *raw);

/*
 * AUDIO SETTINGS -- the effective backend after the last open. "auto" here
 * means the System Default route (the desktop server, or ALSA if unavailable).
 * The same string as backend_name(); it exists so settings code need not reach
 * into the player's private fields.
 */
const char *bounce_audio_player_effective_backend(
    const BounceAudioPlayer *player);

/*
 * BL-004 PARITY FIX -- read the loudest |sample| that actually reached the output
 * boundary, as reported by the Null backend.
 *
 * `out_peak` receives the maximum over every write so far and `out_last_peak` the
 * maximum of the most recent single write. Either pointer may be NULL.
 *
 * THIS IS THE ONLY WAY TO SEE THE GAIN. audio_player.c applies volume to the
 * rendered block immediately before write_pcm() and then hands the buffer away, so
 * without this the volume setting's whole runtime effect was unobservable in a
 * headless test: on the Null backend, "volume 0 is silent" and "nothing was
 * rendered at all" produced identical evidence. It exists so the setting can be
 * checked against rendered output rather than against the value in the struct.
 *
 * IT REPORTS THE NULL BACKEND ONLY, AND SAYS SO. A player built on ALSA has no peak
 * to report; returning a real number for it would invent a measurement that was
 * never taken. Those calls write 0 and return 0, and a test must have no
 * backend-independent meaning to rely on.
 *
 * SAFE TO CALL WHILE THE AUDIO WORKER IS RUNNING. The peak fields are _Atomic and are
 * read with relaxed loads, so this never blocks the worker and never blocks the
 * caller on player->mutex -- which would not have helped anyway, because the worker
 * releases that lock across render and write. A returned peak is a real value that
 * was actually observed; it may predate the call, and a caller needing a figure for
 * a specific sound should have counted that sound's playback first.
 *
 * Returns 0 on success, -1 for a NULL player or a non-Null backend. Both out-params
 * are written to 0 before anything can fail, so a caller never reads a stale peak.
 */
int bounce_audio_player_null_peak(const BounceAudioPlayer *player,
                                  unsigned int *out_peak,
                                  unsigned int *out_last_peak);

/*
 * BL-004 -- zero both peak counters on a Null-backend player.
 *
 * EXISTS SO A MEASUREMENT IS ABOUT ONE CASE. bounce_audio_player_null_peak()
 * reports the maximum since the last reset, so without this a second measurement in
 * the same process inherits the first one's peak and the second number is silently
 * wrong -- it looks like a plausible measurement and is not one.
 *
 * It is atomic and relaxed, like every other access to those fields, so it is safe to
 * call while the worker runs; see the note on peak_sample in audio_backend_null.h.
 * It does not stop the player, drain the queue, or otherwise change what will be
 * played -- it only forgets what has been measured. Returns 0 on success and -1 for
 * a NULL player or a non-Null backend.
 */
int bounce_audio_player_null_reset_peak(BounceAudioPlayer *player);

/*
 * Stop accepting, wake the worker, join it, flush the backend for DRAIN, close
 * it, and free everything. After this returns the player pointer is invalid.
 *
 * Idempotence: a second call with the same pointer is not supported, so callers
 * must call it exactly once. It performs no blocking device operation of its own
 * beyond the declared drain timeout; for DRAIN the backend's own drain() runs
 * after the worker has been joined and before close().
 */
void bounce_audio_player_destroy(BounceAudioPlayer *player);

/*
 * M2 -- the same teardown with a FINAL stats snapshot. `destroy()` is this
 * function with a NULL out-parameter. The snapshot is taken after the join and
 * the drain but before the player is freed, so discarded_on_shutdown and the
 * drain counters stay observable; an ordinary stats() call before destroy()
 * cannot see numbers that are produced by the destroy itself.
 */
void bounce_audio_player_destroy_with_stats(BounceAudioPlayer *player,
                                            BounceAudioPlayerStats *out);

#ifdef __cplusplus
}
#endif

#endif /* BOUNCE_NATIVE_APP_AUDIO_PLAYER_H */
