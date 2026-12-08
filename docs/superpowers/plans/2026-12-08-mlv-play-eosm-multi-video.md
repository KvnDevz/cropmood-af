# EOS M Multi-Video RAW Playback & Canon Gallery Switching Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fix all EOS M RAW playback bugs so pressing the media button (`PLAY`) lets the user browse and play all `.MLV`/`.RAW` clips reliably with Left/Right/wheel without triggering the ML hold ring, and switch cleanly to Canon's native gallery for `.MOV`/`.JPG`/`.CR2` media.

**Architecture:** Guard EOS M UP/DOWN long-press indicators against `PLAY_OR_QR_MODE` in `src/menu.c`. Decompose the pure playlist scanner/sorter/navigator, OSD key state machine, and MLV index validation/math into three portable C99 headers (`modules/mlv_play/mlv_playlist.h`, `mlv_play_nav.h`, `mlv_play_index.h`) included directly by `modules/mlv_play/mlv_play.c` (no Makefile changes or new `.mo` symbol exports), then wire them into `mlv_play.c` alongside the stack-overflow, leak, render-flush, and Canon-gallery transition fixes. Verify every component with compiled C unit tests and firmware-invariant tests via `python contrib/mlv_play_test/run_tests.py`.

**Tech Stack:** C (GNU99 / ARM GCC 5.4 for Canon EOS M firmware; MSVC `cl.exe` or `gcc`/`clang` for host C unit tests), Python 3 stdlib (test runner & firmware invariant checks).

**Spec:** `docs/superpowers/specs/2026-12-08-mlv-play-eosm-multi-video-design.md`

## Global Constraints

- `modules/mlv_play/*.h` and `modules/mlv_play/mlv_play.c` compile against `platform/all` without `CONFIG_EOSM` or `CONFIG_SLIM_MENUS` — never guard module code with camera-specific macros.
- `modules/mlv_play/mlv_play.c` may only reference symbols exported in `EOSM_202.sym` (confirmed: `strcasecmp`, `raw_set_dirty`, `canon_gui_enable_front_buffer`, `is_play_mode`, `enter_play_mode`, `exit_play_qr_mode`, `FIO_*`, `malloc`/`calloc`/`realloc`/`free`, `fio_malloc`/`fio_free`, `msg_queue_*`, `create_named_semaphore`/`take_semaphore`/`give_semaphore`).
- All firmware C code must be strict C99/GNU99 compatible with `gcc-arm-none-eabi-5_4-2016q3` AND portable to host C compilers (no GCC-only statement expressions or VLAs inside the tested headers).
- DryOS tasks in `mlv_play` run on 16 KB (`0x4000`) stacks — keep large buffers off the stack and free all heap allocations on every normal and error exit path.
- Never alter long-press ML menu opening (`DOWN` / `UP`) outside `PLAY_OR_QR_MODE`, never leave `mlv_play_osd_task` running after exit, and always respect `ml_shutdown_requested` in wait loops.

## Review Focus

- **ExFAT empty entry with stale `ATTR_DIRECTORY` bit (`name[0] == '\0'`, `mode = 0x10`)** — must be skipped without enqueuing `"B://"` or looping infinitely (pinned in Task 2).
- **Case mismatch or unscanned path for `raw_movie_filename`** (e.g., `B:/DCIM/100CANON/M08-2239.MLV` vs `B:/dcim/100canon/M08-2239.mlv`, or file outside scanned folders) — must match case-insensitively without duplicating, or append cleanly so Prev/Next reach all other clips (pinned in Task 2).
- **Deleting the last remaining clip in `mlv_play`** — must leave `entries == 0` and return `-1` so playback aborts cleanly without indexing out of bounds (pinned in Task 2).
- **Turning the rear scroll wheel (`WHEEL_LEFT`) immediately before tapping `PRESS_LEFT` or `PRESS_UP`** — wheel must keep the OSD hidden so arrows still step clips and `UP` still switches to Canon gallery (pinned in Task 3).
- **Corrupt/stale `.IDX` file (0 entries, truncated block, mismatched `fileGuid`, out-of-range `fileNumber`) or `< 1000`-byte `.MLV` file** — must reject corrupt `.IDX` for rebuild, never divide by zero in progress math, and reject out-of-range chunk numbers safely (pinned in Task 4).

---

## File Structure

- Modify: `src/menu.c:7749-7807` — add `!PLAY_OR_QR_MODE` guard to EOS M `erase_longpress` and `custom_up_longpress`.
- Create: `modules/mlv_play/mlv_playlist.h` — ExFAT-safe dynamic BFS playlist scanner, chronological sorter, case-insensitive lookup, fallback insertion, wrap-around rapid-click navigation, and delete helper.
- Create: `modules/mlv_play/mlv_play_nav.h` — pure EOS M key routing, OSD state transitions (`3000` ms idle, wheel keeps OSD hidden, Left/Right clip nav when hidden, Up→Canon gallery, Down→OSD, Menu→exit, touch safely ignored), and bounded OSD bar formatter (`char[128]`).
- Create: `modules/mlv_play/mlv_play_index.h` — safe index progress percent calculation (no div-by-zero), `.IDX` header/entry/GUID validation, in-memory `frame_xref_t` → `mlv_xref_hdr_t` builder, and chunk bounds checker.
- Modify: `modules/mlv_play/mlv_play.c` — integrate the three headers; fix `wavi_block` stack overflow, `frame_xref_table` & `chunk_files` leaks, `mlv_play_raw` `frameBufferAligned`, full render-queue stop `break`, `mlv_play_render_flush` handshake, `mlv_play_osd_running` shutdown wait, `raw_set_dirty()`, `[idx/total]` info overlay, and Canon native gallery transitions (0-RAW instant fallthrough + active-RAW switch).
- Create: `contrib/mlv_play_test/run_tests.py` — cross-platform runner (auto-detects MSVC `cl.exe` via `vcvars64.bat`, `gcc`, or `clang` for C tests, plus Python `unittest` suites).
- Create: `contrib/mlv_play_test/test_menu_guard.py` — verifies `src/menu.c` EOS M long-press guards.
- Create: `contrib/mlv_play_test/test_playlist.c` — host C unit tests for `modules/mlv_play/mlv_playlist.h`.
- Create: `contrib/mlv_play_test/test_nav.c` — host C unit tests for `modules/mlv_play/mlv_play_nav.h`.
- Create: `contrib/mlv_play_test/test_index.c` — host C unit tests for `modules/mlv_play/mlv_play_index.h`.
- Create: `contrib/mlv_play_test/test_mlv_play_integration.py` — firmware invariant & static regression checks on `modules/mlv_play/mlv_play.c` (stack overflow, leaks, module-build portability, symbol checks, Canon switch lifecycle).

---

### Task 1: Guard EOS M Long-Press Ring in Playback Mode (`src/menu.c`)

**Files:**
- Modify: `src/menu.c:7749-7807`
- Create: `contrib/mlv_play_test/run_tests.py`
- Create: `contrib/mlv_play_test/test_menu_guard.py`

**Interfaces:**
- Consumes: `PLAY_OR_QR_MODE` macro (`src/gui-common.h:207`), `gui_menu_shown()`, `IS_FAKE(event)` in `src/menu.c`.
- Produces: `contrib/mlv_play_test/run_tests.py` runner used by all subsequent tasks (runs Python `test_*.py` suites and compiles/runs any `test_*.c` files present in `contrib/mlv_play_test/`).

- [ ] **Step 1: Create `contrib/mlv_play_test/run_tests.py` and failing test `contrib/mlv_play_test/test_menu_guard.py`**

`run_tests.py` discovers and runs all `test_*.py` files via `unittest`, and for each `test_*.c` file compiles it into a temp directory using `cl.exe` (via Visual Studio `vcvars64.bat` when on Windows) or `gcc`/`clang`, runs the compiled binary, and exits non-zero on any failure.

In `test_menu_guard.py`, parse `handle_longpress_events` in `src/menu.c` and assert:
```python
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
```

- [ ] **Step 2: Run test runner to verify tests fail before editing `src/menu.c`**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: FAIL on `test_eosm_down_longpress_guards_play_or_qr_mode` and `test_eosm_up_longpress_guards_play_or_qr_mode` (`'!PLAY_OR_QR_MODE' not found`).

- [ ] **Step 3: Add `!PLAY_OR_QR_MODE` guard to `erase_longpress` and `custom_up_longpress` in `src/menu.c:7751-7798`**

Change both `if (!gui_menu_shown() && !IS_FAKE(event))` checks inside `#ifdef CONFIG_EOSM` (`BGMT_PRESS_DOWN` at line 7753 and `BGMT_PRESS_UP` at line 7779) to `if (!gui_menu_shown() && !PLAY_OR_QR_MODE && !IS_FAKE(event))`. Leave `BGMT_UNPRESS_DOWN`, `BGMT_UNPRESS_UP`, and `BGMT_Q_SET` unchanged.

- [ ] **Step 4: Run tests to verify they pass**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: PASS (`test_menu_guard.py` 3/3 passed).

- [ ] **Step 5: Commit**

```bash
git add src/menu.c contrib/mlv_play_test/run_tests.py contrib/mlv_play_test/test_menu_guard.py
git commit -m "menu: disable EOS M UP/DOWN long-press ring during PLAY/QR mode"
```

---

### Task 2: ExFAT-Safe, Sorted, Wrap-Around Playlist Engine (`modules/mlv_play/mlv_playlist.h`)

**Files:**
- Create: `modules/mlv_play/mlv_playlist.h`
- Create: `contrib/mlv_play_test/test_playlist.c`

**Interfaces:**
- Consumes: Standard `<stdint.h>`, `<stddef.h>`, `<stdlib.h>`, `<string.h>`, `<stdio.h>`, `strcasecmp` (mapped to `_stricmp` in MSVC host test before include).
- Produces (all `static` functions/types in `modules/mlv_play/mlv_playlist.h`):
  - `#define MLV_PLAY_MAX_PATH 128`
  - `#define MLV_ATTR_VOLUME 0x08`
  - `#define MLV_ATTR_DIRECTORY 0x10`
  - `typedef struct { char fullPath[MLV_PLAY_MAX_PATH]; uint32_t fileSize; uint32_t timestamp; } mlv_playlist_entry_t;`
  - `typedef struct { uint32_t mode; uint32_t size; uint32_t timestamp; char name[MLV_PLAY_MAX_PATH]; } mlv_scan_entry_t;`
  - `typedef struct { void *(*find_first)(const char *dir, mlv_scan_entry_t *out, void *ctx); int (*find_next)(void *handle, mlv_scan_entry_t *out, void *ctx); void (*find_close)(void *handle, void *ctx); void *ctx; } mlv_scan_ops_t;`
  - `typedef struct { mlv_playlist_entry_t *entries; uint32_t count; uint32_t capacity; int32_t cur_idx; int32_t target_idx; int pending_switch; } mlv_playlist_t;`
  - `static void mlv_playlist_init(mlv_playlist_t *pl);`
  - `static void mlv_playlist_clear(mlv_playlist_t *pl);`
  - `static int mlv_playlist_scan(mlv_playlist_t *pl, const char *const *roots, uint32_t root_count, const mlv_scan_ops_t *ops);` (returns entry count; scans BFS with dynamic arrays, skips `name[0] == 0`, `name[0] == '.'`, `MLV_ATTR_VOLUME`, root-level `ML`/`MISC`/`System Volume Information`, 0-byte files, paths `>= MLV_PLAY_MAX_PATH`; accepts case-insensitive `.MLV` / `.RAW` with dot check `len >= 5 && name[len-4] == '.'`; sorts ascending by `timestamp` then `strcasecmp(fullPath)`)
  - `static int32_t mlv_playlist_find_path(const mlv_playlist_t *pl, const char *path);` (case-insensitive)
  - `static int32_t mlv_playlist_select_initial(mlv_playlist_t *pl, const char *preferred_path, uint32_t preferred_size, uint32_t preferred_timestamp);` (if `preferred_path` non-empty & `preferred_size > 0`: finds case-insensitively or appends it; else selects `count - 1`; sets `cur_idx = target_idx`, `pending_switch = 0`; returns `-1` if playlist empty)
  - `static int32_t mlv_playlist_step(mlv_playlist_t *pl, int32_t delta);` (if `count <= 1`, returns `cur_idx` without setting `pending_switch`; otherwise wraps `target_idx = ((target_idx + delta) % n + n) % n`, sets `pending_switch = 1`, supports rapid multi-click accumulation; returns new `target_idx`)
  - `static int32_t mlv_playlist_commit_target(mlv_playlist_t *pl);` (sets `cur_idx = target_idx`, `pending_switch = 0`, returns `cur_idx` or `-1` if out of bounds)
  - `static int32_t mlv_playlist_remove_at(mlv_playlist_t *pl, int32_t idx);` (removes `idx`, shifts tail down, sets `target_idx` to same index if `< count` else `count - 1` (or `-1` if empty), and sets `pending_switch = (pl->count > 0) ? 1 : 0`)

- [ ] **Step 1: Write failing host C test `contrib/mlv_play_test/test_playlist.c`**

Include `#ifdef _MSC_VER` `#define strcasecmp _stricmp` `#endif` and `#include "../../modules/mlv_play/mlv_playlist.h"`, build an in-memory mock filesystem table implementing `mlv_scan_ops_t`, and write assertions for:
- `test_exfat_empty_dir_entry_skipped`: root `"B:/"` contains `{mode=MLV_ATTR_DIRECTORY, name=""}` (stale dir flag on ExFAT empty entry), `{mode=0, name=""}`, `{mode=MLV_ATTR_VOLUME, name="EOS_DIGITAL"}`, `{mode=MLV_ATTR_DIRECTORY, name=".Spotlight-V100"}`, `{mode=MLV_ATTR_DIRECTORY, name="DCIM"}` → finishes cleanly without infinite loop and finds clips in `B:/DCIM/100CANON/`.
- `test_filters_short_names_dot_case_zero_byte_and_system_dirs`: ignores `"RAW"`, `"MLV"`, `"A"`, `"FOOMLV"`, `"EMPTY.MLV"` (`size=0`), `"B:/ML/TEST.MLV"`, `"B:/MISC/X.MLV"`, `"B:/System Volume Information/Y.MLV"`; includes `"M01.mlv"`, `"M02.RAW"`, `"B:/CUSTOM/CLIP.Mlv"`.
- `test_chronological_sort_and_tiebreak`: unsorted FAT slot order (`ts=300` at slot 0, `ts=100` at slot 1, `ts=200` at slot 2, plus two entries sharing `ts=200` with paths `B:/DCIM/100CANON/B.MLV` and `B:/DCIM/100CANON/A.MLV`) → sorted `[100, 200 A, 200 B, 300]`.
- `test_more_than_500_files_without_queue_cap`: mock directory with `600` `.MLV` entries → `pl.count == 600` (proving old 500-slot `msg_queue` cap is gone).
- `test_case_insensitive_match_and_fallback_append`:
  - `mlv_playlist_select_initial(&pl, "B:/DCIM/100CANON/M01.MLV", 1024, 100)` matches `"B:/dcim/100canon/m01.mlv"` without increasing `pl.count`.
  - `mlv_playlist_select_initial(&pl, "B:/ML/TEMP.MLV", 2048, 999)` appends it so `pl.count` grows by 1, `cur_idx` points to it, and `mlv_playlist_step(&pl, -1)` reaches the previous clip.
- `test_wrap_around_and_rapid_click_coalescing`: on 4 clips starting at `cur_idx = 3`: `step(+1)` wraps to `0`; `step(-1)` wraps back to `3`; three consecutive `step(-1)` calls without `commit_target` land at `target_idx = 0`; `commit_target` sets `cur_idx = 0`.
- `test_delete_start_middle_end_and_last_clip_returns_empty`: deleting index `0` keeps target at `0` (next clip) AND sets `pending_switch == 1`; deleting middle index `1` of 3 shifts clip 2 into index `1` with `pending_switch == 1` (so deleting a clip still triggers loading the shifted clip even though the numeric index didn't change!); deleting last index `count-1` moves to new `count-1` with `pending_switch == 1`; deleting the only remaining clip yields `count == 0`, `pending_switch == 0`, and returns `-1`.
- `test_empty_card_returns_minus_one`: scanning empty `"A:/"` and `"B:/"` yields `count == 0`, `select_initial(&pl, NULL, 0, 0) == -1`.

- [ ] **Step 2: Run test runner to verify `test_playlist.c` fails**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: FAIL (compile error: `mlv_playlist.h` not found).

- [ ] **Step 3: Implement `modules/mlv_play/mlv_playlist.h`**

Implement all functions in the Interfaces block above using dynamic doubling arrays (`malloc`/`realloc`/`free`, checking for `NULL` on every allocation), `snprintf` length checks (`< MLV_PLAY_MAX_PATH`) so child paths never overflow, root-level system-dir skipping (`depth == 0` check via `strlen(dir) <= 3`), insertion sort or Shell sort (zero recursion, tiny stack footprint for DryOS), and Euclidean modulo `((idx + delta) % n + n) % n`.

- [ ] **Step 4: Run test runner to verify all playlist tests pass**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: PASS (`test_menu_guard.py` + `test_playlist.c` all green).

- [ ] **Step 5: Commit**

```bash
git add modules/mlv_play/mlv_playlist.h contrib/mlv_play_test/test_playlist.c
git commit -m "mlv_play: add ExFAT-safe sorted playlist engine with host unit tests"
```

---

### Task 3: EOS M Playback Navigation, OSD State Machine & Bounded Formatter (`modules/mlv_play/mlv_play_nav.h`)

**Files:**
- Create: `modules/mlv_play/mlv_play_nav.h`
- Create: `contrib/mlv_play_test/test_nav.c`

**Interfaces:**
- Consumes: Standard `<stdint.h>`, `<stddef.h>`, `<stdio.h>`, `<string.h>`. Portable key constants passed in as `uint32_t` (using `MLV_NAV_KEY_*` or matching `MODULE_KEY_*` values via explicit parameters/enum).
- Produces (`modules/mlv_play/mlv_play_nav.h`):
  - `#define MLV_PLAY_OSD_IDLE_MS 3000`
  - `#define MLV_PLAY_OSD_LINE_SIZE 128`
  - `enum mlv_osd_state { MLV_OSD_IDLE = 0, MLV_OSD_FADEIN = 1, MLV_OSD_FADEOUT = 2, MLV_OSD_SHOWN = 3, MLV_OSD_HIDDEN = 4 };`
  - `enum mlv_nav_action { MLV_ACT_NONE = 0, MLV_ACT_PREV_CLIP, MLV_ACT_NEXT_CLIP, MLV_ACT_TOGGLE_PAUSE, MLV_ACT_TOGGLE_INFO, MLV_ACT_SWITCH_CANON, MLV_ACT_ABORT_LV, MLV_ACT_DELETE_ARM, MLV_ACT_OSD_EXEC, MLV_ACT_ZOOM_CYCLE, MLV_ACT_ZOOM_PAN };`
  - `enum mlv_nav_key { MLV_KEY_NONE = 0, MLV_KEY_SET, MLV_KEY_JOY_CENTER, MLV_KEY_LEFT, MLV_KEY_RIGHT, MLV_KEY_UP, MLV_KEY_DOWN, MLV_KEY_WHEEL_LEFT, MLV_KEY_WHEEL_RIGHT, MLV_KEY_WHEEL_UP, MLV_KEY_WHEEL_DOWN, MLV_KEY_PLAY, MLV_KEY_INFO, MLV_KEY_Q, MLV_KEY_PICSTYLE, MLV_KEY_TRASH, MLV_KEY_MENU, MLV_KEY_ZOOMIN, MLV_KEY_TOUCH, MLV_KEY_OTHER };`
  - `typedef struct { uint32_t osd_state; uint32_t osd_item; uint32_t osd_item_count; int zoom; int zoom_x_pct; int zoom_y_pct; uint32_t force_redraw; } mlv_nav_state_t;`
  - `static int mlv_nav_keypress_should_abort(enum mlv_nav_key key);` (returns `1` for `MLV_KEY_MENU` and `MLV_KEY_OTHER`; returns `0` for `MLV_KEY_TOUCH` and all handled playback/OSD keys)
  - `static enum mlv_nav_action mlv_nav_handle_key(mlv_nav_state_t *st, enum mlv_nav_key key);`
    - Exact rules from spec §5.3 & §7:
      - `MLV_KEY_WHEEL_LEFT` / `RIGHT`: returns `MLV_ACT_PREV_CLIP` / `MLV_ACT_NEXT_CLIP`, leaves `st->osd_state` **unchanged** (keeps OSD hidden!).
      - `MLV_KEY_LEFT` / `RIGHT`: if `st->zoom > 0` → pan `zoom_x_pct` ±10 (`0..100`), return `MLV_ACT_ZOOM_PAN`; else if `osd_state` is `SHOWN`/`FADEIN`/`FADEOUT` → set `FADEIN` if `FADEOUT`, move `osd_item` −1/+1 clamped to `[0, osd_item_count - 1]`, return `MLV_ACT_NONE`; else (hidden/idle) → return `MLV_ACT_PREV_CLIP` / `MLV_ACT_NEXT_CLIP`.
      - `MLV_KEY_UP`: if `st->zoom > 0` → pan `zoom_y_pct` −10, return `MLV_ACT_ZOOM_PAN`; else if `osd_state` is `IDLE`/`HIDDEN` → return `MLV_ACT_SWITCH_CANON`; else return `MLV_ACT_NONE`.
      - `MLV_KEY_DOWN`: if `st->zoom > 0` → pan `zoom_y_pct` +10, return `MLV_ACT_ZOOM_PAN`; else if `osd_state` is `IDLE`/`HIDDEN` → set `osd_state = MLV_OSD_FADEIN`, return `MLV_ACT_NONE`; else return `MLV_ACT_NONE`.
      - `MLV_KEY_SET` / `MLV_KEY_JOY_CENTER`: if `!zoom` and `IDLE`/`HIDDEN` → `osd_state = MLV_OSD_FADEIN`, return `MLV_ACT_NONE`; if `SHOWN`/`FADEIN`/`FADEOUT` → set `FADEIN` if `FADEOUT`, return `MLV_ACT_OSD_EXEC`.
      - `MLV_KEY_PLAY`: return `MLV_ACT_TOGGLE_PAUSE`.
      - `MLV_KEY_TRASH`: return `MLV_ACT_DELETE_ARM`.
      - `MLV_KEY_INFO`: if `!zoom` and `IDLE`/`HIDDEN` → return `MLV_ACT_TOGGLE_INFO`.
      - `MLV_KEY_Q` / `MLV_KEY_PICSTYLE`: toggle OSD fade-in / fade-out (respecting `!force_redraw` on fade-out).
      - `MLV_KEY_MENU`: return `MLV_ACT_ABORT_LV`.
      - `MLV_KEY_ZOOMIN`: hide OSD, cycle `zoom = (zoom + 1) % 4`, return `MLV_ACT_ZOOM_CYCLE`.
      - `MLV_KEY_TOUCH` / `MLV_KEY_NONE`: return `MLV_ACT_NONE`.
  - `static size_t mlv_nav_format_osd_line(char *out, size_t out_size, char *sel_out, size_t sel_size, uint32_t *sel_prefix_chars, const char *const *labels, uint32_t count, uint32_t selected_idx);` (formats `" %s "` items with strict bounds checking, never overflows `out_size`, records prefix length before selected item).

- [ ] **Step 1: Write failing host C test `contrib/mlv_play_test/test_nav.c`**

Assert all cases:
- `test_left_right_step_clip_when_osd_hidden`: `osd_state = MLV_OSD_IDLE`, `zoom = 0` → `MLV_KEY_LEFT` returns `MLV_ACT_PREV_CLIP` and keeps `osd_state == MLV_OSD_IDLE`; `MLV_KEY_RIGHT` returns `MLV_ACT_NEXT_CLIP`.
- `test_left_right_move_cursor_when_osd_shown`: `osd_state = MLV_OSD_SHOWN`, `osd_item = 1`, `osd_item_count = 8` → `LEFT` moves to `0`, `RIGHT` moves to `1`, clamps at `0` and `7`.
- `test_wheel_does_not_lockout_arrows_or_up`: start hidden → `MLV_KEY_WHEEL_LEFT` returns `MLV_ACT_PREV_CLIP` and `osd_state` stays `MLV_OSD_IDLE`; immediately following `MLV_KEY_LEFT` returns `MLV_ACT_PREV_CLIP` (not cursor move!); immediately following `MLV_KEY_UP` returns `MLV_ACT_SWITCH_CANON`.
- `test_up_switches_canon_only_when_hidden_and_unzoomed`: hidden + `zoom=0` → `MLV_ACT_SWITCH_CANON`; shown + `zoom=0` → `MLV_ACT_NONE`; hidden + `zoom=1` → `MLV_ACT_ZOOM_PAN`.
- `test_down_opens_osd_when_hidden`: hidden + `zoom=0` → `osd_state == MLV_OSD_FADEIN`.
- `test_touch_ignored_menu_and_other_abort`: `mlv_nav_keypress_should_abort(MLV_KEY_TOUCH) == 0`; `mlv_nav_keypress_should_abort(MLV_KEY_MENU) == 1`; `mlv_nav_keypress_should_abort(MLV_KEY_OTHER) == 1`; `mlv_nav_handle_key(&st, MLV_KEY_TOUCH) == MLV_ACT_NONE`.
- `test_osd_format_with_eight_items_and_delete_countdown_fits_safely`: format `{"<<", "||", ">>", "color", "all", "Canon", "[delete? 5s]", "Exit"}` into `char line[MLV_PLAY_OSD_LINE_SIZE]` → NUL-terminated, contains `"Canon"` and `"[delete? 5s]"`, `strlen(line) < MLV_PLAY_OSD_LINE_SIZE`, `sel_out` equals `"Canon"` when `selected_idx == 5`, and tiny buffer (`16` bytes) truncates without overflow.
- `test_osd_idle_constant_is_3000`: `assert(MLV_PLAY_OSD_IDLE_MS == 3000)`.

- [ ] **Step 2: Run test runner to verify `test_nav.c` fails**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: FAIL (`mlv_play_nav.h` not found).

- [ ] **Step 3: Implement `modules/mlv_play/mlv_play_nav.h`**

Implement the exact types and functions listed in the Interfaces block above.

- [ ] **Step 4: Run test runner to verify all nav tests pass**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: PASS (`test_menu_guard.py`, `test_playlist.c`, `test_nav.c` all green).

- [ ] **Step 5: Commit**

```bash
git add modules/mlv_play/mlv_play_nav.h contrib/mlv_play_test/test_nav.c
git commit -m "mlv_play: add EOS M navigation state machine and bounded OSD formatter"
```

---

### Task 4: Safe MLV Index Validation, In-Memory XREF Builder & Progress Math (`modules/mlv_play/mlv_play_index.h`)

**Files:**
- Create: `modules/mlv_play/mlv_play_index.h`
- Create: `contrib/mlv_play_test/test_index.c`

**Interfaces:**
- Consumes: Standard `<stdint.h>`, `<stddef.h>`, `<stdlib.h>`, `<string.h>`.
- Produces (`modules/mlv_play/mlv_play_index.h`):
  - `static uint32_t mlv_play_calc_pct(int64_t position, int64_t size);` (safe for `size <= 0` and `size < 1000` without divide-by-zero; uses 64-bit integer arithmetic `position * 100 / size` or scaled form for `size > 0`, clamped to `0..100`)
  - `static int mlv_play_xref_block_valid(uint32_t block_size, uint32_t xref_hdr_size, uint32_t xref_entry_size, uint32_t entry_count, uint64_t idx_guid, uint64_t main_guid);` (returns `1` iff `idx_guid == main_guid`, `entry_count > 0`, `block_size >= xref_hdr_size`, and `(block_size - xref_hdr_size) / xref_entry_size >= entry_count`)
  - `static int mlv_play_chunk_index_valid(uint32_t file_num, uint32_t chunk_count);` (returns `file_num < chunk_count`)
  - `typedef struct { uint64_t frameTime; uint64_t frameOffset; uint16_t fileNumber; uint16_t frameType; } mlv_index_entry_t;`
  - `static void mlv_index_sort(mlv_index_entry_t *table, uint32_t entries);` (sorts ascending by `frameTime`)
  - `static void *mlv_index_build_xref_block(const mlv_index_entry_t *table, uint32_t entries, uint32_t xref_hdr_size, uint32_t xref_entry_size, void *(*alloc_fn)(size_t), void (*write_hdr)(void *hdr, uint32_t block_size, uint32_t count), void (*write_entry)(void *dst, const mlv_index_entry_t *src));` (builds a complete in-memory `mlv_xref_hdr_t` + `mlv_xref_t[]` block usable even if saving `.IDX` to disk fails; returns `NULL` on `entries == 0` or alloc failure).

- [ ] **Step 1: Write failing host C test `contrib/mlv_play_test/test_index.c`**

Assert all cases:
- `test_corrupt_idx_and_tiny_file_safety`:
  - `mlv_play_calc_pct(0, 0) == 0`, `mlv_play_calc_pct(500, 999) == 50`, `mlv_play_calc_pct(0, 1) == 0`, `mlv_play_calc_pct(1500, 1000) == 100`, `mlv_play_calc_pct(-5, 1000) == 0`, `mlv_play_calc_pct(2000000000LL, 4000000000LL) == 50`.
  - `mlv_play_xref_block_valid(24, 24, 12, 0, 0x1234, 0x1234) == 0` (0 entries rejected).
  - `mlv_play_xref_block_valid(30, 24, 12, 1, 0x1234, 0x1234) == 0` (truncated block rejected).
  - `mlv_play_xref_block_valid(36, 24, 12, 1, 0x1234, 0x9999) == 0` (GUID mismatch rejected).
  - `mlv_play_xref_block_valid(36, 24, 12, 1, 0x1234, 0x1234) == 1` (valid accepted).
  - `mlv_play_chunk_index_valid(0, 1) == 1`, `mlv_play_chunk_index_valid(1, 1) == 0`, `mlv_play_chunk_index_valid(0, 0) == 0`.
- `test_in_memory_xref_builder_and_sort`: unsorted 3-entry `mlv_index_entry_t` array → `mlv_index_sort` orders by `frameTime`, `mlv_index_build_xref_block` allocates `hdr_size + 3 * entry_size` bytes, populates header `blockSize`/`entryCount` and all 3 entries in sorted order, and returns `NULL` for `entries == 0` or failing allocator.

- [ ] **Step 2: Run test runner to verify `test_index.c` fails**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: FAIL (`mlv_play_index.h` not found).

- [ ] **Step 3: Implement `modules/mlv_play/mlv_play_index.h`**

Implement all functions in the Interfaces block above. In `mlv_play_calc_pct`, avoid `uint64_t` division helper issues on 32-bit ARM by scaling down when `size > 0x00FFFFFFLL` (e.g., shifting right until `size <= 0x00FFFFFFLL` and using 32-bit `(uint32_t)pos * 100U / (uint32_t)sz`).

- [ ] **Step 4: Run test runner to verify all index tests pass**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: PASS (`test_menu_guard.py`, `test_playlist.c`, `test_nav.c`, `test_index.c` all green).

- [ ] **Step 5: Commit**

```bash
git add modules/mlv_play/mlv_play_index.h contrib/mlv_play_test/test_index.c
git commit -m "mlv_play: add safe index validation, progress math, and in-memory XREF builder"
```

---

### Task 5: Wire New Subsystems, Canon Gallery Switching & Stability Fixes into `modules/mlv_play/mlv_play.c`

**Files:**
- Modify: `modules/mlv_play/mlv_play.c`
- Create: `contrib/mlv_play_test/test_mlv_play_integration.py`

**Interfaces:**
- Consumes: `mlv_playlist.h`, `mlv_play_nav.h`, `mlv_play_index.h` from Tasks 2–4; exported ML core symbols `strcasecmp`, `raw_set_dirty`, `canon_gui_enable_front_buffer`, `enter_play_mode`, `exit_play_qr_mode`, `FIO_*`, `create_named_semaphore`/`take_semaphore`/`give_semaphore`.
- Produces: Complete fixed `modules/mlv_play/mlv_play.c` ready to compile into `ML/modules/mlv_play.mo`.

- [ ] **Step 1: Write failing firmware-invariant test `contrib/mlv_play_test/test_mlv_play_integration.py`**

Assert all critical invariants directly on `modules/mlv_play/mlv_play.c` (and verify no `#ifdef CONFIG_EOSM` / `#ifdef CONFIG_SLIM_MENUS` in `modules/mlv_play/*`):
- `test_includes_new_core_headers`: checks `#include "mlv_playlist.h"`, `#include "mlv_play_nav.h"`, `#include "mlv_play_index.h"`.
- `test_wavi_block_stack_overflow_fixed`: checks `mlv_wavi_hdr_t wavi_block;` and `memset(&wavi_block, 0x00, sizeof(mlv_wavi_hdr_t));` and asserts `mlv_rtci_hdr_t wavi_block` and `memset(&wavi_block, 0x00, sizeof(mlv_rawi_hdr_t))` are absent.
- `test_memory_and_pointer_fixes_present`:
  - `mlv_play_close_chunks` calls `free(chunk_files)`.
  - `mlv_play_raw` assigns `buffer->frameBufferAligned`.
  - `mlv_play_enter_playback` uses `calloc` (or zeros `frame_buf_t`).
  - `mlv_play_mlv` has `break;` after returning `buffer` on stop in the render-queue retry loop, guards `frame_size == 0`, and checks `mlv_play_chunk_index_valid`.
  - `mlv_play_build_index` calls `free(frame_xref_table)` on cleanup and uses `mlv_play_calc_pct`.
- `test_canon_gallery_switch_and_clean_shutdown`:
  - `mlv_play_osd_items` includes `&mlv_play_osd_canon`.
  - `mlv_play_keypress_cbr` explicitly accepts `MODULE_KEY_TOUCH_1_FINGER`, `MODULE_KEY_UNTOUCH_1_FINGER`, `MODULE_KEY_TOUCH_2_FINGER`, `MODULE_KEY_UNTOUCH_2_FINGER`, and `MODULE_KEY_MENU` triggers abort.
  - `mlv_play_leave_playback` waits for `mlv_play_osd_running`, calls `raw_set_dirty()`, and supports `stay_in_canon_play`.
  - `mlv_play_render_task` handles `mlv_play_render_flush`.
- `test_no_camera_specific_macros_in_mlv_play`: asserts `CONFIG_EOSM` and `CONFIG_SLIM_MENUS` do not appear in any file under `modules/mlv_play/`.
- `test_old_msg_queue_playlist_removed`: asserts `mlv_playlist_scan_queue` and `mlv_playlist_queue` are removed.

- [ ] **Step 2: Run test runner to verify `test_mlv_play_integration.py` fails**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: FAIL on all `test_mlv_play_integration.py` checks.

- [ ] **Step 3: Refactor and fix `modules/mlv_play/mlv_play.c`**

Apply every change from Spec §5.2–§5.5 cleanly:
1. Replace `#define MAX_PATH 100` with `#include "mlv_playlist.h"`, `#include "mlv_play_nav.h"`, `#include "mlv_play_index.h"` and use `MLV_PLAY_MAX_PATH` (`128`).
2. Replace `mlv_playlist`, `mlv_playlist_entries`, `mlv_playlist_queue`, `mlv_playlist_scan_queue`, `mlv_playlist_build_path`, `mlv_playlist_build`, `mlv_playlist_find`, `mlv_playlist_next`, `mlv_playlist_prev`, `mlv_playlist_delete` with `static mlv_playlist_t mlv_pl;` protected by `static struct semaphore *mlv_playlist_sem = 0;`, backed by a thin `FIO_FindFirstEx`/`FIO_FindNextEx`/`FIO_FindClose` `mlv_scan_ops_t` adapter scanning `{"A:/", "B:/"}`.
3. Add `mlv_play_step_clip(int32_t delta)` (takes `mlv_playlist_sem`, calls `mlv_playlist_step(&mlv_pl, delta)`, sets `mlv_play_stopfile = 1; mlv_play_paused = 0;`), update `mlv_play_prev()`, `mlv_play_next()`, and `mlv_play_delete()` to operate on `mlv_pl` under `mlv_playlist_sem`.
4. Add `static volatile uint32_t mlv_play_switch_to_canon = 0;`, `static volatile uint32_t mlv_play_osd_running = 0;`, `static volatile uint32_t mlv_play_render_flush = 0;`.
5. Add `mlv_play_osd_canon()` (`"Canon"`), add `&mlv_play_osd_canon` to `mlv_play_osd_items[]`, update `mlv_play_osd_draw()` to use `mlv_nav_format_osd_line()` with `char osd_line[MLV_PLAY_OSD_LINE_SIZE]` and 1-space padding (`" %s "`), and wire `mlv_play_osd_task()` through `mlv_nav_handle_key()` with `mlv_play_osd_idle = MLV_PLAY_OSD_IDLE_MS` (`3000`). Set `mlv_play_osd_running = 1` before spawning and `mlv_play_osd_running = 0` right before `mlv_play_osd_task` exits.
6. Update `mlv_play_keypress_cbr()`: explicitly consume `MODULE_KEY_TOUCH_1_FINGER`, `MODULE_KEY_UNTOUCH_1_FINGER`, `MODULE_KEY_TOUCH_2_FINGER`, `MODULE_KEY_UNTOUCH_2_FINGER` (`return 0;`), and on `MODULE_KEY_MENU` set `mlv_play_render_abort = 1; return 0;` (or route through OSD task -> `MLV_ACT_ABORT_LV` which sets `mlv_play_render_abort = 1`).
7. Fix `mlv_play_load_index()` (accept `uint64_t expected_guid`, read `MLVI` header to capture `idx_guid`, validate with `mlv_play_xref_block_valid()`), fix `mlv_play_build_index()` (return `mlv_xref_hdr_t *` directly via `mlv_index_build_xref_block`, use `mlv_play_calc_pct`, best-effort `mlv_play_save_index`, always `free(frame_xref_table)` on every exit), update `mlv_play_get_index()` to read `main_header.fileGuid` from `chunk_files[0]` and pass it to `mlv_play_load_index()`, falling back to in-memory `mlv_play_build_index()`.
8. Fix `mlv_play_load_chunks()` (safe `realloc` temp pointer, free on failure) and `mlv_play_close_chunks()` (`free(chunk_files)`).
9. Fix `mlv_play_mlv()`:
   - `mlv_wavi_hdr_t wavi_block;` + `memset(&wavi_block, 0x00, sizeof(mlv_wavi_hdr_t));`
   - Bounds-check `mlv_play_chunk_index_valid(in_file_num, chunk_count)`.
   - Remove stale `raw_capture_info` overwrite in `RAWC` branch (lines 1906-1907).
   - Guard `frame_size == 0` before allocating/reading `VIDF`.
   - Use single `goto cleanup;` on error/alloc failure, resetting `buffer->frameSize = 0` if `buffer->frameBuffer == NULL` and returning `buffer` to `mlv_play_queue_empty`.
   - Add `break;` at line 2124 after returning `buffer` to `mlv_play_queue_empty` when `mlv_play_should_stop()` is true.
   - Format info bar with clip position `[idx+1/total]` in `botRight` (e.g. `[%d/%d] %d/%d`) and clean basename in `botLeft`.
10. Fix `mlv_play_raw()`:
    - Allocate `buffer->frameSize + 0x1000` with `fio_malloc`, set `buffer->frameBufferAligned = (void *)(((uintptr_t)buffer->frameBuffer + 0x1000) & ~0xFFF)`, read into `buffer->frameBufferAligned`.
    - Return `buffer` to `mlv_play_queue_empty` on every error/stop exit path.
    - Format info bar with clip position `[idx+1/total]` in `botRight` and clean basename in `botLeft`.
11. Fix `mlv_play_render_task()`:
    - At top of `TASK_LOOP`, if `mlv_play_render_flush`: release `buffer_paused` back to `mlv_play_queue_empty`, drain `mlv_play_queue_render` back to `mlv_play_queue_empty`, set `mlv_play_render_flush = 0`, `continue`.
12. Fix `mlv_play_task()`, `mlv_play_enter_playback()`, and `mlv_play_leave_playback(int stay_in_canon_play)`:
    - In `mlv_play_task`: call `NotifyBoxHide(); enter_play_mode();`, build playlist (`mlv_playlist_build()` with `"Building playlist..."` BMP dialog) **before** clearing YUV VRAM or starting render/OSD tasks.
    - Resolve initial file via `mlv_playlist_select_initial()` (checking `FIO_GetFileSize(filename, &size)` if `filename` provided).
    - If initial index `< 0` (0 playable RAW clips): clear only the small dialog (`mlv_play_show_dlg(0, 0)`), call `canon_gui_enable_front_buffer(1); redraw();`, skip `exit_play_qr_mode()`, clean up playlist/sem/raw_info, and return directly into Canon's untouched native gallery!
    - Otherwise start render/OSD tasks & allocate 3 zeroed buffers via `calloc(1, sizeof(frame_buf_t))`, clear screen, and run the playback loop: after `mlv_play()` + `mlv_play_close_chunks()` + `mlv_play_delete_if_requested()`, run the `mlv_play_render_flush` handshake; then wait while `!mlv_pl.pending_switch && !mlv_play_should_stop()` (handling any late `mlv_play_delete_if_requested()`), then adopt the next `target_idx` via `mlv_playlist_commit_target(&mlv_pl)` (which clears `pending_switch`), copy `mlv_pl.entries[cur_idx].fullPath` to `mlv_play_current_filename`, and clear `mlv_play_stopfile = 0`.
    - In `mlv_play_leave_playback(int stay_in_canon_play)`: set `mlv_play_render_abort = 1`, wake OSD task (`msg_queue_post(mlv_play_queue_osd, 0)`), wait until `!mlv_play_rendering && !mlv_play_osd_running` (respecting `ml_shutdown_requested`), drain/free all buffers, call `raw_set_dirty()`, then if `stay_in_canon_play`: `vram_clear_lv(); clrscr(); canon_gui_enable_front_buffer(1); exit_play_qr_mode(); enter_play_mode();` else `vram_clear_lv(); clrscr(); exit_play_qr_mode();`.
13. Update `mlv_play_init()`: remove `mlv_playlist_queue` and `mlv_playlist_scan_queue`, initialize `mlv_playlist_init(&mlv_pl)` and `mlv_playlist_sem = create_named_semaphore("mlv_playlist_sem", 1)`.

- [ ] **Step 4: Run all tests (new `mlv_play_test` suite + existing `af_test` regression suite)**

Run: `python contrib/mlv_play_test/run_tests.py`
Expected: PASS (all Python and compiled C tests green).

Run: `python contrib/af_test/run_all.py`
Expected: PASS (existing AF suite untouched and green).

- [ ] **Step 5: Commit**

```bash
git add modules/mlv_play/mlv_play.c contrib/mlv_play_test/test_mlv_play_integration.py
git commit -m "mlv_play: fix multi-video RAW playback, EOS M controls, Canon gallery switch, and memory safety"
```

---

## Self-Review Check

- **Spec coverage:** §5.1 → Task 1; §5.2 → Tasks 2 & 5; §5.3 → Tasks 3 & 5; §5.4 → Tasks 3 & 5; §5.5 → Tasks 4 & 5; §6 → Tasks 1–5 + field checklist in final handoff. Every requirement mapped.
- **Type consistency:** `mlv_playlist_t` / `mlv_playlist_entry_t` / `mlv_scan_ops_t` (Task 2), `mlv_nav_state_t` / `enum mlv_nav_key` / `enum mlv_nav_action` (Task 3), `mlv_index_entry_t` / `mlv_play_calc_pct` / `mlv_play_xref_block_valid` / `mlv_index_build_xref_block` (Task 4) all match Task 5 exactly.
- **Review Focus:** All 5 failure modes pinned with explicit test names in Tasks 2, 3, and 4.
- **Note on ARM cross-compilation:** If `arm-none-eabi-gcc` (5.4 2016q3) is not installed locally on Windows, push/run `.github/workflows/build-eosm.yml` (or build on Linux/macOS with ARM GCC 5.4) to produce the flashable `magiclantern-*.zip` (`autoexec.bin`, `EOSM_202.sym`, `mlv_play.mo`).
