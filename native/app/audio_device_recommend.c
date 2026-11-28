/*
 * audio_device_recommend.c -- vendor/device-aware ALSA output recommendation.
 * See audio_device_recommend.h for the evidence and policy contract.
 */
#include "audio_device_recommend.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BOUNCE_AUDIO_PATH_CAPACITY 512u
#define BOUNCE_AUDIO_LINE_CAPACITY 256u

static int contains_ci(const char *text, const char *needle)
{
    size_t i;

    if (text == NULL || needle == NULL || needle[0] == '\0') {
        return 0;
    }
    for (i = 0u; text[i] != '\0'; ++i) {
        size_t j = 0u;

        while (needle[j] != '\0'
               && tolower((unsigned char)text[i + j])
                  == tolower((unsigned char)needle[j])) {
            ++j;
        }
        if (needle[j] == '\0') {
            return 1;
        }
    }
    return 0;
}

/* Audio silicon we recognise by PCI/USB vendor ID. */
static int audio_vendor_bonus(int vendor_id)
{
    switch (vendor_id) {
        case 0x10ec: /* Realtek */
        case 0x1102: /* Creative */
        case 0x13a6: /* C-Media */
            return 1;
        default:
            return 0;
    }
}

int bounce_audio_device_score(const char *label, int vendor_id)
{
    int score;

    if (label == NULL || label[0] == '\0') {
        return -1;
    }
    /* A loopback produces no sound at all, whatever its vendor. */
    if (contains_ci(label, "loopback")
        || contains_ci(label, "virtual")
        || contains_ci(label, "null")) {
        return -1;
    }

    if (contains_ci(label, "hdmi")
        || contains_ci(label, "displayport")
        || contains_ci(label, "spdif")
        || contains_ci(label, "digital")) {
        score = 1; /* real output, but usually claimed by a sound server */
    } else if (contains_ci(label, "analog")
               || contains_ci(label, "headphone")
               || contains_ci(label, "speaker")
               || contains_ci(label, "usb audio")) {
        score = 4;
    } else {
        score = 2;
    }

    if (contains_ci(label, "alc")
        || contains_ci(label, "realtek")
        || contains_ci(label, "creative")
        || contains_ci(label, "c-media")
        || contains_ci(label, "cmi")) {
        ++score;
    }
    if (audio_vendor_bonus(vendor_id)) {
        ++score;
    }
    return score;
}

/* "card12" -> 12; every other entry is ignored. */
static int parse_card_index(const char *name, unsigned int *out)
{
    unsigned int value = 0u;
    size_t i;

    if (name == NULL || out == NULL || strncmp(name, "card", 4) != 0) {
        return -1;
    }
    for (i = 4u; name[i] >= '0' && name[i] <= '9'; ++i) {
        value = value * 10u + (unsigned int)(name[i] - '0');
        if (value > 100000u) {
            return -1;
        }
    }
    if (i == 4u || name[i] != '\0') {
        return -1;
    }
    *out = value;
    return 0;
}

/* "pcm3p" -> 3; capture streams ("pcm3c") are not output candidates. */
static int parse_playback_index(const char *name, unsigned int *out)
{
    unsigned int value = 0u;
    size_t i;

    if (name == NULL || out == NULL || strncmp(name, "pcm", 3) != 0) {
        return -1;
    }
    for (i = 3u; name[i] >= '0' && name[i] <= '9'; ++i) {
        value = value * 10u + (unsigned int)(name[i] - '0');
        if (value > 100000u) {
            return -1;
        }
    }
    if (i == 3u || name[i] != 'p' || name[i + 1u] != '\0') {
        return -1;
    }
    *out = value;
    return 0;
}

/* The kernel's own stream id, e.g. "ALC897 Analog" or "HDMI 0". */
static int read_stream_label(const char *path,
                             char *out,
                             size_t out_size)
{
    FILE *file;
    char line[BOUNCE_AUDIO_LINE_CAPACITY];
    int found = 0;

    if (path == NULL || out == NULL || out_size == 0u) {
        return -1;
    }
    out[0] = '\0';
    file = fopen(path, "r");
    if (file == NULL) {
        return -1;
    }
    while (fgets(line, sizeof line, file) != NULL) {
        char *cursor = line;
        const char *value;
        size_t length;

        while (*cursor == ' ' || *cursor == '\t') {
            ++cursor;
        }
        if (strncmp(cursor, "id:", 3) == 0) {
            value = cursor + 3;
        } else if (strncmp(cursor, "name:", 5) == 0) {
            value = cursor + 5;
        } else {
            continue;
        }
        while (*value == ' ' || *value == '\t') {
            ++value;
        }
        length = strlen(value);
        while (length > 0u
               && (value[length - 1u] == '\n'
                   || value[length - 1u] == '\r'
                   || value[length - 1u] == ' '
                   || value[length - 1u] == '\t')) {
            --length;
        }
        if (length > 0u && length < out_size) {
            memcpy(out, value, length);
            out[length] = '\0';
            found = 1;
            break;
        }
    }
    (void)fclose(file);
    return found ? 0 : -1;
}

/* Optional PCI/USB controller vendor from sysfs. */
static int read_vendor_id(const char *sysfs_root, unsigned int card)
{
    char path[BOUNCE_AUDIO_PATH_CAPACITY];
    char line[BOUNCE_AUDIO_LINE_CAPACITY];
    FILE *file;
    unsigned long value;
    int written;

    if (sysfs_root == NULL) {
        return -1;
    }
    written = snprintf(path, sizeof path, "%s/card%u/device/vendor",
                       sysfs_root, card);
    if (written < 0 || (size_t)written >= sizeof path) {
        return -1;
    }
    file = fopen(path, "r");
    if (file == NULL) {
        return -1;
    }
    if (fgets(line, sizeof line, file) == NULL) {
        (void)fclose(file);
        return -1;
    }
    (void)fclose(file);
    errno = 0;
    value = strtoul(line, NULL, 16);
    if (errno != 0 || value > 0xfffful) {
        return -1;
    }
    return (int)value;
}

static int is_better(const BounceAudioDeviceRecommendation *candidate,
                     const BounceAudioDeviceRecommendation *best,
                     int have_best)
{
    if (!have_best) {
        return 1;
    }
    if (candidate->score != best->score) {
        return candidate->score > best->score;
    }
    if (candidate->card_index != best->card_index) {
        return candidate->card_index < best->card_index;
    }
    return candidate->device_index < best->device_index;
}

int bounce_audio_device_recommend(const char *proc_root,
                                  const char *sysfs_root,
                                  BounceAudioDeviceRecommendation *out)
{
    DIR *cards;
    struct dirent *card_entry;
    int have_best = 0;

    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof *out);
    out->vendor_id = -1;
    out->score = -1;
    if (proc_root == NULL) {
        return 0;
    }
    cards = opendir(proc_root);
    if (cards == NULL) {
        return 0;
    }

    while ((card_entry = readdir(cards)) != NULL) {
        unsigned int card_index;
        char card_dir[BOUNCE_AUDIO_PATH_CAPACITY];
        DIR *streams;
        struct dirent *stream_entry;
        int written;

        if (parse_card_index(card_entry->d_name, &card_index) != 0) {
            continue;
        }
        written = snprintf(card_dir, sizeof card_dir, "%s/card%u",
                           proc_root, card_index);
        if (written < 0 || (size_t)written >= sizeof card_dir) {
            continue;
        }
        streams = opendir(card_dir);
        if (streams == NULL) {
            continue;
        }

        while ((stream_entry = readdir(streams)) != NULL) {
            unsigned int device_index;
            char info_path[BOUNCE_AUDIO_PATH_CAPACITY];
            char label[BOUNCE_AUDIO_DEVICE_LABEL_CAPACITY];
            BounceAudioDeviceRecommendation candidate;
            int vendor_id;
            int score;

            if (parse_playback_index(stream_entry->d_name,
                                     &device_index) != 0) {
                continue;
            }
            written = snprintf(info_path, sizeof info_path, "%s/%s/info",
                               card_dir, stream_entry->d_name);
            if (written < 0 || (size_t)written >= sizeof info_path
                || read_stream_label(info_path, label, sizeof label) != 0) {
                continue;
            }
            vendor_id = read_vendor_id(sysfs_root, card_index);
            score = bounce_audio_device_score(label, vendor_id);
            if (score < 0) {
                continue;
            }
            memset(&candidate, 0, sizeof candidate);
            candidate.card_index = card_index;
            candidate.device_index = device_index;
            candidate.vendor_id = vendor_id;
            candidate.score = score;
            (void)snprintf(candidate.label, sizeof candidate.label,
                           "%s", label);
            (void)snprintf(candidate.pcm_name, sizeof candidate.pcm_name,
                           "plughw:%u,%u", card_index, device_index);
            if (is_better(&candidate, out, have_best)) {
                *out = candidate;
                have_best = 1;
            }
        }
        (void)closedir(streams);
    }
    (void)closedir(cards);
    return have_best ? 1 : 0;
}
