#ifndef _MLV_PLAY_INDEX_H_
#define _MLV_PLAY_INDEX_H_

#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef struct
{
    uint64_t frameTime;
    uint64_t frameOffset;
    uint16_t fileNumber;
    uint16_t frameType;
} mlv_index_entry_t;

static uint32_t mlv_play_calc_pct(int64_t position, int64_t size)
{
    if (size <= 0 || position <= 0)
    {
        return 0;
    }
    if (position >= size)
    {
        return 100;
    }

    uint64_t pos = (uint64_t)position;
    uint64_t sz = (uint64_t)size;
    while (sz > (UINT64_MAX / 128ULL))
    {
        pos >>= 1;
        sz >>= 1;
    }
    if (sz == 0)
    {
        return 0;
    }

    uint64_t rem = pos * 100ULL;
    uint64_t step = sz;
    /* Compute sz * 64 without variable 64-bit shift (avoids __aeabi_llsl on ARMv5TE) */
    step += step;
    step += step;
    step += step;
    step += step;
    step += step;
    step += step;

    uint32_t pct = 0;
    for (uint32_t bit = 64U; bit > 0; bit >>= 1)
    {
        if (rem >= step)
        {
            rem -= step;
            pct += bit;
        }
        step >>= 1;
    }
    return (pct > 100U) ? 100U : pct;
}

static int mlv_play_xref_block_valid(
    uint32_t block_size,
    uint32_t xref_hdr_size,
    uint32_t xref_entry_size,
    uint32_t entry_count,
    uint64_t idx_guid,
    uint64_t main_guid
)
{
    if (idx_guid != main_guid)
    {
        return 0;
    }
    if (entry_count == 0 || xref_entry_size == 0)
    {
        return 0;
    }
    if (block_size < xref_hdr_size)
    {
        return 0;
    }
    if ((block_size - xref_hdr_size) / xref_entry_size < entry_count)
    {
        return 0;
    }
    return 1;
}

static int mlv_play_chunk_index_valid(uint32_t file_num, uint32_t chunk_count)
{
    return (file_num < chunk_count) ? 1 : 0;
}

static int mlv_index_entry_greater(const mlv_index_entry_t *a, const mlv_index_entry_t *b)
{
    if (a->frameTime != b->frameTime)
    {
        return a->frameTime > b->frameTime;
    }
    if (a->fileNumber != b->fileNumber)
    {
        return a->fileNumber > b->fileNumber;
    }
    return a->frameOffset > b->frameOffset;
}

static void mlv_index_sort(mlv_index_entry_t *table, uint32_t entries)
{
    if (!table || entries < 2)
    {
        return;
    }

    for (uint32_t gap = entries / 2; gap > 0; gap /= 2)
    {
        for (uint32_t i = gap; i < entries; i++)
        {
            mlv_index_entry_t tmp = table[i];
            uint32_t j = i;
            while (j >= gap && mlv_index_entry_greater(&table[j - gap], &tmp))
            {
                table[j] = table[j - gap];
                j -= gap;
            }
            table[j] = tmp;
        }
    }
}

static void *mlv_index_build_xref_block(
    const mlv_index_entry_t *table,
    uint32_t entries,
    uint32_t xref_hdr_size,
    uint32_t xref_entry_size,
    void *(*alloc_fn)(size_t),
    void (*write_hdr)(void *hdr, uint32_t block_size, uint32_t count),
    void (*write_entry)(void *dst, const mlv_index_entry_t *src)
)
{
    if (!table || entries == 0 || xref_hdr_size == 0 || xref_entry_size == 0 ||
        !alloc_fn || !write_hdr || !write_entry)
    {
        return NULL;
    }

    if (entries > (0xFFFFFFFFU - xref_hdr_size) / xref_entry_size)
    {
        return NULL;
    }

    uint32_t total_size = xref_hdr_size + entries * xref_entry_size;
    void *buf = alloc_fn((size_t)total_size);
    if (!buf)
    {
        return NULL;
    }

    memset(buf, 0, (size_t)total_size);
    write_hdr(buf, total_size, entries);

    uint8_t *dst = (uint8_t *)buf + xref_hdr_size;
    for (uint32_t i = 0; i < entries; i++)
    {
        write_entry(dst + (size_t)i * xref_entry_size, &table[i]);
    }

    return buf;
}

#endif /* _MLV_PLAY_INDEX_H_ */
