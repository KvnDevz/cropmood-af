#ifndef _MLV_PLAY_NAV_H_
#define _MLV_PLAY_NAV_H_

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define MLV_PLAY_OSD_IDLE_MS   3000
#define MLV_PLAY_OSD_LINE_SIZE 128

enum mlv_osd_state
{
    MLV_OSD_IDLE    = 0,
    MLV_OSD_FADEIN  = 1,
    MLV_OSD_FADEOUT = 2,
    MLV_OSD_SHOWN   = 3,
    MLV_OSD_HIDDEN  = 4
};

enum mlv_nav_action
{
    MLV_ACT_NONE = 0,
    MLV_ACT_PREV_CLIP,
    MLV_ACT_NEXT_CLIP,
    MLV_ACT_TOGGLE_PAUSE,
    MLV_ACT_TOGGLE_INFO,
    MLV_ACT_SWITCH_CANON,
    MLV_ACT_ABORT_LV,
    MLV_ACT_DELETE_ARM,
    MLV_ACT_OSD_EXEC,
    MLV_ACT_ZOOM_CYCLE,
    MLV_ACT_ZOOM_PAN
};

enum mlv_nav_key
{
    MLV_KEY_NONE = 0,
    MLV_KEY_SET,
    MLV_KEY_JOY_CENTER,
    MLV_KEY_LEFT,
    MLV_KEY_RIGHT,
    MLV_KEY_UP,
    MLV_KEY_DOWN,
    MLV_KEY_WHEEL_LEFT,
    MLV_KEY_WHEEL_RIGHT,
    MLV_KEY_WHEEL_UP,
    MLV_KEY_WHEEL_DOWN,
    MLV_KEY_PLAY,
    MLV_KEY_INFO,
    MLV_KEY_Q,
    MLV_KEY_PICSTYLE,
    MLV_KEY_TRASH,
    MLV_KEY_MENU,
    MLV_KEY_ZOOMIN,
    MLV_KEY_TOUCH,
    MLV_KEY_OTHER
};

typedef struct
{
    uint32_t osd_state;
    uint32_t osd_item;
    uint32_t osd_item_count;
    int zoom;
    int zoom_x_pct;
    int zoom_y_pct;
    uint32_t force_redraw;
} mlv_nav_state_t;

static int mlv_nav_osd_is_visible(uint32_t osd_state)
{
    return (osd_state == MLV_OSD_SHOWN ||
            osd_state == MLV_OSD_FADEIN ||
            osd_state == MLV_OSD_FADEOUT);
}

static int mlv_nav_osd_is_hidden(uint32_t osd_state)
{
    return (osd_state == MLV_OSD_IDLE ||
            osd_state == MLV_OSD_HIDDEN);
}

static int mlv_nav_keypress_should_abort(enum mlv_nav_key key)
{
    if (key == MLV_KEY_MENU || key == MLV_KEY_OTHER)
    {
        return 1;
    }
    return 0;
}

static enum mlv_nav_action mlv_nav_handle_key(mlv_nav_state_t *st, enum mlv_nav_key key)
{
    if (!st)
    {
        return MLV_ACT_NONE;
    }

    switch (key)
    {
        case MLV_KEY_WHEEL_LEFT:
            /* Keep OSD state unchanged to avoid 3s arrow/UP lockout on EOS M */
            return MLV_ACT_PREV_CLIP;

        case MLV_KEY_WHEEL_RIGHT:
            /* Keep OSD state unchanged to avoid 3s arrow/UP lockout on EOS M */
            return MLV_ACT_NEXT_CLIP;

        case MLV_KEY_WHEEL_UP:
            if (!st->zoom && mlv_nav_osd_is_visible(st->osd_state))
            {
                if (st->osd_state == MLV_OSD_FADEOUT)
                {
                    st->osd_state = MLV_OSD_FADEIN;
                }
                if (st->osd_item > 0)
                {
                    st->osd_item--;
                }
            }
            return MLV_ACT_NONE;

        case MLV_KEY_WHEEL_DOWN:
            if (!st->zoom && mlv_nav_osd_is_visible(st->osd_state))
            {
                if (st->osd_state == MLV_OSD_FADEOUT)
                {
                    st->osd_state = MLV_OSD_FADEIN;
                }
                if (st->osd_item_count > 0 && st->osd_item + 1 < st->osd_item_count)
                {
                    st->osd_item++;
                }
            }
            return MLV_ACT_NONE;

        case MLV_KEY_LEFT:
            if (st->zoom > 0)
            {
                st->zoom_x_pct = (st->zoom_x_pct > 10) ? (st->zoom_x_pct - 10) : 0;
                return MLV_ACT_ZOOM_PAN;
            }
            if (mlv_nav_osd_is_visible(st->osd_state))
            {
                if (st->osd_state == MLV_OSD_FADEOUT)
                {
                    st->osd_state = MLV_OSD_FADEIN;
                }
                if (st->osd_item > 0)
                {
                    st->osd_item--;
                }
                return MLV_ACT_NONE;
            }
            return MLV_ACT_PREV_CLIP;

        case MLV_KEY_RIGHT:
            if (st->zoom > 0)
            {
                st->zoom_x_pct = (st->zoom_x_pct < 90) ? (st->zoom_x_pct + 10) : 100;
                return MLV_ACT_ZOOM_PAN;
            }
            if (mlv_nav_osd_is_visible(st->osd_state))
            {
                if (st->osd_state == MLV_OSD_FADEOUT)
                {
                    st->osd_state = MLV_OSD_FADEIN;
                }
                if (st->osd_item_count > 0 && st->osd_item + 1 < st->osd_item_count)
                {
                    st->osd_item++;
                }
                return MLV_ACT_NONE;
            }
            return MLV_ACT_NEXT_CLIP;

        case MLV_KEY_UP:
            if (st->zoom > 0)
            {
                st->zoom_y_pct = (st->zoom_y_pct > 10) ? (st->zoom_y_pct - 10) : 0;
                return MLV_ACT_ZOOM_PAN;
            }
            if (mlv_nav_osd_is_hidden(st->osd_state))
            {
                return MLV_ACT_SWITCH_CANON;
            }
            return MLV_ACT_NONE;

        case MLV_KEY_DOWN:
            if (st->zoom > 0)
            {
                st->zoom_y_pct = (st->zoom_y_pct < 90) ? (st->zoom_y_pct + 10) : 100;
                return MLV_ACT_ZOOM_PAN;
            }
            if (mlv_nav_osd_is_hidden(st->osd_state))
            {
                st->osd_state = MLV_OSD_FADEIN;
            }
            return MLV_ACT_NONE;

        case MLV_KEY_SET:
        case MLV_KEY_JOY_CENTER:
            if (st->zoom > 0)
            {
                return MLV_ACT_NONE;
            }
            if (mlv_nav_osd_is_hidden(st->osd_state))
            {
                st->osd_state = MLV_OSD_FADEIN;
                return MLV_ACT_NONE;
            }
            if (st->osd_state == MLV_OSD_FADEOUT)
            {
                st->osd_state = MLV_OSD_FADEIN;
            }
            return MLV_ACT_OSD_EXEC;

        case MLV_KEY_PLAY:
            return MLV_ACT_TOGGLE_PAUSE;

        case MLV_KEY_TRASH:
            return MLV_ACT_DELETE_ARM;

        case MLV_KEY_INFO:
            if (!st->zoom && mlv_nav_osd_is_hidden(st->osd_state))
            {
                return MLV_ACT_TOGGLE_INFO;
            }
            return MLV_ACT_NONE;

        case MLV_KEY_Q:
        case MLV_KEY_PICSTYLE:
            if (st->zoom > 0)
            {
                return MLV_ACT_NONE;
            }
            if (st->osd_state == MLV_OSD_SHOWN || st->osd_state == MLV_OSD_FADEIN)
            {
                if (!st->force_redraw)
                {
                    st->osd_state = MLV_OSD_FADEOUT;
                }
            }
            else
            {
                st->osd_state = MLV_OSD_FADEIN;
            }
            return MLV_ACT_NONE;

        case MLV_KEY_MENU:
            return MLV_ACT_ABORT_LV;

        case MLV_KEY_ZOOMIN:
            st->osd_state = MLV_OSD_HIDDEN;
            st->zoom = (st->zoom + 1) % 4;
            return MLV_ACT_ZOOM_CYCLE;

        case MLV_KEY_TOUCH:
        case MLV_KEY_NONE:
        case MLV_KEY_OTHER:
        default:
            return MLV_ACT_NONE;
    }
}

static size_t mlv_nav_append_str(char *out, size_t out_size, size_t pos, const char *s)
{
    if (!out || out_size == 0 || !s)
    {
        return pos;
    }
    while (*s != '\0' && pos + 1 < out_size)
    {
        out[pos++] = *s++;
    }
    out[pos] = '\0';
    return pos;
}

static size_t mlv_nav_format_osd_line(
    char *out,
    size_t out_size,
    char *sel_out,
    size_t sel_size,
    uint32_t *sel_prefix_chars,
    const char *const *labels,
    uint32_t count,
    uint32_t selected_idx
)
{
    size_t pos = 0;

    if (sel_out && sel_size > 0)
    {
        sel_out[0] = '\0';
    }
    if (sel_prefix_chars)
    {
        *sel_prefix_chars = 0;
    }
    if (!out || out_size == 0)
    {
        return 0;
    }
    out[0] = '\0';
    if (!labels)
    {
        return 0;
    }

    for (uint32_t i = 0; i < count; i++)
    {
        const char *lbl = labels[i] ? labels[i] : "";
        if (i == selected_idx)
        {
            if (sel_prefix_chars)
            {
                *sel_prefix_chars = (uint32_t)pos;
            }
            if (sel_out && sel_size > 0)
            {
                mlv_nav_append_str(sel_out, sel_size, 0, lbl);
            }
        }
        pos = mlv_nav_append_str(out, out_size, pos, " ");
        pos = mlv_nav_append_str(out, out_size, pos, lbl);
        pos = mlv_nav_append_str(out, out_size, pos, " ");
    }

    return pos;
}

static uint32_t mlv_nav_delete_countdown_sec(uint32_t armed_at_ms, uint32_t now_ms, uint32_t max_ms)
{
    if (armed_at_ms == 0 || max_ms == 0)
    {
        return 0;
    }
    uint32_t elapsed = now_ms - armed_at_ms;
    if (elapsed >= max_ms)
    {
        return 0;
    }
    return (max_ms - elapsed + 999U) / 1000U;
}

#endif /* _MLV_PLAY_NAV_H_ */
