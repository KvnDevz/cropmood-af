#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mlv_play_index.h"

typedef struct
{
    uint8_t blockType[4];
    uint32_t blockSize;
    uint64_t timestamp;
    uint32_t frameType;
    uint32_t entryCount;
} fake_xref_hdr_t;

typedef struct
{
    uint16_t fileNumber;
    uint16_t empty;
    uint64_t frameOffset;
} fake_xref_entry_t;

static void write_fake_hdr(void *hdr, uint32_t block_size, uint32_t count)
{
    fake_xref_hdr_t *h = (fake_xref_hdr_t *)hdr;
    memcpy(h->blockType, "XREF", 4);
    h->blockSize = block_size;
    h->timestamp = 0;
    h->frameType = 0;
    h->entryCount = count;
}

static void write_fake_entry(void *dst, const mlv_index_entry_t *src)
{
    fake_xref_entry_t *e = (fake_xref_entry_t *)dst;
    e->fileNumber = src->fileNumber;
    e->empty = src->frameType;
    e->frameOffset = src->frameOffset;
}

static void *failing_alloc(size_t sz)
{
    (void)sz;
    return NULL;
}

static void test_corrupt_idx_and_tiny_file_safety(void)
{
    /* Progress percentage math: tiny files, zero/negative, clamp, large >4GB */
    assert(mlv_play_calc_pct(0, 0) == 0);
    assert(mlv_play_calc_pct(500, 999) == 50);
    assert(mlv_play_calc_pct(0, 1) == 0);
    assert(mlv_play_calc_pct(1500, 1000) == 100);
    assert(mlv_play_calc_pct(-5, 1000) == 0);
    assert(mlv_play_calc_pct(2000000000LL, 4000000000LL) == 50);
    assert(mlv_play_calc_pct(5000000000LL, 10000000000LL) == 50);
    assert(mlv_play_calc_pct(1, 100) == 1);
    assert(mlv_play_calc_pct(1, 101) == 0);
    assert(mlv_play_calc_pct(99, 100) == 99);
    assert(mlv_play_calc_pct(9999999999LL, 10000000000LL) == 99);
    assert(mlv_play_calc_pct(10000000000LL, 10000000000LL) == 100);

    /* XREF block validation */
    assert(mlv_play_xref_block_valid(24, 24, 12, 0, 0x1234ULL, 0x1234ULL) == 0);
    assert(mlv_play_xref_block_valid(30, 24, 12, 1, 0x1234ULL, 0x1234ULL) == 0);
    assert(mlv_play_xref_block_valid(36, 24, 12, 1, 0x1234ULL, 0x9999ULL) == 0);
    assert(mlv_play_xref_block_valid(20, 24, 12, 1, 0x1234ULL, 0x1234ULL) == 0);
    assert(mlv_play_xref_block_valid(36, 24, 0, 1, 0x1234ULL, 0x1234ULL) == 0);
    assert(mlv_play_xref_block_valid(36, 24, 12, 1, 0x1234ULL, 0x1234ULL) == 1);
    assert(mlv_play_xref_block_valid(60, 24, 12, 3, 0x1234ULL, 0x1234ULL) == 1);

    /* Chunk index bounds */
    assert(mlv_play_chunk_index_valid(0, 1) == 1);
    assert(mlv_play_chunk_index_valid(1, 1) == 0);
    assert(mlv_play_chunk_index_valid(0, 0) == 0);
    assert(mlv_play_chunk_index_valid(2, 3) == 1);
}

static void test_in_memory_xref_builder_and_sort(void)
{
    mlv_index_entry_t entries[3];
    entries[0].frameTime = 300;
    entries[0].frameOffset = 0x3000ULL;
    entries[0].fileNumber = 1;
    entries[0].frameType = 1;

    entries[1].frameTime = 100;
    entries[1].frameOffset = 0x1000ULL;
    entries[1].fileNumber = 0;
    entries[1].frameType = 1;

    entries[2].frameTime = 200;
    entries[2].frameOffset = 0x2000ULL;
    entries[2].fileNumber = 0;
    entries[2].frameType = 2;

    mlv_index_sort(entries, 3);
    assert(entries[0].frameTime == 100 && entries[0].frameOffset == 0x1000ULL);
    assert(entries[1].frameTime == 200 && entries[1].frameOffset == 0x2000ULL);
    assert(entries[2].frameTime == 300 && entries[2].frameOffset == 0x3000ULL);

    /* Build in-memory XREF block */
    void *raw = mlv_index_build_xref_block(
        entries,
        3,
        (uint32_t)sizeof(fake_xref_hdr_t),
        (uint32_t)sizeof(fake_xref_entry_t),
        malloc,
        write_fake_hdr,
        write_fake_entry
    );
    assert(raw != NULL);

    fake_xref_hdr_t *hdr = (fake_xref_hdr_t *)raw;
    assert(memcmp(hdr->blockType, "XREF", 4) == 0);
    assert(hdr->entryCount == 3);
    assert(hdr->blockSize == (uint32_t)(sizeof(fake_xref_hdr_t) + 3 * sizeof(fake_xref_entry_t)));

    fake_xref_entry_t *out = (fake_xref_entry_t *)((uint8_t *)raw + sizeof(fake_xref_hdr_t));
    assert(out[0].fileNumber == 0 && out[0].frameOffset == 0x1000ULL && out[0].empty == 1);
    assert(out[1].fileNumber == 0 && out[1].frameOffset == 0x2000ULL && out[1].empty == 2);
    assert(out[2].fileNumber == 1 && out[2].frameOffset == 0x3000ULL && out[2].empty == 1);
    free(raw);

    /* 0 entries returns NULL */
    assert(mlv_index_build_xref_block(
        entries,
        0,
        (uint32_t)sizeof(fake_xref_hdr_t),
        (uint32_t)sizeof(fake_xref_entry_t),
        malloc,
        write_fake_hdr,
        write_fake_entry
    ) == NULL);

    /* Failing allocator returns NULL */
    assert(mlv_index_build_xref_block(
        entries,
        3,
        (uint32_t)sizeof(fake_xref_hdr_t),
        (uint32_t)sizeof(fake_xref_entry_t),
        failing_alloc,
        write_fake_hdr,
        write_fake_entry
    ) == NULL);
}

int main(void)
{
    test_corrupt_idx_and_tiny_file_safety();
    test_in_memory_xref_builder_and_sort();
    printf("All index tests passed.\n");
    return 0;
}
