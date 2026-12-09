#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#define strcasecmp _stricmp
#endif

#include "mlv_playlist.h"

typedef struct {
    const char *dir;
    const mlv_scan_entry_t *entries;
    uint32_t count;
} mock_dir_t;

typedef struct {
    const mock_dir_t *dirs;
    uint32_t dir_count;
    uint32_t max_opens;
    uint32_t open_count;
} mock_fs_t;

typedef struct {
    const mock_dir_t *dir;
    uint32_t idx;
} mock_handle_t;

static void *mock_find_first(const char *dir, mlv_scan_entry_t *out, void *ctx)
{
    mock_fs_t *fs = (mock_fs_t *)ctx;
    fs->open_count++;
    assert(fs->max_opens == 0 || fs->open_count <= fs->max_opens);
    for (uint32_t i = 0; i < fs->dir_count; i++) {
        if (strcasecmp(fs->dirs[i].dir, dir) == 0) {
            if (fs->dirs[i].count == 0) {
                return NULL;
            }
            mock_handle_t *h = (mock_handle_t *)malloc(sizeof(mock_handle_t));
            assert(h != NULL);
            h->dir = &fs->dirs[i];
            h->idx = 0;
            *out = h->dir->entries[0];
            return h;
        }
    }
    return NULL;
}

static int mock_find_next(void *handle, mlv_scan_entry_t *out, void *ctx)
{
    (void)ctx;
    mock_handle_t *h = (mock_handle_t *)handle;
    h->idx++;
    if (h->idx >= h->dir->count) {
        return 1;
    }
    *out = h->dir->entries[h->idx];
    return 0;
}

static void mock_find_close(void *handle, void *ctx)
{
    (void)ctx;
    free(handle);
}

static mlv_scan_ops_t make_ops(mock_fs_t *fs)
{
    mlv_scan_ops_t ops;
    ops.find_first = mock_find_first;
    ops.find_next = mock_find_next;
    ops.find_close = mock_find_close;
    ops.should_abort = NULL;
    ops.ctx = fs;
    return ops;
}

static void test_exfat_empty_dir_entry_skipped(void)
{
    static const mlv_scan_entry_t root_b[] = {
        { MLV_ATTR_DIRECTORY, 0, 0, "" },
        { 0, 0, 0, "" },
        { MLV_ATTR_VOLUME, 0, 0, "EOS_DIGITAL" },
        { MLV_ATTR_DIRECTORY, 0, 0, ".Spotlight-V100" },
        { MLV_ATTR_DIRECTORY, 0, 0, "DCIM" },
    };
    static const mlv_scan_entry_t dcim[] = {
        { MLV_ATTR_DIRECTORY, 0, 0, "100CANON" },
    };
    static const mlv_scan_entry_t canon[] = {
        { 0, 4096, 100, "M08-2201.MLV" },
        { 0, 8192, 200, "M08-2202.MLV" },
    };
    static const mock_dir_t dirs[] = {
        { "B:/", root_b, 5 },
        { "B:/DCIM/", dcim, 1 },
        { "B:/DCIM/100CANON/", canon, 2 },
    };
    mock_fs_t fs = { dirs, 3, 20, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    const char *roots[] = { "A:/", "B:/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    int n = mlv_playlist_scan(&pl, roots, 2, &ops);
    assert(n == 2);
    assert(pl.count == 2);
    assert(strcmp(pl.entries[0].fullPath, "B:/DCIM/100CANON/M08-2201.MLV") == 0);
    assert(strcmp(pl.entries[1].fullPath, "B:/DCIM/100CANON/M08-2202.MLV") == 0);
    mlv_playlist_clear(&pl);
}

static void test_filters_short_names_dot_case_zero_byte_and_system_dirs(void)
{
    static const mlv_scan_entry_t root_b[] = {
        { 0, 100, 10, "RAW" },
        { 0, 100, 11, "MLV" },
        { 0, 100, 12, "A" },
        { 0, 100, 13, "FOOMLV" },
        { 0, 0, 14, "EMPTY.MLV" },
        { MLV_ATTR_DIRECTORY, 0, 0, "ML" },
        { MLV_ATTR_DIRECTORY, 0, 0, "MISC" },
        { MLV_ATTR_DIRECTORY, 0, 0, "System Volume Information" },
        { MLV_ATTR_DIRECTORY, 0, 0, "DCIM" },
        { MLV_ATTR_DIRECTORY, 0, 0, "CUSTOM" },
    };
    static const mlv_scan_entry_t ml_dir[] = {
        { 0, 1024, 50, "TEST.MLV" },
    };
    static const mlv_scan_entry_t misc_dir[] = {
        { 0, 1024, 51, "X.MLV" },
    };
    static const mlv_scan_entry_t svi_dir[] = {
        { 0, 1024, 52, "Y.MLV" },
    };
    static const mlv_scan_entry_t dcim[] = {
        { 0, 2048, 100, "M01.mlv" },
        { 0, 2048, 200, "M02.RAW" },
    };
    static const mlv_scan_entry_t custom[] = {
        { 0, 2048, 300, "CLIP.Mlv" },
    };
    static const mock_dir_t dirs[] = {
        { "B:/", root_b, 10 },
        { "B:/ML/", ml_dir, 1 },
        { "B:/MISC/", misc_dir, 1 },
        { "B:/System Volume Information/", svi_dir, 1 },
        { "B:/DCIM/", dcim, 2 },
        { "B:/CUSTOM/", custom, 1 },
    };
    mock_fs_t fs = { dirs, 6, 50, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    const char *roots[] = { "B:/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    int n = mlv_playlist_scan(&pl, roots, 1, &ops);
    assert(n == 3);
    assert(strcmp(pl.entries[0].fullPath, "B:/DCIM/M01.mlv") == 0);
    assert(strcmp(pl.entries[1].fullPath, "B:/DCIM/M02.RAW") == 0);
    assert(strcmp(pl.entries[2].fullPath, "B:/CUSTOM/CLIP.Mlv") == 0);
    mlv_playlist_clear(&pl);
}

static void test_chronological_sort_and_tiebreak(void)
{
    static const mlv_scan_entry_t canon[] = {
        { 0, 4096, 300, "C3.MLV" },
        { 0, 4096, 100, "C1.MLV" },
        { 0, 4096, 200, "B.MLV" },
        { 0, 4096, 200, "A.MLV" },
    };
    static const mock_dir_t dirs[] = {
        { "B:/DCIM/100CANON/", canon, 4 },
    };
    mock_fs_t fs = { dirs, 1, 10, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    const char *roots[] = { "B:/DCIM/100CANON/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    int n = mlv_playlist_scan(&pl, roots, 1, &ops);
    assert(n == 4);
    assert(pl.entries[0].timestamp == 100);
    assert(strcmp(pl.entries[1].fullPath, "B:/DCIM/100CANON/A.MLV") == 0);
    assert(strcmp(pl.entries[2].fullPath, "B:/DCIM/100CANON/B.MLV") == 0);
    assert(pl.entries[3].timestamp == 300);
    mlv_playlist_clear(&pl);
}

static void test_more_than_500_files_without_queue_cap(void)
{
    mlv_scan_entry_t *many = (mlv_scan_entry_t *)calloc(600, sizeof(mlv_scan_entry_t));
    assert(many != NULL);
    for (uint32_t i = 0; i < 600; i++) {
        many[i].mode = 0;
        many[i].size = 1024;
        many[i].timestamp = 1000 + (600 - i);
        snprintf(many[i].name, sizeof(many[i].name), "M%04u.MLV", i);
    }
    mock_dir_t dirs[1] = { { "B:/DCIM/100CANON/", many, 600 } };
    mock_fs_t fs = { dirs, 1, 10, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    const char *roots[] = { "B:/DCIM/100CANON/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    int n = mlv_playlist_scan(&pl, roots, 1, &ops);
    assert(n == 600);
    assert(pl.count == 600);
    assert(pl.entries[0].timestamp == 1001);
    assert(pl.entries[599].timestamp == 1600);
    mlv_playlist_clear(&pl);
    free(many);
}

static void test_case_insensitive_match_and_fallback_append(void)
{
    static const mlv_scan_entry_t canon[] = {
        { 0, 1024, 100, "m01.mlv" },
        { 0, 2048, 200, "m02.mlv" },
    };
    static const mock_dir_t dirs[] = {
        { "B:/dcim/100canon/", canon, 2 },
    };
    mock_fs_t fs = { dirs, 1, 10, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    const char *roots[] = { "B:/dcim/100canon/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    mlv_playlist_scan(&pl, roots, 1, &ops);
    assert(pl.count == 2);

    int32_t idx = mlv_playlist_select_initial(&pl, "B:/DCIM/100CANON/M01.MLV", 1024, 100);
    assert(idx == 0);
    assert(pl.count == 2);
    assert(pl.cur_idx == 0);
    assert(pl.target_idx == 0);
    assert(pl.pending_switch == 0);

    idx = mlv_playlist_select_initial(&pl, "B:/ML/TEMP.MLV", 2048, 999);
    assert(idx == 2);
    assert(pl.count == 3);
    assert(strcmp(pl.entries[2].fullPath, "B:/ML/TEMP.MLV") == 0);
    assert(mlv_playlist_step(&pl, -1) == 1);
    assert(pl.pending_switch == 1);
    mlv_playlist_clear(&pl);
}

static void test_wrap_around_and_rapid_click_coalescing(void)
{
    static const mlv_scan_entry_t canon[] = {
        { 0, 1024, 100, "A.MLV" },
        { 0, 1024, 200, "B.MLV" },
        { 0, 1024, 300, "C.MLV" },
        { 0, 1024, 400, "D.MLV" },
    };
    static const mock_dir_t dirs[] = {
        { "B:/DCIM/100CANON/", canon, 4 },
    };
    mock_fs_t fs = { dirs, 1, 10, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    const char *roots[] = { "B:/DCIM/100CANON/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    mlv_playlist_scan(&pl, roots, 1, &ops);
    assert(mlv_playlist_select_initial(&pl, NULL, 0, 0) == 3);

    assert(mlv_playlist_step(&pl, +1) == 0);
    assert(pl.pending_switch == 1);
    assert(mlv_playlist_step(&pl, -1) == 3);
    assert(mlv_playlist_step(&pl, -1) == 2);
    assert(mlv_playlist_step(&pl, -1) == 1);
    assert(mlv_playlist_step(&pl, -1) == 0);
    assert(mlv_playlist_commit_target(&pl) == 0);
    assert(pl.cur_idx == 0);
    assert(pl.pending_switch == 0);
    mlv_playlist_clear(&pl);
}

static void test_delete_start_middle_end_and_last_clip_returns_empty(void)
{
    static const mlv_scan_entry_t canon[] = {
        { 0, 1024, 100, "A.MLV" },
        { 0, 1024, 200, "B.MLV" },
        { 0, 1024, 300, "C.MLV" },
        { 0, 1024, 400, "D.MLV" },
    };
    static const mock_dir_t dirs[] = {
        { "B:/DCIM/100CANON/", canon, 4 },
    };
    mock_fs_t fs = { dirs, 1, 10, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    const char *roots[] = { "B:/DCIM/100CANON/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    mlv_playlist_scan(&pl, roots, 1, &ops);

    /* Delete index 0 -> B becomes index 0, pending_switch == 1 */
    assert(mlv_playlist_remove_at(&pl, 0) == 0);
    assert(pl.count == 3);
    assert(pl.pending_switch == 1);
    assert(strcmp(pl.entries[0].fullPath, "B:/DCIM/100CANON/B.MLV") == 0);
    assert(mlv_playlist_commit_target(&pl) == 0);

    /* Delete middle index 1 (C) -> D shifts into index 1, pending_switch == 1 */
    assert(mlv_playlist_remove_at(&pl, 1) == 1);
    assert(pl.count == 2);
    assert(pl.pending_switch == 1);
    assert(strcmp(pl.entries[1].fullPath, "B:/DCIM/100CANON/D.MLV") == 0);
    assert(mlv_playlist_commit_target(&pl) == 1);

    /* Delete last index 1 (D) -> moves to index 0 (B), pending_switch == 1 */
    assert(mlv_playlist_remove_at(&pl, 1) == 0);
    assert(pl.count == 1);
    assert(pl.pending_switch == 1);
    assert(strcmp(pl.entries[0].fullPath, "B:/DCIM/100CANON/B.MLV") == 0);
    assert(mlv_playlist_commit_target(&pl) == 0);

    /* Single clip: step does nothing and leaves pending_switch == 0 */
    assert(mlv_playlist_step(&pl, -1) == 0);
    assert(pl.pending_switch == 0);

    /* Delete last remaining clip -> count == 0, pending_switch == 0, returns -1 */
    assert(mlv_playlist_remove_at(&pl, 0) == -1);
    assert(pl.count == 0);
    assert(pl.pending_switch == 0);
    assert(mlv_playlist_commit_target(&pl) == -1);
    mlv_playlist_clear(&pl);
}

static void test_empty_card_returns_minus_one(void)
{
    mock_fs_t fs = { NULL, 0, 10, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    const char *roots[] = { "A:/", "B:/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    assert(mlv_playlist_scan(&pl, roots, 2, &ops) == 0);
    assert(pl.count == 0);
    assert(mlv_playlist_select_initial(&pl, NULL, 0, 0) == -1);
    mlv_playlist_clear(&pl);
}

static int mock_abort_now(void *ctx)
{
    (void)ctx;
    return 1;
}

static void test_scan_respects_abort_callback(void)
{
    static const mlv_scan_entry_t root_b[] = {
        { MLV_ATTR_DIRECTORY, 0, 0, "DCIM" },
        { 0, 4096, 100, "M08-2201.MLV" },
    };
    static const mock_dir_t dirs[] = {
        { "B:/", root_b, 2 },
    };
    mock_fs_t fs = { dirs, 1, 20, 0 };
    mlv_scan_ops_t ops = make_ops(&fs);
    ops.should_abort = mock_abort_now;
    const char *roots[] = { "B:/" };

    mlv_playlist_t pl;
    mlv_playlist_init(&pl);
    assert(mlv_playlist_scan(&pl, roots, 1, &ops) == 0);
    assert(pl.count == 0);
    assert(fs.open_count == 0);
    mlv_playlist_clear(&pl);
}

int main(void)
{
    test_exfat_empty_dir_entry_skipped();
    test_filters_short_names_dot_case_zero_byte_and_system_dirs();
    test_chronological_sort_and_tiebreak();
    test_more_than_500_files_without_queue_cap();
    test_case_insensitive_match_and_fallback_append();
    test_wrap_around_and_rapid_click_coalescing();
    test_delete_start_middle_end_and_last_clip_returns_empty();
    test_empty_card_returns_minus_one();
    test_scan_respects_abort_callback();
    printf("9 playlist tests passed\n");
    return 0;
}
