#include "audio_device_enum.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef BOUNCE_AUDIO_HAVE_ALSA
#define BOUNCE_AUDIO_HAVE_ALSA 0
#endif
#ifndef BOUNCE_AUDIO_HAVE_PULSE
#define BOUNCE_AUDIO_HAVE_PULSE 0
#endif

#if BOUNCE_AUDIO_HAVE_PULSE
#include <pulse/pulseaudio.h>
#endif
#if BOUNCE_AUDIO_HAVE_ALSA
#include <alsa/asoundlib.h>
#endif

/* A fixed bound: a sick server must not stall the Settings frame loop. */
#define BOUNCE_AUDIO_ENUM_WAIT_MS 3000L

static void bounce_audio_enum_copy(char *dst, size_t capacity, const char *src)
{
    if (capacity == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    (void)snprintf(dst, capacity, "%s", src);
}

#if BOUNCE_AUDIO_HAVE_PULSE || BOUNCE_AUDIO_HAVE_ALSA
static void bounce_audio_enum_add(BounceAudioOutputDeviceList *list,
                                  const char *prefix, const char *raw,
                                  const char *label)
{
    BounceAudioOutputDevice item;
    size_t i;

    if (list == NULL || raw == NULL || raw[0] == '\0'
        || list->count >= BOUNCE_AUDIO_OUTPUT_DEVICE_MAX) {
        return;
    }
    memset(&item, 0, sizeof item);
    if (snprintf(item.id, sizeof item.id, "%s%s", prefix, raw)
        >= (int)sizeof item.id) {
        return; /* A name that cannot be represented stably is ignored. */
    }
    for (i = 0u; i < list->count; ++i) {
        if (strcmp(list->items[i].id, item.id) == 0) {
            return;
        }
    }
    bounce_audio_enum_copy(item.label, sizeof item.label, label);
    if (item.label[0] == '\0') {
        bounce_audio_enum_copy(item.label, sizeof item.label, raw);
    }
    /* ALSA descriptions are multi-line; a 128x128 row can show one line. */
    for (i = 0u; item.label[i] != '\0'; ++i) {
        if (item.label[i] == '\n' || item.label[i] == '\r') {
            item.label[i] = ' ';
        }
    }
    list->items[list->count++] = item;
}
#endif /* BOUNCE_AUDIO_HAVE_PULSE || BOUNCE_AUDIO_HAVE_ALSA */

#if BOUNCE_AUDIO_HAVE_PULSE
typedef struct BouncePulseEnumContext {
    BounceAudioOutputDeviceList *list;
    int settled;
} BouncePulseEnumContext;

static void bounce_audio_enum_pulse_state_cb(pa_context *context,
                                             void *userdata)
{
    BouncePulseEnumContext *ctx = (BouncePulseEnumContext *)userdata;
    pa_context_state_t state;

    if (ctx == NULL) {
        return;
    }
    state = pa_context_get_state(context);
    if (state == PA_CONTEXT_READY || state == PA_CONTEXT_FAILED
        || state == PA_CONTEXT_TERMINATED) {
        ctx->settled = 1;
    }
}

static void bounce_audio_enum_pulse_sink_cb(pa_context *context,
                                            const pa_sink_info *info, int eol,
                                            void *userdata)
{
    BouncePulseEnumContext *ctx = (BouncePulseEnumContext *)userdata;

    (void)context;
    if (eol != 0 || info == NULL || ctx == NULL || info->name == NULL) {
        return;
    }
    bounce_audio_enum_add(ctx->list, BOUNCE_AUDIO_OUTPUT_DEVICE_PULSE_PREFIX,
                          info->name,
                          (info->description != NULL) ? info->description
                                                      : info->name);
}

static int bounce_audio_enum_pulse_wait(pa_mainloop *loop, int *flag,
                                        pa_operation *operation)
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
        if (elapsed_ms >= BOUNCE_AUDIO_ENUM_WAIT_MS) {
            return 0;
        }
        if (pa_mainloop_iterate(loop, 1, NULL) < 0) {
            return 0;
        }
    }
}

static void bounce_audio_enum_pulse(BounceAudioOutputDeviceList *list)
{
    pa_mainloop *loop;
    pa_mainloop_api *api;
    pa_context *context;
    pa_operation *operation;
    BouncePulseEnumContext ctx;

    loop = pa_mainloop_new();
    if (loop == NULL) {
        return;
    }
    api = pa_mainloop_get_api(loop);
    context = pa_context_new(api, "Nokia Bounce device list");
    if (context == NULL) {
        pa_mainloop_free(loop);
        return;
    }
    memset(&ctx, 0, sizeof ctx);
    ctx.list = list;
    pa_context_set_state_callback(context, bounce_audio_enum_pulse_state_cb,
                                  &ctx);
    if (pa_context_connect(context, NULL, PA_CONTEXT_NOFLAGS, NULL) < 0
        || !bounce_audio_enum_pulse_wait(loop, &ctx.settled, NULL)
        || pa_context_get_state(context) != PA_CONTEXT_READY) {
        pa_context_unref(context);
        pa_mainloop_free(loop);
        return;
    }
    operation = pa_context_get_sink_info_list(
        context, bounce_audio_enum_pulse_sink_cb, &ctx);
    if (operation != NULL) {
        (void)bounce_audio_enum_pulse_wait(loop, NULL, operation);
        pa_operation_unref(operation);
    }
    pa_context_disconnect(context);
    pa_context_unref(context);
    pa_mainloop_free(loop);
}
#endif /* BOUNCE_AUDIO_HAVE_PULSE */

#if BOUNCE_AUDIO_HAVE_ALSA
static void bounce_audio_enum_alsa(BounceAudioOutputDeviceList *list)
{
    void **hints = NULL;
    unsigned int i;

    /* Name lookup only: no PCM is opened and no host configuration is touched. */
    if (snd_device_name_hint(-1, "pcm", &hints) < 0 || hints == NULL) {
        return;
    }
    for (i = 0u; hints[i] != NULL; ++i) {
        char *name = snd_device_name_get_hint(hints[i], "NAME");
        char *description = snd_device_name_get_hint(hints[i], "DESC");
        char *ioid = snd_device_name_get_hint(hints[i], "IOID");

        if (name != NULL && (ioid == NULL || strcmp(ioid, "Input") != 0)) {
            bounce_audio_enum_add(list, BOUNCE_AUDIO_OUTPUT_DEVICE_ALSA_PREFIX,
                                  name, description);
        }
        free(name);
        free(description);
        free(ioid);
    }
    snd_device_name_free_hint(hints);
}
#endif /* BOUNCE_AUDIO_HAVE_ALSA */

int bounce_audio_output_devices_enumerate(BounceAudioOutputDeviceList *out)
{
    BounceAudioOutputDevice *system_default;

    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof *out);
    system_default = &out->items[out->count++];
    bounce_audio_enum_copy(system_default->id, sizeof system_default->id, "");
    bounce_audio_enum_copy(system_default->label,
                           sizeof system_default->label, "System Default");
#if BOUNCE_AUDIO_HAVE_PULSE
    bounce_audio_enum_pulse(out);
#endif
#if BOUNCE_AUDIO_HAVE_ALSA
    bounce_audio_enum_alsa(out);
#endif
    return 0;
}

int bounce_audio_output_device_parse(const char *id, char *raw,
                                     size_t raw_capacity, int *use_pulse)
{
    const char *prefix;
    size_t prefix_length;
    size_t id_length;

    if (id == NULL || raw == NULL || raw_capacity == 0u || use_pulse == NULL) {
        return -1;
    }
    *use_pulse = 0;
    raw[0] = '\0';
    if (id[0] == '\0') {
        return 0; /* System Default. */
    }
    if (strncmp(id, BOUNCE_AUDIO_OUTPUT_DEVICE_PULSE_PREFIX,
                strlen(BOUNCE_AUDIO_OUTPUT_DEVICE_PULSE_PREFIX)) == 0) {
        prefix = BOUNCE_AUDIO_OUTPUT_DEVICE_PULSE_PREFIX;
        *use_pulse = 1;
    } else if (strncmp(id, BOUNCE_AUDIO_OUTPUT_DEVICE_ALSA_PREFIX,
                       strlen(BOUNCE_AUDIO_OUTPUT_DEVICE_ALSA_PREFIX)) == 0) {
        prefix = BOUNCE_AUDIO_OUTPUT_DEVICE_ALSA_PREFIX;
    } else {
        return -1;
    }
    prefix_length = strlen(prefix);
    id_length = strlen(id);
    if (id_length <= prefix_length
        || id_length - prefix_length >= raw_capacity) {
        return -1;
    }
    memcpy(raw, id + prefix_length, id_length - prefix_length + 1u);
    return 0;
}

const char *bounce_audio_output_device_label(
    const BounceAudioOutputDeviceList *list, const char *id)
{
    size_t i;

    if (list == NULL || id == NULL) {
        return "System Default";
    }
    for (i = 0u; i < list->count; ++i) {
        if (strcmp(list->items[i].id, id) == 0) {
            return list->items[i].label;
        }
    }
    return "System Default";
}
