import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
MLV_PLAY_DIR = REPO_ROOT / "modules" / "mlv_play"
MLV_PLAY_C = MLV_PLAY_DIR / "mlv_play.c"


def extract_function_body(src: str, signature_regex: str) -> str:
    m = re.search(signature_regex, src, re.MULTILINE)
    if not m:
        raise AssertionError(f"Could not find function matching: {signature_regex}")
    brace_start = src.index("{", m.end())
    depth = 0
    for i in range(brace_start, len(src)):
        ch = src[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return src[brace_start : i + 1]
    raise AssertionError(f"Unbalanced braces for: {signature_regex}")


class TestMlvPlayIntegration(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.src = MLV_PLAY_C.read_text(encoding="utf-8", errors="replace")

    def test_includes_new_core_headers(self) -> None:
        self.assertIn('#include "mlv_playlist.h"', self.src)
        self.assertIn('#include "mlv_play_nav.h"', self.src)
        self.assertIn('#include "mlv_play_index.h"', self.src)

    def test_wavi_block_stack_overflow_fixed(self) -> None:
        body = extract_function_body(self.src, r"static void mlv_play_mlv\s*\([^)]*\)")
        self.assertIn("mlv_wavi_hdr_t wavi_block;", body)
        self.assertIn("memset(&wavi_block, 0x00, sizeof(mlv_wavi_hdr_t));", body)
        self.assertNotIn("mlv_rtci_hdr_t wavi_block", body)
        self.assertNotIn("memset(&wavi_block, 0x00, sizeof(mlv_rawi_hdr_t))", body)

    def test_memory_and_pointer_fixes_present(self) -> None:
        close_chunks = extract_function_body(self.src, r"static void mlv_play_close_chunks\s*\([^)]*\)")
        self.assertIn("free(chunk_files);", close_chunks)

        load_chunks = extract_function_body(self.src, r"static FILE \*\*mlv_play_load_chunks\s*\([^)]*\)")
        self.assertNotIn("realloc(", load_chunks)

        play_raw = extract_function_body(self.src, r"static void mlv_play_raw\s*\([^)]*\)")
        self.assertIn("buffer->frameBufferAligned", play_raw)
        self.assertIn("msg_queue_post(mlv_play_queue_empty", play_raw)

        enter_pb = extract_function_body(self.src, r"static void mlv_play_enter_playback\s*\([^)]*\)")
        self.assertTrue(
            "calloc(1, sizeof(frame_buf_t))" in enter_pb
            or "memset(buffer, 0" in enter_pb,
            "mlv_play_enter_playback must zero-initialize frame_buf_t",
        )

        play_mlv = extract_function_body(self.src, r"static void mlv_play_mlv\s*\([^)]*\)")
        self.assertIn("mlv_play_chunk_index_valid", play_mlv)
        self.assertRegex(play_mlv, r"frame_size\s*==\s*0")
        self.assertRegex(
            play_mlv,
            r"if\s*\(\s*mlv_play_should_stop\s*\(\s*\)\s*\)\s*\{[^}]*msg_queue_post\s*\(\s*mlv_play_queue_empty[^}]*break\s*;",
        )
        self.assertNotIn("raw_capture_info.binning_y", play_mlv)
        self.assertNotIn("raw_capture_info.binning_x", play_mlv)

        build_idx = extract_function_body(
            self.src, r"static mlv_xref_hdr_t \*mlv_play_build_index\s*\([^)]*\)"
        )
        self.assertIn("free(frame_xref_table)", build_idx)
        self.assertIn("mlv_play_calc_pct", build_idx)
        self.assertIn("mlv_index_build_xref_block", build_idx)

    def test_canon_gallery_switch_and_clean_shutdown(self) -> None:
        self.assertIn("&mlv_play_osd_canon", self.src)

        keypress = extract_function_body(
            self.src, r"static unsigned int mlv_play_keypress_cbr\s*\([^)]*\)"
        )
        self.assertIn("MODULE_KEY_TOUCH_1_FINGER", keypress)
        self.assertIn("MODULE_KEY_UNTOUCH_1_FINGER", keypress)
        self.assertIn("MODULE_KEY_TOUCH_2_FINGER", keypress)
        self.assertIn("MODULE_KEY_UNTOUCH_2_FINGER", keypress)
        self.assertRegex(
            keypress,
            r"case\s+MODULE_KEY_MENU\s*:[^;]*mlv_play_render_abort\s*=\s*1\s*;",
        )

        leave_pb = extract_function_body(
            self.src, r"static void mlv_play_leave_playback\s*\(\s*int\s+stay_in_canon_play\s*\)"
        )
        self.assertIn("mlv_play_osd_running", leave_pb)
        self.assertIn("raw_set_dirty()", leave_pb)
        self.assertIn("stay_in_canon_play", leave_pb)
        self.assertIn("canon_gui_enable_front_buffer(1)", leave_pb)

        render_task = extract_function_body(
            self.src, r"static void mlv_play_render_task\s*\([^)]*\)"
        )
        self.assertIn("mlv_play_render_flush", render_task)

    def test_no_camera_specific_macros_in_mlv_play(self) -> None:
        for path in sorted(MLV_PLAY_DIR.glob("*.[ch]")):
            text = path.read_text(encoding="utf-8", errors="replace")
            self.assertNotIn("CONFIG_EOSM", text, f"Found CONFIG_EOSM in {path.name}")
            self.assertNotIn("CONFIG_SLIM_MENUS", text, f"Found CONFIG_SLIM_MENUS in {path.name}")

    def test_old_msg_queue_playlist_removed(self) -> None:
        self.assertNotIn("mlv_playlist_scan_queue", self.src)
        self.assertNotIn("mlv_playlist_queue", self.src)

    def test_headers_guard_libc_under_module(self) -> None:
        for hdr in ("mlv_playlist.h", "mlv_play_nav.h", "mlv_play_index.h"):
            text = (MLV_PLAY_DIR / hdr).read_text(encoding="utf-8", errors="replace")
            # stdlib.h / stdio.h must not appear unguarded (dryos.h / mem.h redirects malloc/free)
            lines = text.splitlines()
            in_ifndef_module = False
            for line in lines:
                stripped = line.strip()
                if stripped.startswith("#ifndef MODULE") or stripped.startswith("#if !defined(MODULE)"):
                    in_ifndef_module = True
                elif stripped.startswith("#endif"):
                    in_ifndef_module = False
                if stripped in ("#include <stdlib.h>", "#include <stdio.h>"):
                    self.assertTrue(
                        in_ifndef_module,
                        f"{hdr} includes {stripped} without #ifndef MODULE guard",
                    )

    def test_delete_countdown_and_force_redraw_reset(self) -> None:
        osd_del = extract_function_body(
            self.src, r"static void mlv_play_osd_delete\s*\([^)]*\)"
        )
        self.assertIn("mlv_nav_delete_countdown_sec", osd_del)
        self.assertNotIn("(max_time - time_passed) / 1000", osd_del)

        osd_task = extract_function_body(
            self.src, r"static void mlv_play_osd_task\s*\([^)]*\)"
        )
        self.assertIn("mlv_play_osd_force_redraw = 0;", osd_task)

        play_task = extract_function_body(
            self.src, r"static void mlv_play_task\s*\([^)]*\)"
        )
        self.assertGreaterEqual(
            play_task.count("mlv_play_osd_force_redraw = 0;"),
            2,
            "mlv_play_task must reset mlv_play_osd_force_redraw on both early exit and cleanup",
        )

    def test_keypress_active_guard_and_no_strrchr(self) -> None:
        keypress = extract_function_body(
            self.src, r"static unsigned int mlv_play_keypress_cbr\s*\([^)]*\)"
        )
        self.assertIn("mlv_play_active", keypress)
        self.assertRegex(
            keypress,
            r"else\s+if\s*\(\s*mlv_play_active\s*\)",
            "mlv_play_keypress_cbr must guard startup/scan/exit window via mlv_play_active",
        )
        # During mlv_play_active && !mlv_play_rendering, internal Canon events (key == 0) must pass through
        self.assertRegex(
            keypress,
            r"else\s+if\s*\(\s*mlv_play_active\s*\)\s*\{[^}]*if\s*\(\s*key\s*==\s*0\s*\)\s*\{[^}]*return\s+1\s*;",
        )
        self.assertNotIn("strrchr(", self.src, "Avoid implicit tcc dependency on strrchr")

    def test_no_variable_64bit_shift_in_index_helper(self) -> None:
        idx_src = (MLV_PLAY_DIR / "mlv_play_index.h").read_text(encoding="utf-8", errors="replace")
        # ARMv5TE GCC 5.4 emits __aeabi_llsl (not exported in EOSM_202.sym) for variable 64-bit shifts
        self.assertNotRegex(
            idx_src,
            r"\bsz\s*<<\s*[a-zA-Z_]",
            "Variable 64-bit left shift emits __aeabi_llsl on ARMv5TE",
        )

    def test_no_blocking_zero_timeout_msg_queue_receive(self) -> None:
        # In DryOS, msg_queue_receive(q, &buf, 0) blocks FOREVER (not non-blocking poll!).
        self.assertNotRegex(
            self.src,
            r"msg_queue_receive\s*\([^;]*,\s*0\s*\)",
            "msg_queue_receive(..., 0) blocks forever in DryOS and deadlocks playback/clip switches",
        )

        render_task = extract_function_body(
            self.src, r"static void mlv_play_render_task\s*\([^)]*\)"
        )
        self.assertIn("msg_queue_count(mlv_play_queue_render", render_task)

        osd_task = extract_function_body(
            self.src, r"static void mlv_play_osd_task\s*\([^)]*\)"
        )
        self.assertRegex(
            osd_task,
            r"if\s*\(\s*timeout\s*==\s*0\s*\)",
            "mlv_play_osd_task must clamp timeout >= 1 so msg_queue_receive never receives 0",
        )

    def test_osd_draw_uses_bmp_lock_and_resets_line(self) -> None:
        osd_draw = extract_function_body(
            self.src, r"static uint32_t mlv_play_osd_draw\s*\([^)]*\)"
        )
        self.assertIn("BMP_LOCK", osd_draw)
        self.assertNotRegex(
            osd_draw,
            r"BMP_LOCK\s*\([^;]*\breturn\b",
            "Must never return from inside BMP_LOCK",
        )

        osd_task = extract_function_body(
            self.src, r"static void mlv_play_osd_task\s*\([^)]*\)"
        )
        self.assertIn("mlv_play_osd_line[0] = '\\0';", osd_task)


if __name__ == "__main__":
    unittest.main()
