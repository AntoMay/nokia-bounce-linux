/*
 * audio_player.c -- STEP 14B-34-D audio integration layer.
 *
 * Layout of the state this file owns:
 *
 *   cached songs   the three ORIGINAL assets, decoded ONCE at create time, so
 *                  neither the producer nor the worker ever touches the disk
 *                  after start-up
 *   slots          a fixed ring of pre-allocated PCM buffers
 *   mutex + cond   one of each, guarding the ring, the stop flag, the counters
 *   worker         one pthread, created at start-up and joined at shutdown
 *
 * pthread appears HERE and nowhere else. Layer B, the RTPL decoder, the
 * renderer, and the portable backend interface do not include a threading
 * header and do not know a thread exists.
 *
 * Every failure path returns or reports. There is no abort(), no exit(), and no
 * assert() on a runtime path; a failed audio layer always leaves the game
 * running with audio off.
 *
 * FIFO DISCIPLINE
 *   The ring is scanned strictly oldest-first, so slot `head` is always the
 *   oldest pending event. Between popping a slot and finishing its device write,
 *   the worker owns that slot exclusively: `count` has already been decremented,
 *   so the producer's next insertion index cannot be the slot in flight. No
 *   borrowed pointer ever crosses the thread boundary.
 */

#include "audio_player.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/*
 * L5 -- pthread errors used to be discarded with (void). A failed lock, wait,
 * signal or join must not be silent: report it once, with the operation, and
 * return the code so the few callers that can still recover do so. Normal runs
 * never print anything, which keeps --check's empty-stderr contract.
 */
static int bounce_audio_player_pthread_check(int rc, const char *operation)
{
    if (rc != 0) {
        (void)fprintf(stderr, "audio player: %s failed (%d)\n", operation, rc);
    }
    return rc;
}

#define BOUNCE_PTHREAD(expr) \
    bounce_audio_player_pthread_check((expr), #expr)

#include "audio_backend_null.h"
#include "audio_synth.h"

#if BOUNCE_AUDIO_HAVE_ALSA
#include "audio_backend_alsa.h"
#endif
#if BOUNCE_AUDIO_HAVE_PULSE
#include "audio_backend_pulse.h"
#endif

/* One ring entry. Its PCM buffer is owned for the player's whole life. */
typedef struct BounceAudioSlot {
    BounceAudioEvent event;
    size_t frames;
    int16_t *pcm;
} BounceAudioSlot;

struct BounceAudioPlayer {
    BounceAudioBackendFormat format;
    BounceSynthConfig synth;
    BounceAudioPlayerShutdown shutdown;
    unsigned int drain_timeout_ms;
    /*
     * H1 -- the UI thread writes volume while the audio worker reads it to
     * apply gain. It is atomic so that cross-thread access is defined by C11;
     * the queue mutex is deliberately not held across render/write and would
     * not exclude this reader anyway.
     */
    _Atomic unsigned int volume;
    /*
     * PipeWire only: 1 when the desktop sink-input slider accepted the game's
     * volume, so the worker must NOT apply software gain a second time. When
     * the mirror fails the old software gain stays in force, which keeps
     * volume 0 a hard mute even if the desktop server is misbehaving.
     */
    _Atomic int pulse_sink_controls_gain;
    BounceAudioPlayerBackend requested;
    /*
     * AUDIO SETTINGS -- owned copies. `resource_root` is needed again on a
     * device switch; `fallback_device` is the CLI/vendor ALSA name used by
     * AUTO only when no desktop server exists. `selected_device` is the raw
     * sink/PCM name from the user's namespaced ID, empty for System Default.
     */
    char resource_root[512];
    char fallback_device[128];
    char selected_device[128];

    BounceAudioBackend backend;
    BounceAudioNullState *null_state; /* owned, NULL unless Null */
#if BOUNCE_AUDIO_HAVE_ALSA
    BounceAudioAlsaState *alsa_state; /* owned, NULL unless ALSA */
#endif
#if BOUNCE_AUDIO_HAVE_PULSE
    BounceAudioPulseState *pulse_state; /* owned, NULL unless PipeWire */
#endif
    char backend_name[16];

    /* Pre-decoded ORIGINAL assets, indexed by bounce_audio_player_index(). */
    BounceRtplSong songs[3];
    BounceSynthPlan plans[3];

    BounceAudioSlot slots[BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY];
    size_t slot_frames;
    unsigned int head;  /* oldest pending entry */
    unsigned int count; /* entries in the ring */

    pthread_mutex_t mutex;
    pthread_cond_t cond;
    int mutex_ready;
    int cond_ready;
    pthread_t worker;
    int thread_started;
    int stop;
    int sink_installed;
    int running;

    /* Counters, all guarded by `mutex`. */
    BounceAudioPlayerStats stats;
};

/* Identity -> cached song index. Mirrors audio_synth's mapping exactly. */
static int bounce_audio_player_index(BounceAudioEvent event)
{
    switch (event) {
    case BOUNCE_AUDIO_EVENT_UP:
        return 0;
    case BOUNCE_AUDIO_EVENT_PICKUP:
        return 1;
    case BOUNCE_AUDIO_EVENT_POP:
        return 2;
    case BOUNCE_AUDIO_EVENT_NONE:
    default:
        break;
    }
    return -1;
}

void bounce_audio_player_default_config(BounceAudioPlayerConfig *out)
{
    if (out == NULL) {
        return;
    }
    out->resource_root = "src/main/resources";
    out->backend = BOUNCE_AUDIO_PLAYER_BACKEND_AUTO;
    out->device_name = NULL;
    out->shutdown = BOUNCE_AUDIO_PLAYER_SHUTDOWN_DISCARD;
    out->drain_timeout_ms = 0u;
}

/* -------------------------------------------------------------------------
 * Backend selection. AUTO prefers the desktop audio server and falls back to
 * ALSA; explicit PIPEWIRE/ALSA/NULL requests are honoured exactly.
 * ------------------------------------------------------------------------- */

static int bounce_audio_player_copy_string(char *dst, size_t capacity,
                                           const char *src)
{
    if (capacity == 0u) {
        return 0;
    }
    dst[0] = '\0';
    if (src == NULL) {
        return 1;
    }
    if (snprintf(dst, capacity, "%s", src) < 0 || strlen(src) >= capacity) {
        return 0;
    }
    return 1;
}

static int bounce_audio_player_open_alsa(BounceAudioPlayer *player,
                                         const char *device_name)
{
#if BOUNCE_AUDIO_HAVE_ALSA
    player->alsa_state =
        (BounceAudioAlsaState *)calloc(1u, sizeof(*player->alsa_state));
    if (player->alsa_state == NULL) {
        return 0;
    }
    if (bounce_audio_backend_alsa_init(&player->backend, player->alsa_state,
                                       device_name)
        != BOUNCE_AUDIO_BACKEND_OK) {
        return 0; /* Teardown owns and frees the state. */
    }
    if (player->backend.open(&player->backend, &player->format, device_name)
        != BOUNCE_AUDIO_BACKEND_OK) {
        return 0; /* Teardown closes and frees. */
    }
    (void)snprintf(player->backend_name, sizeof(player->backend_name), "alsa");
    return 1;
#else
    (void)player;
    (void)device_name;
    return 0;
#endif
}

static int bounce_audio_player_open_pulse(BounceAudioPlayer *player,
                                          const char *device_name)
{
#if BOUNCE_AUDIO_HAVE_PULSE
    player->pulse_state = (BounceAudioPulseState *)calloc(
        1u, sizeof(*player->pulse_state));
    if (player->pulse_state == NULL) {
        return 0;
    }
    if (bounce_audio_backend_pulse_init(&player->backend, player->pulse_state,
                                        device_name)
        != BOUNCE_AUDIO_BACKEND_OK) {
        return 0; /* Teardown owns and frees the state. */
    }
    if (player->backend.open(&player->backend, &player->format, device_name)
        != BOUNCE_AUDIO_BACKEND_OK) {
        return 0; /* Reported, never worked around. */
    }
    {
        const unsigned int volume = atomic_load_explicit(
            &player->volume, memory_order_relaxed);
        const int mirrored = bounce_audio_backend_pulse_set_volume(
            player->pulse_state, volume);
        atomic_store_explicit(&player->pulse_sink_controls_gain,
                              mirrored ? 1 : 0, memory_order_relaxed);
    }
    (void)snprintf(player->backend_name, sizeof(player->backend_name),
                   "pipewire");
    return 1;
#else
    (void)player;
    (void)device_name;
    return 0;
#endif
}

static int bounce_audio_player_open_null(BounceAudioPlayer *player)
{
    player->null_state =
        (BounceAudioNullState *)calloc(1u, sizeof(*player->null_state));
    if (player->null_state == NULL) {
        return 0;
    }
    if (bounce_audio_backend_null_init(&player->backend, player->null_state,
                                       NULL)
        != BOUNCE_AUDIO_BACKEND_OK) {
        return 0; /* Teardown frees the state. */
    }
    if (player->backend.open(&player->backend, &player->format, NULL)
        != BOUNCE_AUDIO_BACKEND_OK) {
        return 0; /* Teardown closes and frees. */
    }
    (void)snprintf(player->backend_name, sizeof(player->backend_name), "null");
    return 1;
}

static int bounce_audio_player_open_backend(BounceAudioPlayer *player)
{
    if (player->requested == BOUNCE_AUDIO_PLAYER_BACKEND_NULL) {
        return bounce_audio_player_open_null(player);
    }

    if (player->requested == BOUNCE_AUDIO_PLAYER_BACKEND_ALSA) {
        return bounce_audio_player_open_alsa(
            player, player->selected_device[0] != '\0'
                        ? player->selected_device
                        : (player->fallback_device[0] != '\0'
                               ? player->fallback_device
                               : NULL));
    }

    if (player->requested == BOUNCE_AUDIO_PLAYER_BACKEND_PIPEWIRE) {
        return bounce_audio_player_open_pulse(
            player, player->selected_device[0] != '\0'
                        ? player->selected_device
                        : NULL);
    }

    /* AUTO: System Default means the desktop server first, ALSA second. */
#if BOUNCE_AUDIO_HAVE_PULSE
    if (bounce_audio_backend_pulse_server_available()
        && bounce_audio_player_open_pulse(player, NULL)) {
        return 1;
    }
#endif
    if (bounce_audio_player_open_alsa(
            player, player->fallback_device[0] != '\0'
                        ? player->fallback_device
                        : NULL)) {
        return 1;
    }
    return 0;
}

/*
 * Close and release the backend exactly once, then disarm the table.
 *
 * The disarm matters: a failed `open` leaves the function pointers populated but
 * the state owned by this player, so a teardown that ran twice would call
 * `close` through a table whose state has already been freed. Clearing the table
 * here makes a second call a no-op instead of a use-after-free.
 */
static void bounce_audio_player_close_backend(BounceAudioPlayer *player)
{
    if (player->backend.state != NULL
        && bounce_audio_backend_is_complete(&player->backend)) {
        player->backend.close(&player->backend);
    }
    memset(&player->backend, 0, sizeof(player->backend));
    player->backend_name[0] = '\0';
    free(player->null_state);
    player->null_state = NULL;
#if BOUNCE_AUDIO_HAVE_ALSA
    free(player->alsa_state);
    player->alsa_state = NULL;
#endif
#if BOUNCE_AUDIO_HAVE_PULSE
    free(player->pulse_state);
    player->pulse_state = NULL;
#endif
}

/* -------------------------------------------------------------------------
 * The producer. O(1): a table lookup, a lock, one struct copy, a signal.
 * ------------------------------------------------------------------------- */

static int bounce_audio_player_enqueue(BounceAudioPlayer *player,
                                       BounceAudioEvent event)
{
    unsigned int insert_at;
    int index;

    if (player == NULL) {
        return 0;
    }
    index = bounce_audio_player_index(event);
    if (index < 0) {
        /*
         * NONE, or an identity this layer does not know. Rejected without
         * queueing, without touching the disk, and without blocking.
         */
        (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
        player->stats.events_rejected++;
        (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
        return 0;
    }

    (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));

    if (player->stop) {
        player->stats.events_rejected++;
        (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
        return 0;
    }

    if (player->count == BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY) {
        /*
         * IMPLEMENTATION POLICY -- DROP-OLDEST, chosen over drop-newest so the
         * most recent gameplay event survives, and over blocking so the gameplay
         * thread is never delayed by a slow device. The original policy is
         * UNKNOWN, so this is declared rather than inferred.
         */
        player->head = (player->head + 1u) % BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY;
        player->count--;
        player->stats.events_dropped++;
    }

    insert_at = (player->head + player->count) % BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY;
    player->slots[insert_at].event = event;
    player->slots[insert_at].frames = 0u;
    player->count++;
    player->stats.events_enqueued++;

    (void)BOUNCE_PTHREAD(pthread_cond_signal(&player->cond));
    (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
    return 1;
}

/* The Layer B sink. Returns immediately; never blocks, never allocates. */
static void bounce_audio_player_sink(void *context, BounceAudioEvent event)
{
    (void)bounce_audio_player_enqueue((BounceAudioPlayer *)context, event);
}

/* -------------------------------------------------------------------------
 * The consumer. Everything that can block lives here.
 * ------------------------------------------------------------------------- */

static void *bounce_audio_player_worker(void *argument)
{
    BounceAudioPlayer *player = (BounceAudioPlayer *)argument;

    for (;;) {
        BounceAudioEvent event;
        unsigned int slot_index;
        size_t frames = 0u;
        int rendered;
        int written = 0;

        /* Claim the oldest entry, if any. */
        (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
        while (!player->stop && player->count == 0u) {
            (void)BOUNCE_PTHREAD(
                pthread_cond_wait(&player->cond, &player->mutex));
        }
        if (player->count == 0u) {
            /* stop == 1 and the queue is empty: the worker is finished. */
            (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
            break;
        }
        event = player->slots[player->head].event;
        slot_index = player->head;
        player->head = (player->head + 1u) % BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY;
        player->count--;
        (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));

        /*
         * From here the slot is exclusively ours: `count` was decremented, so
         * the producer cannot choose this index. Render and write with the
         * mutex released, so a slow device never delays the gameplay thread.
         */
        {
            BounceAudioSlot *slot = &player->slots[slot_index];
            int index = bounce_audio_player_index(event);

            rendered = (index >= 0)
                    && (bounce_synth_render_pcm(&player->songs[index],
                                                &player->synth,
                                                &player->plans[index], slot->pcm,
                                                player->slot_frames, &frames)
                        == BOUNCE_SYNTH_OK);
            if (rendered) {
                /*
                 * BL-004 -- apply the volume gain.
                 *
                 * The reference mod applies volume at playback time via
                 * VolumeControl.setLevel() (BounceCanvas.java:667-669).
                 * The native backend has no gain control, so the gain is
                 * applied here, after rendering and before writing.
                 *
                 * The gain factor is volume/100, so:
                 *   volume 0   -> all samples become 0 (silence)
                 *   volume 100 -> samples unchanged (full gain)
                 *   volume 50  -> samples halved
                 *
                 * The multiplication is done in double precision to avoid
                 * integer overflow, then clamped to int16_t range. The
                 * volume is read here, after dequeuing, so a change takes
                 * effect on the next rendered sound. H1: the read is an
                 * atomic load because the UI thread writes this field
                 * concurrently; relaxed is enough for a single scalar
                 * whose next render is the only observation point.
                 *
                 * The PipeWire path is the one exception: when the desktop
                 * sink-input slider accepted the same value, the mixer is
                 * already the gain stage and applying it here too would
                 * attenuate twice. If that mirror failed, the flag stays 0
                 * and this software gain remains the only gain, including
                 * the hard mute at volume 0.
                 */
                {
                    const unsigned int volume = atomic_load_explicit(
                        &player->volume, memory_order_relaxed);
                    if (volume < BOUNCE_AUDIO_VOLUME_MAX
                        && !atomic_load_explicit(
                            &player->pulse_sink_controls_gain,
                            memory_order_relaxed)) {
                        const double gain
                            = (double)volume
                              / (double)BOUNCE_AUDIO_VOLUME_MAX;
                        size_t i;
                        for (i = 0u; i < frames; i++) {
                            double scaled = (double)slot->pcm[i] * gain;
                            if (scaled > 32767.0) {
                                scaled = 32767.0;
                            } else if (scaled < -32768.0) {
                                scaled = -32768.0;
                            }
                            slot->pcm[i] = (int16_t)scaled;
                        }
                    }
                }
                written = (player->backend.write_pcm(&player->backend, slot->pcm,
                                                     frames)
                           == BOUNCE_AUDIO_BACKEND_OK);
            }
        }

        (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
        if (!rendered) {
            player->stats.render_errors++;
        } else if (!written) {
            player->stats.backend_errors++;
        } else {
            player->stats.events_played++;
            player->stats.frames_played += (unsigned long long)frames;
        }
        player->slots[slot_index].frames = frames;
        /* Wake a draining destroyer that is waiting for the ring to empty. */
        (void)BOUNCE_PTHREAD(pthread_cond_broadcast(&player->cond));
        (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
    }
    return NULL;
}

/* -------------------------------------------------------------------------
 * Lifecycle
 * ------------------------------------------------------------------------- */

BounceAudioPlayer *bounce_audio_player_create(
    const BounceAudioPlayerConfig *config)
{
    BounceAudioPlayerConfig defaults;
    BounceAudioPlayer *player;
    size_t max_plan_frames = 0u;
    unsigned int i;
    int index;

    if (config == NULL) {
        bounce_audio_player_default_config(&defaults);
        config = &defaults;
    }
    if (config->resource_root == NULL) {
        return NULL;
    }

    player = (BounceAudioPlayer *)calloc(1u, sizeof(*player));
    if (player == NULL) {
        return NULL;
    }

    player->requested = config->backend;
    if (!bounce_audio_player_copy_string(player->resource_root,
                                         sizeof player->resource_root,
                                         config->resource_root)
        || !bounce_audio_player_copy_string(player->fallback_device,
                                            sizeof player->fallback_device,
                                            config->device_name)) {
        free(player);
        return NULL;
    }
    player->shutdown = config->shutdown;
    player->drain_timeout_ms = config->drain_timeout_ms;
    player->volume = BOUNCE_AUDIO_VOLUME_DEFAULT;
    bounce_synth_default_config(&player->synth);
    bounce_audio_backend_default_format(&player->format);

    /* The backend format must be the one the renderer already produces. */
    if (player->format.sample_rate_hz != player->synth.sample_rate
        || player->format.channels != (unsigned int)player->synth.channels) {
        free(player);
        return NULL;
    }

    if (BOUNCE_PTHREAD(pthread_mutex_init(&player->mutex, NULL)) != 0) {
        free(player);
        return NULL;
    }
    player->mutex_ready = 1;
    if (BOUNCE_PTHREAD(pthread_cond_init(&player->cond, NULL)) != 0) {
        (void)BOUNCE_PTHREAD(pthread_mutex_destroy(&player->mutex));
        free(player);
        return NULL;
    }
    player->cond_ready = 1;

    /*
     * Pre-decode the three ORIGINAL assets ONCE. After this no thread touches
     * the filesystem, so there is no disk latency anywhere in the audio path.
     */
    for (index = 0; index < 3; index++) {
        BounceAudioEvent event = (index == 0)   ? BOUNCE_AUDIO_EVENT_UP
                                 : (index == 1) ? BOUNCE_AUDIO_EVENT_PICKUP
                                                : BOUNCE_AUDIO_EVENT_POP;

        if (bounce_synth_prepare(event, player->resource_root, &player->synth,
                                 &player->songs[index], &player->plans[index])
            != BOUNCE_SYNTH_OK) {
            goto fail;
        }
        if (player->plans[index].total_frames > max_plan_frames) {
            max_plan_frames = player->plans[index].total_frames;
        }
    }

    /* Derive the slot size from the data, with declared headroom. */
    player->slot_frames = max_plan_frames
                        + (max_plan_frames * BOUNCE_AUDIO_PLAYER_HEADROOM_PERCENT
                           / 100u);
    if (player->slot_frames == 0u) {
        goto fail;
    }

    for (i = 0u; i < BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY; i++) {
        player->slots[i].pcm =
            (int16_t *)calloc(player->slot_frames, sizeof(int16_t));
        if (player->slots[i].pcm == NULL) {
            goto fail;
        }
    }

    if (!bounce_audio_player_open_backend(player)) {
        /* No usable device. A NORMAL outcome: the game runs without audio
         * rather than falling back to a fake backend. */
        goto fail;
    }

    if (BOUNCE_PTHREAD(pthread_create(&player->worker, NULL,
                                      bounce_audio_player_worker,
                                      player)) != 0) {
        goto fail;
    }
    player->thread_started = 1;

    (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
    player->stats.accepting = 1;
    (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
    player->running = 1;
    return player;

fail:
    bounce_audio_player_close_backend(player);
    for (i = 0u; i < BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY; i++) {
        free(player->slots[i].pcm);
        player->slots[i].pcm = NULL;
    }
    if (player->cond_ready) {
        (void)BOUNCE_PTHREAD(pthread_cond_destroy(&player->cond));
    }
    if (player->mutex_ready) {
        (void)BOUNCE_PTHREAD(pthread_mutex_destroy(&player->mutex));
    }
    free(player);
    return NULL;
}

int bounce_audio_player_attach_sink(BounceAudioPlayer *player)
{
    if (player == NULL) {
        return 0;
    }
    if (bounce_audio_event_set_sink(bounce_audio_player_sink, player) != 0) {
        return 0;
    }
    player->sink_installed = 1;
    return 1;
}

int bounce_audio_player_detach_sink(BounceAudioPlayer *player)
{
    if (player == NULL || !player->sink_installed) {
        return 1;
    }
    /*
     * H3 -- the seam has one global consumer. If another owner installed its
     * own (sink, context) pair after this player attached, clearing it here
     * would silence gameplay for that owner. Drop only our own claim; anyone
     * else's sink stays installed.
     */
    if (bounce_audio_event_sink_is(bounce_audio_player_sink, player)) {
        (void)bounce_audio_event_set_sink(NULL, NULL);
    }
    player->sink_installed = 0;
    return 1;
}

int bounce_audio_player_is_running(const BounceAudioPlayer *player)
{
    return (player != NULL && player->running) ? 1 : 0;
}

const char *bounce_audio_player_backend_name(const BounceAudioPlayer *player)
{
    if (player == NULL) {
        return "none";
    }
    return player->backend_name;
}

int bounce_audio_player_stats(BounceAudioPlayer *player,
                              BounceAudioPlayerStats *out)
{
    if (player == NULL || out == NULL) {
        return 0;
    }
    (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
    *out = player->stats;
    (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
    return 1;
}

int bounce_audio_player_set_volume(BounceAudioPlayer *player,
                                   unsigned int volume)
{
    if (player == NULL) {
        return -1;
    }
    /* Clamp, never wrap: a user-facing control must not produce an
     * out-of-range value by arithmetic. */
    if (volume > BOUNCE_AUDIO_VOLUME_MAX) {
        volume = BOUNCE_AUDIO_VOLUME_MAX;
    }
    /* H1 -- pairs with the worker's relaxed load; no queue lock is needed. */
    atomic_store_explicit(&player->volume, volume, memory_order_relaxed);
#if BOUNCE_AUDIO_HAVE_PULSE
    if (player->pulse_state != NULL
        && strcmp(player->backend_name, "pipewire") == 0) {
        const int mirrored = bounce_audio_backend_pulse_set_volume(
            player->pulse_state, volume);
        atomic_store_explicit(&player->pulse_sink_controls_gain,
                              mirrored ? 1 : 0, memory_order_relaxed);
    }
#endif
    return 0;
}

unsigned int bounce_audio_player_get_volume(const BounceAudioPlayer *player)
{
    if (player == NULL) {
        return BOUNCE_AUDIO_VOLUME_DEFAULT;
    }
    return atomic_load_explicit(&player->volume, memory_order_relaxed);
}

const char *bounce_audio_player_effective_backend(
    const BounceAudioPlayer *player)
{
    return bounce_audio_player_backend_name(player);
}

int bounce_audio_player_set_output_device(BounceAudioPlayer *player,
                                          BounceAudioPlayerBackend backend,
                                          const char *raw)
{
    unsigned int i;

    if (player == NULL) {
        return -1;
    }
    if (!bounce_audio_player_copy_string(player->selected_device,
                                         sizeof player->selected_device, raw)) {
        return 0;
    }
    player->requested = backend;

    /* 1. Stop accepting and abandon queued work. A device change is a new
     *    session: sounds queued for the old sink are not replayed on a new one. */
    (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
    player->stop = 1;
    player->stats.accepting = 0;
    for (i = 0u; i < BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY; ++i) {
        if (i < player->count) {
            player->stats.discarded_on_shutdown++;
        }
    }
    player->count = 0u;
    (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));

    /* 2. Wake and join. The worker may be inside write_pcm() with the queue
     *    mutex released; joining is the ONLY safe way to know it has finished. */
    (void)BOUNCE_PTHREAD(pthread_cond_broadcast(&player->cond));
    if (player->thread_started) {
        (void)BOUNCE_PTHREAD(pthread_join(player->worker, NULL));
        player->thread_started = 0;
    }

    /* 3. The device is idle: close it and clear the gain mirror. */
    bounce_audio_player_close_backend(player);
    atomic_store_explicit(&player->pulse_sink_controls_gain, 0,
                          memory_order_relaxed);

    /* 4. Open the requested device, then start a fresh worker. A failed open
     *    leaves the game running without audio; the caller can retry with AUTO. */
    if (!bounce_audio_player_open_backend(player)) {
        player->running = 0;
        return 0;
    }
    if (BOUNCE_PTHREAD(pthread_create(&player->worker, NULL,
                                      bounce_audio_player_worker,
                                      player)) != 0) {
        bounce_audio_player_close_backend(player);
        player->running = 0;
        return 0;
    }
    player->thread_started = 1;
    (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
    player->stop = 0;
    player->stats.accepting = 1;
    (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
    player->running = 1;
    return 1;
}

int bounce_audio_player_null_peak(const BounceAudioPlayer *player,
                                  unsigned int *out_peak,
                                  unsigned int *out_last_peak)
{
    if (out_peak != NULL) {
        *out_peak = 0u;
    }
    if (out_last_peak != NULL) {
        *out_last_peak = 0u;
    }
    if (player == NULL || player->null_state == NULL) {
        return -1;
    }
    /*
     * ATOMIC LOADS, because the audio worker is writing these fields right now.
     *
     * player->mutex IS NOT TAKEN, and deliberately: the worker releases it across
     * render and write, so locking it here would not exclude the writer at all --
     * the lock protects the queue, not the backend's state. An earlier version of
     * this function relied on "a 32-bit read cannot tear" instead, which is true on
     * every target this project builds for and is still a data race by C11. The
     * fields are _Atomic now, so relaxed loads are well-defined and lock-free; see
     * the note in audio_backend_null.h.
     *
     * Relaxed is the right strength for a measurement read: there is no other
     * memory being published or consumed, and a caller that needs the value to
     * correspond to a completed write establishes that itself by having observed
     * the rendered event count first (as the tests do via wait_for_played()).
     */
    if (out_peak != NULL) {
        *out_peak = atomic_load_explicit(&player->null_state->peak_sample,
                                         memory_order_relaxed);
    }
    if (out_last_peak != NULL) {
        *out_last_peak = atomic_load_explicit(&player->null_state->last_write_peak,
                                              memory_order_relaxed);
    }
    return 0;
}

int bounce_audio_player_null_reset_peak(BounceAudioPlayer *player)
{
    if (player == NULL || player->null_state == NULL) {
        return -1;
    }
    /*
     * THE COUNTERS ONLY -- NOT bounce_audio_backend_null_reset().
     *
     * That was the first version, and it was wrong in a way that made the CALLER
     * look broken rather than the callee: the backend reset sets `open = 0`, so the
     * very next write from the audio worker was refused with "write before open"
     * and the peak stayed at zero for the rest of the process. A function documented
     * as "only forgets what has been measured" must not stop the device from being
     * measured.
     *
     * The stores are atomic and relaxed, matching every other access to these two
     * fields, so this is well defined against a worker that is mid-write.
     */
    atomic_store_explicit(&player->null_state->peak_sample, 0u,
                          memory_order_relaxed);
    atomic_store_explicit(&player->null_state->last_write_peak, 0u,
                          memory_order_relaxed);
    return 0;
}

/* Absolute deadline `timeout_ms` from now, for the drain wait.
 * L5/M2 -- a failed clock read must not leave an uninitialised deadline: the
 * caller turns that into a DISCARD instead of waiting on garbage. */
static int bounce_audio_player_deadline(struct timespec *when,
                                        unsigned int timeout_ms)
{
    struct timespec now;

    if (clock_gettime(CLOCK_REALTIME, &now) != 0) {
        return -1;
    }
    when->tv_sec = now.tv_sec + (time_t)(timeout_ms / 1000u);
    when->tv_nsec = now.tv_nsec
                  + (long)((timeout_ms % 1000u) * 1000000u);
    if (when->tv_nsec >= 1000000000L) {
        when->tv_sec += 1;
        when->tv_nsec -= 1000000000L;
    }
    return 0;
}

void bounce_audio_player_destroy_with_stats(BounceAudioPlayer *player,
                                            BounceAudioPlayerStats *out)
{
    unsigned int i;
    /* M2 -- DRAIN+0 is DISCARD. Zero is "do not wait", never "wait forever". */
    int wait_for_drain
        = player != NULL
          && player->shutdown == BOUNCE_AUDIO_PLAYER_SHUTDOWN_DRAIN
          && player->drain_timeout_ms > 0u;

    if (player == NULL) {
        return;
    }

    /* 1. Stop accepting events before anything else. */
    (void)bounce_audio_player_detach_sink(player);

    (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
    player->stop = 1;
    player->stats.accepting = 0;

    if (!wait_for_drain) {
        /* DISCARD (and DRAIN with a zero timeout): abandon queued audio so
         * shutdown never waits for sounds nobody asked to keep. */
        for (i = 0u; i < BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY; i++) {
            if (i < player->count) {
                player->stats.discarded_on_shutdown++;
            }
        }
        player->count = 0u;
    } else {
        /* DRAIN: let the worker finish what is queued, up to the declared
         * timeout, so shutdown cannot hang on a stuck device. */
        struct timespec deadline;

        if (bounce_audio_player_deadline(
                &deadline, player->drain_timeout_ms) != 0) {
            wait_for_drain = 0; /* no trustworthy deadline: discard instead */
        }
        while (wait_for_drain && player->count > 0u) {
            if (BOUNCE_PTHREAD(pthread_cond_timedwait(
                    &player->cond, &player->mutex, &deadline)) != 0) {
                break; /* Timed out: stop waiting, then discard. */
            }
        }
        if (!wait_for_drain || player->count > 0u) {
            for (i = 0u; i < player->count; i++) {
                player->stats.discarded_on_shutdown++;
            }
            player->count = 0u;
        }
    }
    (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));

    /* 2. Wake the worker. It exits once the ring is empty. */
    (void)BOUNCE_PTHREAD(pthread_cond_broadcast(&player->cond));

    /* 3. Join, so any in-flight device write finishes before the backend closes.
     *    This ordering is exactly what makes the close safe. */
    if (player->thread_started) {
        (void)BOUNCE_PTHREAD(pthread_join(player->worker, NULL));
    }

    /*
     * 4. M2 -- the worker has handed everything to the backend, but ALSA still
     * holds PCM in its own buffer. close() drops that buffer, so a DRAIN that
     * never calls drain() loses the sound in flight. Do it here, after the join
     * and before close. DISCARD deliberately skips it: a discarded sound must
     * not be flushed out of the device afterwards.
     */
    if (wait_for_drain
        && player->backend.state != NULL
        && bounce_audio_backend_is_complete(&player->backend)) {
        (void)BOUNCE_PTHREAD(pthread_mutex_lock(&player->mutex));
        player->stats.drains_called++;
        if (player->backend.drain(&player->backend)
            != BOUNCE_AUDIO_BACKEND_OK) {
            player->stats.drain_errors++;
        }
        (void)BOUNCE_PTHREAD(pthread_mutex_unlock(&player->mutex));
    }

    /* 5. The backend is now guaranteed idle. */
    bounce_audio_player_close_backend(player);
    player->running = 0;

    for (i = 0u; i < BOUNCE_AUDIO_PLAYER_QUEUE_CAPACITY; i++) {
        free(player->slots[i].pcm);
        player->slots[i].pcm = NULL;
    }
    if (out != NULL) {
        *out = player->stats;
    }
    if (player->cond_ready) {
        (void)BOUNCE_PTHREAD(pthread_cond_destroy(&player->cond));
    }
    if (player->mutex_ready) {
        (void)BOUNCE_PTHREAD(pthread_mutex_destroy(&player->mutex));
    }
    free(player);
}

void bounce_audio_player_destroy(BounceAudioPlayer *player)
{
    bounce_audio_player_destroy_with_stats(player, NULL);
}
