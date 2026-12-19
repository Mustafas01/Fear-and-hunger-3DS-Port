// Host parse check for the vendored public-domain stb_vorbis decoder.
// Uses a generated silent OGG, never game audio.
#include <stdio.h>
#include <stdlib.h>

typedef struct stb_vorbis stb_vorbis;
typedef struct {
    unsigned int sample_rate;
    int channels;
    unsigned int setup_memory_required;
    unsigned int setup_temp_memory_required;
    unsigned int temp_memory_required;
    int max_frame_size;
} stb_vorbis_info;
typedef struct {
    char *alloc_buffer;
    int alloc_buffer_length_in_bytes;
} stb_vorbis_alloc;

stb_vorbis *stb_vorbis_open_filename(const char *filename, int *error,
                                     const stb_vorbis_alloc *alloc);
stb_vorbis_info stb_vorbis_get_info(stb_vorbis *f);
int stb_vorbis_get_samples_short_interleaved(stb_vorbis *f, int channels,
                                             short *buffer, int num_shorts);
void stb_vorbis_close(stb_vorbis *f);

int main(int argc, char **argv) {
    const char *ogg = argc > 1 ? argv[1] : "/tmp/fh_silence.ogg";
    const char *bad = "/tmp/fh_not_vorbis.bin";
    int fail = 0;

    FILE *bf = fopen(bad, "wb");
    if (bf) { fwrite("not-an-ogg", 1, 10, bf); fclose(bf); }

    int err = 0;
    stb_vorbis *badv = stb_vorbis_open_filename(bad, &err, NULL);
    if (badv) {
        printf("garbage file opened as vorbis\n");
        stb_vorbis_close(badv);
        fail = 1;
    }

    stb_vorbis *v = stb_vorbis_open_filename(ogg, &err, NULL);
    if (!v) {
        printf("silent ogg failed to open (err %d)\n", err);
        fail = 1;
    } else {
        stb_vorbis_info info = stb_vorbis_get_info(v);
        if (info.channels < 1 || info.sample_rate < 8000) {
            printf("ogg info channels %d rate %u\n", info.channels, info.sample_rate);
            fail = 1;
        }
        short pcm[256];
        int got = stb_vorbis_get_samples_short_interleaved(v, info.channels, pcm, 256);
        if (got <= 0) {
            printf("ogg decode produced no samples\n");
            fail = 1;
        }
        stb_vorbis_close(v);
    }

    printf(fail ? "VORBIS TEST FAILED\n" : "VORBIS TEST PASSED\n");
    return fail;
}
