#include "audio_device_enum.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

static void expect(int condition, const char *what)
{
    if (condition) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s\n", what);
        ++failures;
    }
}

int main(void)
{
    BounceAudioOutputDeviceList list;
    char raw[BOUNCE_AUDIO_OUTPUT_DEVICE_ID_MAX];
    int use_pulse = -1;
    size_t i;
    size_t j;

    printf("audio output device enumeration (no device opened)\n");

    expect(bounce_audio_output_devices_enumerate(&list) == 0,
           "enumeration succeeds");
    expect(list.count >= 1u, "System Default is always present");
    expect(list.count >= 1u && list.items[0].id[0] == '\0',
           "System Default has the empty stable ID");
    expect(list.count >= 1u
               && strcmp(list.items[0].label, "System Default") == 0,
           "System Default has a readable label");

    for (i = 0u; i < list.count; ++i) {
        expect(list.items[i].label[0] != '\0', "every choice has a label");
        for (j = i + 1u; j < list.count; ++j) {
            if (strcmp(list.items[i].id, list.items[j].id) == 0) {
                printf("  FAIL duplicate stable ID\n");
                ++failures;
            }
        }
    }

    expect(bounce_audio_output_device_parse("", raw, sizeof raw, &use_pulse)
               == 0 && raw[0] == '\0' && use_pulse == 0,
           "empty ID parses as System Default");
    expect(bounce_audio_output_device_parse("pulse:alsa_output.hdmi", raw,
                                            sizeof raw, &use_pulse)
               == 0 && use_pulse == 1
               && strcmp(raw, "alsa_output.hdmi") == 0,
           "Pulse ID keeps its raw sink name");
    expect(bounce_audio_output_device_parse("alsa:plughw:2,0", raw,
                                            sizeof raw, &use_pulse)
               == 0 && use_pulse == 0
               && strcmp(raw, "plughw:2,0") == 0,
           "ALSA ID keeps colons in its PCM name");
    expect(bounce_audio_output_device_parse("brave", raw, sizeof raw,
                                            &use_pulse) != 0,
           "an un-namespaced ID is rejected");
    expect(bounce_audio_output_device_parse("pulse:", raw, sizeof raw,
                                            &use_pulse) != 0,
           "an empty device name is rejected");

    printf("  observed choices=%lu\n", (unsigned long)list.count);
    for (i = 0u; i < list.count; ++i) {
        printf("    [%lu] id=%s label=%s\n", (unsigned long)i,
               list.items[i].id[0] != '\0' ? list.items[i].id : "(default)",
               list.items[i].label);
    }
    printf("audio device enum %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
