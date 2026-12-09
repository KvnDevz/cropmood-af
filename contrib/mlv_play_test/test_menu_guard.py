import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
MENU_C = os.path.join(REPO, "src", "menu.c")
MODULE_C = os.path.join(REPO, "src", "module.c")
GUI_COMMON_C = os.path.join(REPO, "src", "gui-common.c")


def read_menu_c():
    with open(MENU_C, "r", encoding="utf-8", errors="replace") as f:
        return f.read()


def read_module_c():
    with open(MODULE_C, "r", encoding="utf-8", errors="replace") as f:
        return f.read()


def read_gui_common_c():
    with open(GUI_COMMON_C, "r", encoding="utf-8", errors="replace") as f:
        return f.read()


def extract_c_function(src, signature):
    start = src.index(signature)
    brace = src.index("{", start)
    depth = 0
    for i in range(brace, len(src)):
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
            if depth == 0:
                return src[brace : i + 1]
    raise AssertionError("Unbalanced braces for " + signature)


def extract_eosm_longpress_block(src):
    start_marker = "int handle_longpress_events(struct event * event)"
    start = src.index(start_marker)
    eosm_start = src.index("#ifdef CONFIG_EOSM", start)
    qset_start = src.index("#ifdef BGMT_Q_SET", eosm_start)
    return src[eosm_start:qset_start]


def extract_branch(block, start_token, end_token):
    s = block.index(start_token)
    e = block.index(end_token, s)
    return block[s:e]


class TestMenuLongpressPlayGuard(unittest.TestCase):
    def test_eosm_down_longpress_guards_play_or_qr_mode(self):
        block = extract_eosm_longpress_block(read_menu_c())
        down_if = extract_branch(block, "BGMT_PRESS_DOWN", "BGMT_UNPRESS_DOWN")
        self.assertIn("!PLAY_OR_QR_MODE", down_if)
        self.assertIn("!gui_menu_shown()", down_if)
        self.assertIn("!IS_FAKE(event)", down_if)

    def test_eosm_up_longpress_guards_play_or_qr_mode(self):
        block = extract_eosm_longpress_block(read_menu_c())
        up_if = extract_branch(block, "BGMT_PRESS_UP", "BGMT_UNPRESS_UP")
        self.assertIn("!PLAY_OR_QR_MODE", up_if)
        self.assertIn("!gui_menu_shown()", up_if)
        self.assertIn("!IS_FAKE(event)", up_if)

    def test_unpress_handlers_remain_intact(self):
        block = extract_eosm_longpress_block(read_menu_c())
        self.assertIn("int routed_by_longpress = erase_longpress.pressed;", block)
        self.assertIn("int routed_by_longpress = custom_up_longpress.pressed;", block)

    def test_module_keys_maps_eosm_q_set_in_play_mode(self):
        mod_src = read_module_c()
        translate_fn = extract_c_function(mod_src, "int module_translate_key(int key, int dest)")
        # Never unconditionally map BGMT_Q_SET in module_translate_key, or LV long-press
        # fake BGMT_Q_SET (Canon Quick Control) would be hijacked by SET shortcuts.
        self.assertNotIn("BGMT_Q_SET", translate_fn)

        handle_fn = extract_c_function(mod_src, "int handle_module_keys(struct event * event)")
        self.assertIn("#ifdef BGMT_Q_SET", handle_fn)
        self.assertIn("PLAY_OR_QR_MODE", handle_fn)
        self.assertIn("!gui_menu_shown()", handle_fn)
        self.assertIn("!IS_FAKE(event)", handle_fn)
        self.assertIn("BGMT_PRESS_SET", handle_fn)
        # Must not mutate event->param in place (Canon gallery still needs original BGMT_Q_SET)
        self.assertNotIn("event->param = BGMT_PRESS_SET", handle_fn)

    def test_slim_transition_guard_never_swallows_playback_or_menu_keys(self):
        gui_src = read_gui_common_c()
        busy_fn = extract_c_function(gui_src, "static int slim_crop_rec_transition_busy(void)")
        # Entering PLAY_MODE triggers crop_rec's PROP_LV_ACTION -> eosm_lv_guard_busy = 1,
        # which cannot clear while lv == 0. slim_crop_rec_transition_busy() must return 0
        # outside Live View so handle_slim_rec_touch_block() does not swallow all playback keys.
        self.assertIn("!lv", busy_fn)
        self.assertIn("PLAY_OR_QR_MODE", busy_fn)
        self.assertIn("MENU_MODE", busy_fn)

        touch_ctx = extract_c_function(gui_src, "static int slim_touch_lv_context_ok(void)")
        self.assertIn("!PLAY_OR_QR_MODE", touch_ctx)
        self.assertIn("!MENU_MODE", touch_ctx)

        editor_fn = extract_c_function(gui_src, "static int handle_slim_lv_editor_keys(struct event *event)")
        self.assertIn("PLAY_OR_QR_MODE", editor_fn)

        info_ctx = extract_c_function(gui_src, "static int slim_info_lp_context_ok(void)")
        self.assertIn("!PLAY_OR_QR_MODE", info_ctx)
        self.assertIn("!MENU_MODE", info_ctx)


if __name__ == "__main__":
    unittest.main()
