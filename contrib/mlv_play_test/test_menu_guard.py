import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
MENU_C = os.path.join(REPO, "src", "menu.c")


def read_menu_c():
    with open(MENU_C, "r", encoding="utf-8", errors="replace") as f:
        return f.read()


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


if __name__ == "__main__":
    unittest.main()
