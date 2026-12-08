#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "mlv_play_nav.h"

static mlv_nav_state_t make_state(uint32_t osd_state, uint32_t osd_item, int zoom)
{
    mlv_nav_state_t st;
    memset(&st, 0, sizeof(st));
    st.osd_state = osd_state;
    st.osd_item = osd_item;
    st.osd_item_count = 8;
    st.zoom = zoom;
    st.zoom_x_pct = 50;
    st.zoom_y_pct = 50;
    st.force_redraw = 0;
    return st;
}

static void test_left_right_step_clip_when_osd_hidden(void)
{
    mlv_nav_state_t st = make_state(MLV_OSD_IDLE, 1, 0);

    assert(mlv_nav_handle_key(&st, MLV_KEY_LEFT) == MLV_ACT_PREV_CLIP);
    assert(st.osd_state == MLV_OSD_IDLE);
    assert(st.osd_item == 1);

    assert(mlv_nav_handle_key(&st, MLV_KEY_RIGHT) == MLV_ACT_NEXT_CLIP);
    assert(st.osd_state == MLV_OSD_IDLE);

    st.osd_state = MLV_OSD_HIDDEN;
    assert(mlv_nav_handle_key(&st, MLV_KEY_LEFT) == MLV_ACT_PREV_CLIP);
    assert(st.osd_state == MLV_OSD_HIDDEN);
    assert(mlv_nav_handle_key(&st, MLV_KEY_RIGHT) == MLV_ACT_NEXT_CLIP);
    assert(st.osd_state == MLV_OSD_HIDDEN);
}

static void test_left_right_move_cursor_when_osd_shown(void)
{
    mlv_nav_state_t st = make_state(MLV_OSD_SHOWN, 1, 0);

    assert(mlv_nav_handle_key(&st, MLV_KEY_LEFT) == MLV_ACT_NONE);
    assert(st.osd_item == 0);
    /* Clamp at 0 */
    assert(mlv_nav_handle_key(&st, MLV_KEY_LEFT) == MLV_ACT_NONE);
    assert(st.osd_item == 0);

    assert(mlv_nav_handle_key(&st, MLV_KEY_RIGHT) == MLV_ACT_NONE);
    assert(st.osd_item == 1);

    /* Move to end and clamp at 7 */
    st.osd_item = 7;
    assert(mlv_nav_handle_key(&st, MLV_KEY_RIGHT) == MLV_ACT_NONE);
    assert(st.osd_item == 7);

    /* FADEOUT wakes back to FADEIN on LEFT/RIGHT */
    st.osd_state = MLV_OSD_FADEOUT;
    assert(mlv_nav_handle_key(&st, MLV_KEY_LEFT) == MLV_ACT_NONE);
    assert(st.osd_state == MLV_OSD_FADEIN);
    assert(st.osd_item == 6);
}

static void test_wheel_does_not_lockout_arrows_or_up(void)
{
    mlv_nav_state_t st = make_state(MLV_OSD_IDLE, 1, 0);

    assert(mlv_nav_handle_key(&st, MLV_KEY_WHEEL_LEFT) == MLV_ACT_PREV_CLIP);
    assert(st.osd_state == MLV_OSD_IDLE);

    assert(mlv_nav_handle_key(&st, MLV_KEY_WHEEL_RIGHT) == MLV_ACT_NEXT_CLIP);
    assert(st.osd_state == MLV_OSD_IDLE);

    /* Immediately following LEFT still steps clips (no OSD lockout) */
    assert(mlv_nav_handle_key(&st, MLV_KEY_LEFT) == MLV_ACT_PREV_CLIP);
    assert(st.osd_state == MLV_OSD_IDLE);

    /* Immediately following UP still switches to Canon gallery */
    assert(mlv_nav_handle_key(&st, MLV_KEY_UP) == MLV_ACT_SWITCH_CANON);
    assert(st.osd_state == MLV_OSD_IDLE);
}

static void test_up_switches_canon_only_when_hidden_and_unzoomed(void)
{
    mlv_nav_state_t st = make_state(MLV_OSD_IDLE, 1, 0);
    assert(mlv_nav_handle_key(&st, MLV_KEY_UP) == MLV_ACT_SWITCH_CANON);

    st.osd_state = MLV_OSD_HIDDEN;
    assert(mlv_nav_handle_key(&st, MLV_KEY_UP) == MLV_ACT_SWITCH_CANON);

    /* When OSD is shown, UP does not switch to Canon */
    st.osd_state = MLV_OSD_SHOWN;
    assert(mlv_nav_handle_key(&st, MLV_KEY_UP) == MLV_ACT_NONE);

    /* When zoomed, UP pans zoom instead of switching to Canon */
    st.osd_state = MLV_OSD_HIDDEN;
    st.zoom = 1;
    st.zoom_y_pct = 50;
    assert(mlv_nav_handle_key(&st, MLV_KEY_UP) == MLV_ACT_ZOOM_PAN);
    assert(st.zoom_y_pct == 40);
}

static void test_down_opens_osd_when_hidden(void)
{
    mlv_nav_state_t st = make_state(MLV_OSD_IDLE, 1, 0);
    assert(mlv_nav_handle_key(&st, MLV_KEY_DOWN) == MLV_ACT_NONE);
    assert(st.osd_state == MLV_OSD_FADEIN);

    /* When zoomed, DOWN pans zoom instead of opening OSD */
    st.osd_state = MLV_OSD_HIDDEN;
    st.zoom = 1;
    st.zoom_y_pct = 50;
    assert(mlv_nav_handle_key(&st, MLV_KEY_DOWN) == MLV_ACT_ZOOM_PAN);
    assert(st.zoom_y_pct == 60);
    assert(st.osd_state == MLV_OSD_HIDDEN);
}

static void test_touch_ignored_menu_and_other_abort(void)
{
    mlv_nav_state_t st = make_state(MLV_OSD_IDLE, 1, 0);

    assert(mlv_nav_keypress_should_abort(MLV_KEY_TOUCH) == 0);
    assert(mlv_nav_keypress_should_abort(MLV_KEY_LEFT) == 0);
    assert(mlv_nav_keypress_should_abort(MLV_KEY_UP) == 0);
    assert(mlv_nav_keypress_should_abort(MLV_KEY_DOWN) == 0);
    assert(mlv_nav_keypress_should_abort(MLV_KEY_WHEEL_LEFT) == 0);
    assert(mlv_nav_keypress_should_abort(MLV_KEY_MENU) == 1);
    assert(mlv_nav_keypress_should_abort(MLV_KEY_OTHER) == 1);

    assert(mlv_nav_handle_key(&st, MLV_KEY_TOUCH) == MLV_ACT_NONE);
    assert(mlv_nav_handle_key(&st, MLV_KEY_MENU) == MLV_ACT_ABORT_LV);

    /* Also check SET, PLAY, TRASH, INFO, Q, ZOOMIN */
    assert(mlv_nav_handle_key(&st, MLV_KEY_PLAY) == MLV_ACT_TOGGLE_PAUSE);
    assert(mlv_nav_handle_key(&st, MLV_KEY_TRASH) == MLV_ACT_DELETE_ARM);
    assert(mlv_nav_handle_key(&st, MLV_KEY_INFO) == MLV_ACT_TOGGLE_INFO);
    assert(mlv_nav_handle_key(&st, MLV_KEY_SET) == MLV_ACT_NONE);
    assert(st.osd_state == MLV_OSD_FADEIN);
    assert(mlv_nav_handle_key(&st, MLV_KEY_SET) == MLV_ACT_OSD_EXEC);
    assert(mlv_nav_handle_key(&st, MLV_KEY_Q) == MLV_ACT_NONE);
    assert(st.osd_state == MLV_OSD_FADEOUT);
    assert(mlv_nav_handle_key(&st, MLV_KEY_ZOOMIN) == MLV_ACT_ZOOM_CYCLE);
    assert(st.zoom == 1);
    assert(st.osd_state == MLV_OSD_HIDDEN);
}

static void test_osd_format_with_eight_items_and_delete_countdown_fits_safely(void)
{
    const char *labels[8] = {
        "<<", "||", ">>", "color", "all", "Canon", "[delete? 5s]", "Exit"
    };
    char line[MLV_PLAY_OSD_LINE_SIZE];
    char sel[32];
    uint32_t prefix_chars = 0;

    size_t len = mlv_nav_format_osd_line(
        line, sizeof(line),
        sel, sizeof(sel),
        &prefix_chars,
        labels, 8, 5
    );

    assert(len == strlen(line));
    assert(len < MLV_PLAY_OSD_LINE_SIZE);
    assert(strstr(line, "Canon") != NULL);
    assert(strstr(line, "[delete? 5s]") != NULL);
    assert(strcmp(sel, "Canon") == 0);
    assert(strncmp(line + prefix_chars, " Canon ", 7) == 0);

    /* Tiny buffer truncates safely without overflow */
    char tiny[16];
    memset(tiny, 0x5A, sizeof(tiny));
    size_t tiny_len = mlv_nav_format_osd_line(
        tiny, sizeof(tiny),
        sel, sizeof(sel),
        &prefix_chars,
        labels, 8, 5
    );
    assert(tiny_len < sizeof(tiny));
    assert(tiny[sizeof(tiny) - 1] == '\0' || strlen(tiny) == tiny_len);
    assert(strlen(tiny) == tiny_len);
    assert(strcmp(sel, "Canon") == 0);
}

static void test_osd_idle_constant_is_3000(void)
{
    assert(MLV_PLAY_OSD_IDLE_MS == 3000);
}

static void test_delete_countdown_no_unsigned_underflow(void)
{
    /* Disarmed */
    assert(mlv_nav_delete_countdown_sec(0, 5000, 5000) == 0);
    /* Active countdown */
    assert(mlv_nav_delete_countdown_sec(1000, 1000, 5000) == 5);
    assert(mlv_nav_delete_countdown_sec(1000, 2000, 5000) == 4);
    assert(mlv_nav_delete_countdown_sec(1000, 5999, 5000) == 1);
    /* Exact boundary and past-expiry must return 0 (no unsigned underflow!) */
    assert(mlv_nav_delete_countdown_sec(1000, 6000, 5000) == 0);
    assert(mlv_nav_delete_countdown_sec(1000, 6001, 5000) == 0);
    assert(mlv_nav_delete_countdown_sec(1000, 60000, 5000) == 0);
    /* Safe across uint32_t clock rollover */
    assert(mlv_nav_delete_countdown_sec(0xFFFFFF00U, 0x00000100U, 5000) == 5);
    assert(mlv_nav_delete_countdown_sec(0xFFFFFF00U, 0x00002000U, 5000) == 0);
}

int main(void)
{
    test_left_right_step_clip_when_osd_hidden();
    test_left_right_move_cursor_when_osd_shown();
    test_wheel_does_not_lockout_arrows_or_up();
    test_up_switches_canon_only_when_hidden_and_unzoomed();
    test_down_opens_osd_when_hidden();
    test_touch_ignored_menu_and_other_abort();
    test_osd_format_with_eight_items_and_delete_countdown_fits_safely();
    test_osd_idle_constant_is_3000();
    test_delete_countdown_no_unsigned_underflow();
    printf("All 9 nav tests passed.\n");
    return 0;
}
