#ifndef _MLV_PLAYLIST_H_
#define _MLV_PLAYLIST_H_

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#ifndef MODULE
#include <stdlib.h>
#endif

#define MLV_PLAY_MAX_PATH    128
#define MLV_ATTR_VOLUME      0x08
#define MLV_ATTR_DIRECTORY   0x10

typedef struct
{
    char fullPath[MLV_PLAY_MAX_PATH];
    uint32_t fileSize;
    uint32_t timestamp;
} mlv_playlist_entry_t;

typedef struct
{
    uint32_t mode;
    uint32_t size;
    uint32_t timestamp;
    char name[MLV_PLAY_MAX_PATH];
} mlv_scan_entry_t;

typedef struct
{
    void *(*find_first)(const char *dir, mlv_scan_entry_t *out, void *ctx);
    int (*find_next)(void *handle, mlv_scan_entry_t *out, void *ctx);
    void (*find_close)(void *handle, void *ctx);
    int (*should_abort)(void *ctx);
    void *ctx;
} mlv_scan_ops_t;

typedef struct
{
    mlv_playlist_entry_t *entries;
    uint32_t count;
    uint32_t capacity;
    int32_t cur_idx;
    int32_t target_idx;
    int pending_switch;
} mlv_playlist_t;

/* Safe grow helper: avoids ML posix.c realloc() which copies new_size bytes from old_ptr
 * without NULL-checking malloc(). */
static void *mlv_pl_grow(void *old_ptr, size_t old_bytes, size_t new_bytes)
{
    void *new_ptr = malloc(new_bytes);
    if (!new_ptr)
    {
        return NULL;
    }
    if (old_ptr && old_bytes > 0)
    {
        memcpy(new_ptr, old_ptr, old_bytes);
        free(old_ptr);
    }
    return new_ptr;
}

static char *mlv_pl_copy_str(const char *s)
{
    size_t len = strlen(s) + 1;
    char *copy = (char *)malloc(len);
    if (copy)
    {
        memcpy(copy, s, len);
    }
    return copy;
}

static void mlv_playlist_init(mlv_playlist_t *pl)
{
    pl->entries = NULL;
    pl->count = 0;
    pl->capacity = 0;
    pl->cur_idx = -1;
    pl->target_idx = -1;
    pl->pending_switch = 0;
}

static void mlv_playlist_clear(mlv_playlist_t *pl)
{
    if (pl->entries)
    {
        free(pl->entries);
        pl->entries = NULL;
    }
    pl->count = 0;
    pl->capacity = 0;
    pl->cur_idx = -1;
    pl->target_idx = -1;
    pl->pending_switch = 0;
}

static int mlv_playlist_append(mlv_playlist_t *pl, const char *path, uint32_t size, uint32_t timestamp)
{
    size_t len = strlen(path);
    if (len == 0 || len >= MLV_PLAY_MAX_PATH)
    {
        return 0;
    }
    if (pl->count >= pl->capacity)
    {
        uint32_t new_cap = pl->capacity ? (pl->capacity * 2) : 16;
        mlv_playlist_entry_t *grown = (mlv_playlist_entry_t *)mlv_pl_grow(
            pl->entries,
            (size_t)pl->count * sizeof(mlv_playlist_entry_t),
            (size_t)new_cap * sizeof(mlv_playlist_entry_t)
        );
        if (!grown)
        {
            return 0;
        }
        pl->entries = grown;
        pl->capacity = new_cap;
    }
    mlv_playlist_entry_t *dst = &pl->entries[pl->count++];
    memcpy(dst->fullPath, path, len + 1);
    dst->fileSize = size;
    dst->timestamp = timestamp;
    return 1;
}

static int mlv_playlist_is_root_skip_dir(const char *dir, const char *name)
{
    /* Root directories have form "A:/" or "B:/" (length <= 3). */
    if (strlen(dir) > 3)
    {
        return 0;
    }
    return strcasecmp(name, "ML") == 0 ||
           strcasecmp(name, "MISC") == 0 ||
           strcasecmp(name, "System Volume Information") == 0;
}

static int mlv_playlist_is_video_name(const char *name)
{
    size_t len = strlen(name);
    if (len < 5 || name[len - 4] != '.')
    {
        return 0;
    }
    const char *ext = name + len - 3;
    return strcasecmp(ext, "MLV") == 0 || strcasecmp(ext, "RAW") == 0;
}

static int mlv_playlist_entry_cmp(const mlv_playlist_entry_t *a, const mlv_playlist_entry_t *b)
{
    if (a->timestamp < b->timestamp)
    {
        return -1;
    }
    if (a->timestamp > b->timestamp)
    {
        return 1;
    }
    return strcasecmp(a->fullPath, b->fullPath);
}

static void mlv_playlist_sort(mlv_playlist_t *pl)
{
    uint32_t n = pl->count;
    for (uint32_t gap = n / 2; gap > 0; gap /= 2)
    {
        for (uint32_t i = gap; i < n; i++)
        {
            mlv_playlist_entry_t tmp = pl->entries[i];
            uint32_t j = i;
            while (j >= gap && mlv_playlist_entry_cmp(&pl->entries[j - gap], &tmp) > 0)
            {
                pl->entries[j] = pl->entries[j - gap];
                j -= gap;
            }
            pl->entries[j] = tmp;
        }
    }
}

static int mlv_playlist_push_dir(char ***queue, uint32_t *tail, uint32_t *cap, const char *path)
{
    char *copy = mlv_pl_copy_str(path);
    if (!copy)
    {
        return 0;
    }
    if (*tail >= *cap)
    {
        uint32_t new_cap = (*cap) ? (*cap * 2) : 16;
        char **grown = (char **)mlv_pl_grow(
            *queue,
            (size_t)(*tail) * sizeof(char *),
            (size_t)new_cap * sizeof(char *)
        );
        if (!grown)
        {
            free(copy);
            return 0;
        }
        *queue = grown;
        *cap = new_cap;
    }
    (*queue)[(*tail)++] = copy;
    return 1;
}

static int mlv_playlist_scan(
    mlv_playlist_t *pl,
    const char *const *roots,
    uint32_t root_count,
    const mlv_scan_ops_t *ops)
{
    mlv_playlist_clear(pl);
    if (!roots || !ops || !ops->find_first || !ops->find_next || !ops->find_close)
    {
        return 0;
    }

    char **dir_queue = NULL;
    uint32_t q_head = 0;
    uint32_t q_tail = 0;
    uint32_t q_cap = 0;

    for (uint32_t i = 0; i < root_count; i++)
    {
        if (roots[i] && roots[i][0])
        {
            mlv_playlist_push_dir(&dir_queue, &q_tail, &q_cap, roots[i]);
        }
    }

    mlv_scan_entry_t file;
    char path_buf[MLV_PLAY_MAX_PATH];

    while (q_head < q_tail)
    {
        if (ops->should_abort && ops->should_abort(ops->ctx))
        {
            break;
        }

        char *directory = dir_queue[q_head++];
        memset(&file, 0, sizeof(file));
        void *handle = ops->find_first(directory, &file, ops->ctx);
        if (handle)
        {
            do
            {
                if (ops->should_abort && ops->should_abort(ops->ctx))
                {
                    break;
                }

                file.name[MLV_PLAY_MAX_PATH - 1] = '\0';

                /* Skip ExFAT empty entries, dotfiles, and volume labels. */
                if (file.name[0] == '\0' || file.name[0] == '.' || (file.mode & MLV_ATTR_VOLUME))
                {
                    memset(&file, 0, sizeof(file));
                    continue;
                }

                if (file.mode & MLV_ATTR_DIRECTORY)
                {
                    if (!mlv_playlist_is_root_skip_dir(directory, file.name))
                    {
                        size_t dlen = strlen(directory);
                        size_t nlen = strlen(file.name);
                        if (dlen + nlen + 2 <= sizeof(path_buf))
                        {
                            memcpy(path_buf, directory, dlen);
                            memcpy(path_buf + dlen, file.name, nlen);
                            path_buf[dlen + nlen] = '/';
                            path_buf[dlen + nlen + 1] = '\0';
                            mlv_playlist_push_dir(&dir_queue, &q_tail, &q_cap, path_buf);
                        }
                    }
                }
                else if (file.size > 0 && mlv_playlist_is_video_name(file.name))
                {
                    size_t dlen = strlen(directory);
                    size_t nlen = strlen(file.name);
                    if (dlen + nlen + 1 <= sizeof(path_buf))
                    {
                        memcpy(path_buf, directory, dlen);
                        memcpy(path_buf + dlen, file.name, nlen + 1);
                        mlv_playlist_append(pl, path_buf, file.size, file.timestamp);
                    }
                }

                memset(&file, 0, sizeof(file));
            } while (ops->find_next(handle, &file, ops->ctx) == 0);

            ops->find_close(handle, ops->ctx);
        }
        free(directory);
    }

    while (q_head < q_tail)
    {
        free(dir_queue[q_head++]);
    }

    if (dir_queue)
    {
        free(dir_queue);
    }

    if (pl->count > 1)
    {
        mlv_playlist_sort(pl);
    }

    return (int)pl->count;
}

static int32_t mlv_playlist_find_path(const mlv_playlist_t *pl, const char *path)
{
    if (!path || !path[0])
    {
        return -1;
    }
    for (uint32_t i = 0; i < pl->count; i++)
    {
        if (strcasecmp(path, pl->entries[i].fullPath) == 0)
        {
            return (int32_t)i;
        }
    }
    return -1;
}

static int32_t mlv_playlist_select_initial(
    mlv_playlist_t *pl,
    const char *preferred_path,
    uint32_t preferred_size,
    uint32_t preferred_timestamp)
{
    int32_t idx = -1;

    if (preferred_path && preferred_path[0] && preferred_size > 0)
    {
        idx = mlv_playlist_find_path(pl, preferred_path);
        if (idx < 0)
        {
            if (mlv_playlist_append(pl, preferred_path, preferred_size, preferred_timestamp))
            {
                idx = (int32_t)(pl->count - 1);
            }
        }
    }

    if (idx < 0 && pl->count > 0)
    {
        idx = (int32_t)(pl->count - 1);
    }

    pl->cur_idx = idx;
    pl->target_idx = idx;
    pl->pending_switch = 0;
    return idx;
}

static int32_t mlv_playlist_step(mlv_playlist_t *pl, int32_t delta)
{
    if (pl->count <= 1)
    {
        return pl->cur_idx;
    }
    int32_t n = (int32_t)pl->count;
    int32_t base = (pl->target_idx >= 0 && pl->target_idx < n) ? pl->target_idx
                 : ((pl->cur_idx >= 0 && pl->cur_idx < n) ? pl->cur_idx : 0);
    int32_t next = ((base + delta) % n + n) % n;
    pl->target_idx = next;
    pl->pending_switch = 1;
    return next;
}

static int32_t mlv_playlist_commit_target(mlv_playlist_t *pl)
{
    if (pl->count == 0 || pl->target_idx < 0 || (uint32_t)pl->target_idx >= pl->count)
    {
        pl->cur_idx = -1;
        pl->target_idx = -1;
        pl->pending_switch = 0;
        return -1;
    }
    pl->cur_idx = pl->target_idx;
    pl->pending_switch = 0;
    return pl->cur_idx;
}

static int32_t mlv_playlist_remove_at(mlv_playlist_t *pl, int32_t idx)
{
    if (idx < 0 || (uint32_t)idx >= pl->count)
    {
        return -1;
    }
    uint32_t u = (uint32_t)idx;
    uint32_t remaining = pl->count - u - 1;
    if (remaining > 0)
    {
        memmove(&pl->entries[u], &pl->entries[u + 1], remaining * sizeof(mlv_playlist_entry_t));
    }
    pl->count--;

    if (pl->count == 0)
    {
        pl->cur_idx = -1;
        pl->target_idx = -1;
        pl->pending_switch = 0;
        return -1;
    }

    int32_t next_idx = (u < pl->count) ? (int32_t)u : (int32_t)(pl->count - 1);
    pl->target_idx = next_idx;
    pl->pending_switch = 1;
    return next_idx;
}

#endif /* _MLV_PLAYLIST_H_ */
