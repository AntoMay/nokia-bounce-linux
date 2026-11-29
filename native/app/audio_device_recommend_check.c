/*
 * audio_device_recommend_check.c -- vendor/device-aware recommendation tests.
 *
 * The policy is tested against a SYNTHETIC proc/sysfs fixture, so it is
 * deterministic on a machine with no sound card at all. A live scan is printed
 * as an OBSERVATION only: which device exists, and which one the kernel says
 * is analogue, is a property of the host and never an assertion.
 *
 * No device is opened and no sample is written.
 */
#include "audio_device_recommend.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

static void write_file(const char *path, const char *contents)
{
    FILE *file = fopen(path, "w");

    if (file == NULL) {
        expect(0, "fixture file could be created");
        return;
    }
    (void)fprintf(file, "%s", contents);
    (void)fclose(file);
}

static void make_dir(const char *path)
{
    if (mkdir(path, 0700) != 0 && errno != EEXIST) {
        expect(0, "fixture directory could be created");
    }
}

int main(void)
{
    /* Portable scratch: never depend on a developer-specific scratch dir. */
    static const char template[] = "/tmp/nbb-device-rec-XXXXXX";
    char root[sizeof template];
    char proc_root[sizeof template + 32u];
    char sysfs_root[sizeof template + 32u];
    char path[sizeof template + 128u];
    BounceAudioDeviceRecommendation rec;
    int live;

    (void)printf("audio device recommendation (vendor-aware, no device opened)\n");

    /* Ranking policy, driven through the production scoring function. */
    (void)printf("  ranking policy\n");
    expect(bounce_audio_device_score("ALC897 Analog", 0x10ec)
               > bounce_audio_device_score("HDMI 0", 0x1002),
           "analogue Realtek outranks an HDMI controller");
    expect(bounce_audio_device_score("USB Audio", -1) >= 2,
           "a plain USB playback stream is a real candidate");
    expect(bounce_audio_device_score("HDMI 0", 0x1002) >= 0,
           "HDMI is still real output, only lower priority");
    expect(bounce_audio_device_score("Loopback 0", 0x10ec) < 0,
           "loopback is rejected outright");
    expect(bounce_audio_device_score("Virtual PCM", -1) < 0,
           "virtual PCM is rejected outright");
    expect(bounce_audio_device_score(NULL, 0x10ec) < 0,
           "a missing label is never recommended");
    expect(bounce_audio_device_score("ALC897 Analog", 0x10ec)
               > bounce_audio_device_score("ALC897 Analog", -1),
           "a known audio-silicon vendor adds a small bonus");

    /* Synthetic kernel tree: HDMI on card 1, analogue Realtek on card 2. */
    (void)printf("  synthetic proc/sysfs scan\n");
    memcpy(root, template, sizeof template);
    if (mkdtemp(root) == NULL) {
        (void)fprintf(stderr, "could not create fixture directory\n");
        return 1;
    }
    (void)snprintf(proc_root, sizeof proc_root, "%s/proc", root);
    (void)snprintf(sysfs_root, sizeof sysfs_root, "%s/sys", root);
    make_dir(proc_root);
    make_dir(sysfs_root);

    (void)snprintf(path, sizeof path, "%s/card1", proc_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card1/pcm3p", proc_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card1/pcm3p/info", proc_root);
    write_file(path, "card: 1\ndevice: 3\nstream: PLAYBACK\n"
                     "id: HDMI 0\nname: HDMI 0\n");

    (void)snprintf(path, sizeof path, "%s/card2", proc_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card2/pcm0p", proc_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card2/pcm0p/info", proc_root);
    write_file(path, "card: 2\ndevice: 0\nstream: PLAYBACK\n"
                     "id: ALC897 Analog\nname: ALC897 Analog\n");
    (void)snprintf(path, sizeof path, "%s/card2/pcm0c", proc_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card2/pcm0c/info", proc_root);
    write_file(path, "stream: CAPTURE\nid: ALC897 Analog\n");

    (void)snprintf(path, sizeof path, "%s/card1", sysfs_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card1/device", sysfs_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card1/device/vendor", sysfs_root);
    write_file(path, "0x1002\n");
    (void)snprintf(path, sizeof path, "%s/card2", sysfs_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card2/device", sysfs_root);
    make_dir(path);
    (void)snprintf(path, sizeof path, "%s/card2/device/vendor", sysfs_root);
    write_file(path, "0x10ec\n");

    expect(bounce_audio_device_recommend(proc_root, sysfs_root, &rec) == 1,
           "a playback candidate is found");
    expect(strcmp(rec.pcm_name, "plughw:2,0") == 0,
           "the analogue device wins regardless of card numbering");
    expect(strcmp(rec.label, "ALC897 Analog") == 0,
           "the label is the kernel's own stream id");
    expect(rec.vendor_id == 0x10ec,
           "the vendor id comes from sysfs, not from the label");
    expect(rec.card_index == 2u && rec.device_index == 0u,
           "card and device indices match the chosen PCM name");

    expect(bounce_audio_device_recommend(proc_root, NULL, &rec) == 1,
           "a missing sysfs root does not suppress the recommendation");
    expect(rec.vendor_id == -1 && rec.score > 0,
           "absent vendor evidence is reported as unknown, not invented");
    expect(bounce_audio_device_recommend("/no/such/proc", sysfs_root, &rec) == 0,
           "an absent proc root yields no candidate");
    expect(rec.score == -1 && rec.pcm_name[0] == '\0',
           "a no-candidate result is fully cleared");
    expect(bounce_audio_device_recommend(proc_root, sysfs_root, NULL) == -1,
           "a NULL out-parameter is refused");

    /* All-virtual host: no recommendation at all. */
    (void)snprintf(path, sizeof path, "%s/card1/pcm3p/info", proc_root);
    write_file(path, "stream: PLAYBACK\nid: Loopback 0\n");
    (void)snprintf(path, sizeof path, "%s/card2/pcm0p/info", proc_root);
    write_file(path, "stream: PLAYBACK\nid: Virtual PCM\n");
    expect(bounce_audio_device_recommend(proc_root, sysfs_root, &rec) == 0,
           "a host with only virtual playback devices offers no recommendation");

    /* Cleanup of the deliberately simple fixture tree. */
    (void)snprintf(path, sizeof path, "%s/card1/pcm3p/info", proc_root);
    (void)remove(path);
    (void)snprintf(path, sizeof path, "%s/card1/pcm3p", proc_root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/card1", proc_root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/card2/pcm0p/info", proc_root);
    (void)remove(path);
    (void)snprintf(path, sizeof path, "%s/card2/pcm0c/info", proc_root);
    (void)remove(path);
    (void)snprintf(path, sizeof path, "%s/card2/pcm0p", proc_root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/card2/pcm0c", proc_root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/card2", proc_root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/card1/device/vendor", sysfs_root);
    (void)remove(path);
    (void)snprintf(path, sizeof path, "%s/card2/device/vendor", sysfs_root);
    (void)remove(path);
    (void)snprintf(path, sizeof path, "%s/card1/device", sysfs_root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/card2/device", sysfs_root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/card1", sysfs_root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/card2", sysfs_root);
    (void)rmdir(path);
    (void)rmdir(proc_root);
    (void)rmdir(sysfs_root);
    (void)rmdir(root);

    /* Live host: reported, never asserted. */
    (void)printf("  live host observation\n");
    live = bounce_audio_device_recommend("/proc/asound", "/sys/class/sound",
                                         &rec);
    if (live == 1) {
        (void)printf("      ..   recommended=%s label=%s vendor=%d score=%d\n",
                     rec.pcm_name, rec.label, rec.vendor_id, rec.score);
    } else {
        (void)printf("      ..   no recommendation on this host\n");
    }

    (void)printf("audio device recommendation: %s (%d failure(s))\n",
                 failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
