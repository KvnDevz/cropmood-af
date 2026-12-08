/* Simulates Magic Lantern module macro environment (dryos.h + mem.h) to verify
 * all mlv_play headers compile cleanly together without stdlib/stdio macro conflicts. */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#define strcasecmp _stricmp
#endif

static void *__mem_malloc(size_t len, unsigned int flags, const char *file, unsigned int line)
{
    (void)flags;
    (void)file;
    (void)line;
    return malloc(len);
}

static void __mem_free(void *buf)
{
    free(buf);
}

#define MODULE 1
#define CONFIG_MAGICLANTERN 1
#define malloc(len) __mem_malloc(len, 0, __FILE__, __LINE__)
#define free(buf)   __mem_free(buf)

#include "mlv_playlist.h"
#include "mlv_play_nav.h"
#include "mlv_play_index.h"

int main(void)
{
    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    assert(mlv_playlist_append(&pl, "B:/DCIM/100CANON/M01.MLV", 1024, 100) == 1);
    mlv_playlist_clear(&pl);

    mlv_nav_state_t nav;
    memset(&nav, 0, sizeof(nav));
    nav.osd_state = MLV_OSD_IDLE;
    nav.osd_item_count = 8;
    assert(mlv_nav_handle_key(&nav, MLV_KEY_LEFT) == MLV_ACT_PREV_CLIP);

    assert(mlv_play_calc_pct(500, 1000) == 50);
    assert(mlv_play_chunk_index_valid(0, 1) == 1);

    printf("ML module macro compatibility test passed.\n");
    return 0;
}
