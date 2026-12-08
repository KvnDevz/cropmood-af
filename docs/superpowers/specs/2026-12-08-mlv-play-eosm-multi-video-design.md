# Design: Fix Multi-Video RAW Playback & Canon Gallery Switching on Canon EOS M

**Date:** 2026-12-08  
**Target:** Magic Lantern for Canon EOS M (fw 2.0.2), Slim GUI build (`crop-mood-eosm-slim-gui-af`)  
**Files in scope:** `src/menu.c`, `modules/mlv_play/mlv_play.c`, plus offline verification tests under `contrib/mlv_play_test/`

---

## 1. Intent & Why

After recording RAW video on the Canon EOS M (fw 2.0.2) with the Slim GUI build, pressing the media (`PLAY`) button opens `mlv_play` and plays only the most recently recorded clip. The user cannot browse or play earlier RAW clips on the SD card, and attempting to navigate using the rear dial triggers Magic Lantern's circular hold-progress ring (`draw_longpress_indicator`) instead of switching videos.

Because the Slim GUI deliberately hides both the `File Manager` tab (`src/menu.c:1606`) and `mlv_lite`'s `Playback` menu entry (`modules/mlv_lite/mlv_lite.c:5195`), the physical `PLAY` button is the user's primary way to review footage in-camera. Users also shoot or store regular Canon H.264 `.MOV` videos and `.JPG`/`.CR2` photos on the same SD card and want to be able to view both all recorded RAW clips and Canon native media reliably.

### Root Cause Evidence (Verified in Source)

| # | Location | Bug | Effect on EOS M |
|---|---|---|---|
| 1 | `src/gui-common.c:1211-1219`, `src/menu.c:7749-7807` | `handle_longpress_events()` runs **before** `handle_module_keys()`. `erase_longpress` (`BGMT_PRESS_DOWN`) and `custom_up_longpress` (`BGMT_PRESS_UP`) check only `!gui_menu_shown() && !IS_FAKE(event)` — no `PLAY_MODE` guard, even though `handle_ml_menu_erase()` (`src/menu.c:7620, 7637-7647`) cannot open ML menus in `PLAY_MODE` (`lv == 0`, `gui_state == GUISTATE_PLAYMENU`). | Pressing UP/DOWN on the EOS M rear dial during playback draws the 12-dot ML menu-open progress ring (`draw_longpress_indicator`, `src/menu.c:7469-7492`) over the video and, if held 500 ms, injects `BGMT_TRASH` (triggering delete prompt in `mlv_play`). |
| 2 | `modules/mlv_play/mlv_play.c:813-872`, `2792-2854` | When OSD is hidden (`MLV_PLAY_MENU_IDLE` / `HIDDEN`), `MODULE_KEY_PRESS_LEFT` and `MODULE_KEY_PRESS_RIGHT` only call `raw_twk_set_zoom()` (a no-op because `raw_twk` is not in `modules/Makefile.modules.user`) and never call `mlv_play_prev()`/`mlv_play_next()`. `MODULE_KEY_TOUCH_1_FINGER` is absent from `mlv_play_keypress_cbr` and hits `default: mlv_play_render_abort = 1`. `MODULE_KEY_MENU` is swallowed and ignored. | Left/Right buttons do nothing for clip switching; touching the EOS M screen immediately exits playback; OSD auto-hides after only 1 second (`mlv_play_osd_idle = 1000`). |
| 3 | `modules/mlv_play/mlv_play.c:2384-2546`, `2655-2685` | `mlv_playlist_build_path()` omits the ExFAT empty-entry check `if (file.name[0] == 0) continue;` (present in `modules/file_man/file_man.c:376`), omits `ATTR_VOLUME` and `strlen(file.name) < 4` checks (OOB read `&file.name[len - 3]`), risks heap overflow on `strcat(full_path, "/")`, scans the entire card (including `B:/ML/`) through fixed 500-slot message queues, never sorts `mlv_playlist[]` (reused FAT/ExFAT directory slots can place the latest clip at index `0`), has no wrap-around, and uses case-sensitive `strcmp` in `mlv_playlist_find()`. Meanwhile `mlv_play_task` plays `raw_movie_filename` even if the playlist is empty or does not match it. | The latest clip plays directly from `raw_movie_filename`, masking an empty/corrupt/unsorted/mismatched playlist so previous clips cannot be reached. |
| 4 | `modules/mlv_play/mlv_play.c:1713, 1724` | `wavi_block` is declared as `mlv_rtci_hdr_t` (44 bytes) instead of `mlv_wavi_hdr_t` (32 bytes), and `memset(&wavi_block, 0x00, sizeof(mlv_rawi_hdr_t))` zeroes ~208 bytes on the stack (~164 bytes past `wavi_block`). | Stack corruption on every `.MLV` file opened. |
| 5 | `modules/mlv_play/mlv_play.c:1119, 1221-1223, 1385-1398, 2122-2125, 2266-2276, 2548-2578, 2687-2731` | `mlv_play_build_index()` leaks `frame_xref_table` every clip and divides by zero (`size / 1000`) if a clip is `< 1000` bytes; `mlv_play_close_chunks()` leaks `chunk_files`; `mlv_play_raw()` never sets `buffer->frameBufferAligned` (used by `mlv_play_render_frame()`); `mlv_play_mlv()` lacks `break;` when `mlv_play_should_stop()` triggers on a full render queue; `mlv_play_leave_playback()` does not wake or wait for `mlv_play_osd_task` to exit; clip switching does not flush stale frames / `buffer_paused` from `mlv_play_render_task` and races on `mlv_play_current_filename`/`mlv_play_next_filename` during rapid clicks. | Memory exhaustion, stale frame bleed-through, crashes when switching across multiple clips or `.RAW`/`.MLV` formats, and stuck navigation when pressing keys rapidly. |

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
- Pressing `PLAY` in Live View (with RAW video enabled) plays the latest RAW clip and lets the user reliably browse and play **all** `.MLV` and `.RAW` clips on the SD card in chronological order (with wrap-around).
- On EOS M, pressing **Left / Right** arrow buttons (when OSD is hidden) and turning the **rear scroll wheel** both smoothly switch to the previous / next RAW clip; rapid multi-presses step across multiple clips without getting stuck.
- The Magic Lantern circular hold-progress ring (`draw_longpress_indicator`) never appears in `PLAY_MODE`.
- Users can switch from `mlv_play` to Canon's native gallery (to view `.MOV` H.264 videos, `.JPG`, and `.CR2` photos) in one action, and if the SD card has no RAW clips, pressing `PLAY` automatically falls through to Canon's native gallery.
- Eliminate all identified memory corruption, leaks, divide-by-zero, and race conditions in `mlv_play.c` so switching through many clips of mixed resolutions/formats is stable.

### Non-Goals
- Decoding H.264 `.MOV` or JPEG/CR2 inside `mlv_play` (Canon's native `PLAY_MODE` handles these with hardware acceleration).
- Re-enabling the `File Manager` tab in Slim GUI menus (kept hidden per Slim GUI design).
- Adding touchscreen swipe/tap UI inside `mlv_play` (touch events are safely consumed so accidental touches do not abort playback, but full touch-gesture playback UI is out of scope).
- Adding a direct "Canon gallery → `mlv_play`" hotkey inside Canon's native `PLAY_MODE` (returning to Live View with `PLAY` and pressing `PLAY` again re-enters `mlv_play`, avoiding conflicts with Canon's native playback buttons).
- Adding audio playback (`AUDF`) to `mlv_play`.

### Anti-Goals (Failure Conditions)
- Breaking normal Magic Lantern menu opening via long-press `DOWN` / `UP` outside `PLAY_MODE` (in Live View / idle).
- Leaving Canon's screen blank/black after switching to Canon's native gallery (must re-trigger Canon `PLAY_MODE` repaint cleanly).
- Leaving `raw_info` geometry/levels dirty or `mlv_play_osd_task` still running after exiting `mlv_play`, causing Live View corruption or Err70 on EOS M.
- Introducing unresolved module symbols or `#ifdef CONFIG_EOSM` / `CONFIG_SLIM_MENUS` assumptions inside `modules/mlv_play/mlv_play.c` (module builds compile against `platform/all` without camera-specific macros).

---

## 3. Constraints

- **Module compilation boundary:** `modules/mlv_play/mlv_play.c` is built as a camera-independent `.mo` module (`modules/Makefile.modules` uses `PLATFORM_INC=platform/all` without `CONFIG_EOSM` or `CONFIG_SLIM_MENUS`). It may only call symbols exported in `EOSM_202.sym` (confirmed exported: `strcasecmp`, `raw_set_dirty`, `canon_gui_enable_front_buffer`, `is_play_mode`, `enter_play_mode`, `exit_play_qr_mode`, `FIO_*`, `malloc`/`realloc`/`free`, `fio_malloc`/`fio_free`, `msg_queue_*`, `create_named_semaphore`/`take_semaphore`/`give_semaphore`).
- **Core compilation boundary:** `src/menu.c` compiles into `autoexec.bin` with `CONFIG_EOSM`, `CONFIG_SLIM_MENUS`, and `PLAY_MODE` / `PLAY_OR_QR_MODE` defined.
- **No camera in CI & ARM toolchain:** ARM GCC 5.4 (`gcc-arm-none-eabi-5_4-2016q3`) is used by `.github/workflows/build-eosm.yml` (and local ARM builds). On machines without ARM GCC, core playlist/index/navigation logic must be structured cleanly so it can be verified via offline host tests and cross-compiled cleanly with ARM GCC 5.4 (`-std=gnu99`, no C11-only or host-only headers in firmware code).
- **EOS M RAM & stack:** `mlv_play_task`, `mlv_play_render_task`, and `mlv_play_osd_task` each run on 16 KB (`0x4000`) DryOS stacks. Avoid large stack arrays; keep heap usage bounded and freed on every error/exit path.
- **Safety:** Never open/close the MPU monitor or interfere with `crop_rec` recording safety. Respect `ml_shutdown_requested` on all wait loops.

---

## 4. Approaches Considered

1. **Approach 1 (Picked): Enter `mlv_play` on `PLAY` (all RAW clips fixed) + 1-action switch to Canon Native Gallery**
   - Pressing `PLAY` in Live View enters `mlv_play` on the latest RAW clip; Left/Right and scroll wheel step chronologically through all RAW/MLV clips. Selecting `Canon` in the OSD (or pressing `UP` shortcut when not zoomed) exits `mlv_play` into Canon's native `PLAY_MODE` for `.MOV`/`.JPG`/`.CR2`. If 0 RAW clips exist on the card, `PLAY` falls straight into Canon's native `PLAY_MODE`.
   - *Trade-offs:* Keeps 1-click instant RAW review after recording, preserves 100% native Canon decoding/UI for `.MOV`/photos, and keeps changes small and isolated (`mlv_play.c` + `src/menu.c`). RAW and Canon media remain two separate views (one button press apart).
2. **Approach 2 (Rejected): Enter Canon Native Gallery first on `PLAY`, add hotkey to launch `mlv_play`**
   - *Trade-offs:* Standard gallery behavior first, but degrades the primary RAW shooting workflow (requires two steps after every RAW take to check focus/exposure) and risks button conflicts (`SET`/`INFO`) with Canon's native `PLAY_MODE` UI.
3. **Approach 3 (Rejected): Fix `mlv_play` + re-expose `File Manager` in Slim GUI**
   - *Trade-offs:* Allows folder browsing, but cannot play Canon `.MOV` files and violates Slim GUI's intentional removal of the `File Manager` tab (`src/menu.c:1606`).

---

## 5. Detailed Design

### 5.1 Guard EOS M Long-Press Ring in Playback (`src/menu.c`)

In `handle_longpress_events()` (`src/menu.c:7749-7807`):
- For `BGMT_PRESS_DOWN` (`erase_longpress`, lines 7751-7760): change condition to:
  ```c
  if (!gui_menu_shown() && !PLAY_OR_QR_MODE && !IS_FAKE(event))
  ```
- For `BGMT_PRESS_UP` (`custom_up_longpress`, lines 7777-7798): change condition to:
  ```c
  if (!gui_menu_shown() && !PLAY_OR_QR_MODE && !IS_FAKE(event))
  ```
- Keep the `BGMT_UNPRESS_DOWN` / `BGMT_UNPRESS_UP` handlers as-is (they already check `routed_by_longpress = *.pressed`, so if the press was not intercepted in `PLAY_OR_QR_MODE`, the release passes straight through untouched).
- Outside `PLAY_OR_QR_MODE` (Live View / idle), long-press `DOWN` and `UP` continue to work identically.

### 5.2 Reliable Playlist Discovery, Sorting & Matching (`modules/mlv_play/mlv_play.c`)

Replace the fixed 500-slot `msg_queue`-based scanner (`mlv_playlist_queue`, `mlv_playlist_scan_queue`) with a deterministic, dynamically grown in-memory BFS scanner and sorter:

1. **Path length:** Increase `MAX_PATH` from `100` to `FIO_MAX_PATH_LENGTH` (`128`), and always use bounded `snprintf` / NUL-termination everywhere.
2. **Safe directory scanning (`mlv_playlist_scan_dir`):**
   - Seed directory list with `"A:/"` and `"B:/"` (if `FIO_FindFirstEx` returns error, skip gracefully).
   - For every `struct fio_file` entry:
     - `if (file.name[0] == 0) continue;` (ExFAT empty entry fix — matches `file_man.c:376`).
     - `if (file.name[0] == '.') continue;` (skip `.`, `..`, hidden dirs like `.Spotlight-V100`, `.Trashes`).
     - `if (file.mode & ATTR_VOLUME) continue;` (skip volume label entries).
   - For directories (`file.mode & ATTR_DIRECTORY`):
     - Skip known non-media system directories at root level (`strcasecmp(file.name, "ML") == 0`, `strcasecmp(file.name, "MISC") == 0`, `strcasecmp(file.name, "System Volume Information") == 0`) to speed up scanning and prevent queue bloat.
     - Build child path with `snprintf(child_path, sizeof(child_path), "%s%s/", directory, file.name)`. If truncated (`>= sizeof(child_path)`), skip instead of overflowing.
     - Append to dynamic directory list (doubling capacity; free all pushed strings on completion or OOM).
   - For regular files:
     - Check `len >= 5` and `file.name[len - 4] == '.'` and (`strcasecmp(file.name + len - 3, "MLV") == 0` || `strcasecmp(file.name + len - 3, "RAW") == 0`).
     - Ignore 0-byte files (`file.size == 0`) so incomplete/empty placeholders do not clutter playback.
     - Append `playlist_entry_t` (`fullPath`, `fileSize`, `timestamp`) to dynamic playlist array (doubling capacity, handle OOM cleanly without dereferencing `NULL`).
3. **Chronological sorting (`mlv_playlist_sort`):**
   - Sort `mlv_playlist[0 .. mlv_playlist_entries - 1]` ascending by `timestamp`, breaking ties with `strcasecmp(a.fullPath, b.fullPath)` (oldest at index `0`, newest at index `mlv_playlist_entries - 1`).
4. **Case-insensitive lookup & wrap-around navigation:**
   - `mlv_playlist_find_path(const char *path)` compares using `strcasecmp()`.
   - When `mlv_play_task` starts with `filename` (e.g., `raw_movie_filename`):
     - If `FIO_GetFileSize(filename, &size) == 0 && size > 0`: look up `filename` in `mlv_playlist` via `mlv_playlist_find_path()`.
     - If found at index `idx`, set `cur_idx = idx` and copy `mlv_playlist[idx].fullPath` as canonical current path.
     - If **not** found in `mlv_playlist` (e.g. saved in a skipped folder or unusual path), append it to `mlv_playlist` so it still has a valid playlist index and Prev/Next can navigate cleanly to every other clip!
   - If `filename == NULL` (or file disappeared):
     - If `mlv_playlist_entries == 0`: **do not show `"No videos found"` and abort to Live View** — instead transition cleanly to Canon's native `PLAY_MODE` (see §5.4).
     - Otherwise start at `cur_idx = mlv_playlist_entries - 1` (chronologically latest clip).
   - **Wrap-around Prev / Next with rapid-click coalescing:**
     - Maintain `mlv_playlist_cur_idx` (currently playing index) and `mlv_playlist_target_idx` (requested index), protected by a small semaphore (`mlv_playlist_sem`).
     - `mlv_play_step(int delta)` (called for Prev `-1` / Next `+1`): if `mlv_playlist_entries <= 1`, do nothing; otherwise update `target_idx = MOD(target_idx + delta, mlv_playlist_entries)`, set `mlv_play_stopfile = 1`, `mlv_play_paused = 0`.
     - Rapid presses of Left/Right/Wheel accumulate immediately in `mlv_playlist_target_idx` (e.g. 3 quick Left taps jump 3 clips back, rather than getting stuck re-evaluating the old filename).
     - After `mlv_play()` returns from the stopped clip, `mlv_play_task` atomically reads `target_idx`, adopts `cur_idx = target_idx`, copies `mlv_playlist[cur_idx].fullPath` to `mlv_play_current_filename`, clears `mlv_play_stopfile`, and starts the new clip.

### 5.3 EOS M Controls, OSD Layout & Info Display (`modules/mlv_play/mlv_play.c`)

1. **Key mapping while `mlv_play_rendering == 1` (`mlv_play_keypress_cbr` + `mlv_play_osd_task`):**
   - `MODULE_KEY_PRESS_LEFT` / `MODULE_KEY_PRESS_RIGHT`:
     - If `mlv_play_zoom > 0`: pan zoom X (existing behavior).
     - Else if OSD is visible (`SHOWN` / `FADEIN` / `FADEOUT`): move OSD cursor left/right (existing behavior).
     - Else (OSD hidden, default state): switch to **previous** (`-1`) / **next** (`+1`) RAW clip immediately (same as `MODULE_KEY_WHEEL_LEFT` / `MODULE_KEY_WHEEL_RIGHT`), and wake info bar redraw.
   - `MODULE_KEY_WHEEL_LEFT` / `MODULE_KEY_WHEEL_RIGHT`:
     - Always switch to previous (`-1`) / next (`+1`) RAW clip using `mlv_play_step()`, and keep the OSD state unchanged (do **not** fade in the bottom OSD bar on wheel turns; feedback comes from the top info bar `[idx/total]` redraw). *(Builder/designer call: on EOS M the wheel and 4-way buttons share the same physical dial, so fading in the 3-second OSD on wheel turns would hijack subsequent `LEFT`/`RIGHT` taps into OSD cursor movement and temporarily block `UP` → Canon gallery.)*
   - `MODULE_KEY_PRESS_UP`:
     - If `mlv_play_zoom > 0`: pan zoom Y up.
     - Else (when OSD hidden): shortcut to **switch to Canon native gallery** (sets `mlv_play_switch_to_canon = 1; mlv_play_render_abort = 1;`).
   - `MODULE_KEY_PRESS_DOWN`:
     - If `mlv_play_zoom > 0`: pan zoom Y down.
     - Else: open OSD (or no-op if already open) — safely consumed, never triggers ML menu ring.
   - `MODULE_KEY_PRESS_SET` / `MODULE_KEY_JOY_CENTER`:
     - If OSD hidden: fade in OSD.
     - If OSD shown: execute selected OSD item.
   - `MODULE_KEY_PLAY`: toggle pause/resume (existing behavior).
   - `MODULE_KEY_INFO`: toggle top info overlay (existing behavior).
   - `MODULE_KEY_MENU`: cleanly exit `mlv_play` back to Live View (`mlv_play_render_abort = 1`).
   - `MODULE_KEY_TOUCH_1_FINGER`, `MODULE_KEY_UNTOUCH_1_FINGER`, `MODULE_KEY_TOUCH_2_FINGER`, `MODULE_KEY_UNTOUCH_2_FINGER`: explicitly accepted in `mlv_play_keypress_cbr` and ignored (return `0`) so accidental screen touches never abort playback.
   - All other keys (including half-shutter `MODULE_KEY_PRESS_HALFSHUTTER` and `MODULE_KEY_REC`): exit `mlv_play` back to Live View (`mlv_play_render_abort = 1`).

2. **OSD menu items & buffer safety:**
   - Add `&mlv_play_osd_canon` (`"Canon"`) to `mlv_play_osd_items[]`:
     `<<`, `||`/`|>`, `>>`, `color`/`fast`, `all`/`exact`, `Canon`, `Del`, `Exit`.
   - Widen `osd_line` from `char[64]` to `char[128]` and `selected_item` to `char[32]`, using bounded concatenation (`strlcat`/`snprintf`) and 1-space padding (`" %s "`) so all 8 items (including `[delete? 5s]`) fit safely inside 720 px width without overflowing the buffer or screen edges.
   - Increase `mlv_play_osd_idle` from `1000` ms to `3000` ms so the user has comfortable time to select OSD options before auto-hide.

3. **Clip counter in info overlay:**
   - Show `[idx+1/total]` in `buffer->messages.botRight` alongside frame counter (e.g., `[3/12] 45/180`), and show basename (not full `B:/DCIM/...` path if long) cleanly in `botLeft` so the user always sees which clip in the playlist is playing.

### 5.4 Switching to Canon Native Gallery & Clean Lifecycle (`modules/mlv_play/mlv_play.c`)

1. **Order of initialization in `mlv_play_task`:**
   - Enter `PLAY_MODE` (`enter_play_mode()`), build playlist (`mlv_playlist_build()`) **before** clearing YUV VRAM (`vram_clear_lv()`).
   - If no playable RAW clip exists (`!filename && mlv_playlist_entries == 0`):
     - Clear only our small BMP dialog (`mlv_play_show_dlg(0, 0)`), call `canon_gui_enable_front_buffer(1); redraw();`, stay in Canon's `PLAY_MODE` without calling `exit_play_qr_mode()`, and clean up. Canon's native gallery image was never overwritten and is immediately usable!
   - Otherwise, spawn `mlv_play_render_task` and `mlv_play_osd_task` and clear screen (`mlv_play_clear_screen()`) before starting playback.
2. **Task shutdown synchronization (`mlv_play_leave_playback(int stay_in_canon_play)`):**
   - Track `static volatile uint32_t mlv_play_osd_running = 0;` set before creating `mlv_play_osd_task` and cleared right before `mlv_play_osd_task` returns.
   - On leave: set `mlv_play_render_abort = 1`, wake `mlv_play_osd_task` immediately (`msg_queue_post(mlv_play_queue_osd, 0)`), wait for both `mlv_play_rendering == 0` and `mlv_play_osd_running == 0`, drain & free all `frame_buf_t` buffers, and call `raw_set_dirty()`.
   - If `stay_in_canon_play == 0` (normal exit to Live View): `vram_clear_lv(); clrscr(); exit_play_qr_mode();` (existing behavior).
   - If `stay_in_canon_play == 1` (user selected `Canon` / pressed `UP`): `vram_clear_lv(); clrscr(); canon_gui_enable_front_buffer(1);` then re-enter Canon `PLAY_MODE` cleanly via `exit_play_qr_mode(); enter_play_mode();` while still holding `mlv_play_sem`, so Canon's `PlayMain` immediately decodes and paints the latest Canon photo/MOV onto YUV VRAM and shows Canon's native playback UI.
   - *(Note: `mlv_play_sem` is released only after the transition completes, preventing double-invocation during the transition.)*

### 5.5 Stability, Memory & Clip-Switch Fixes (`modules/mlv_play/mlv_play.c`)

1. **Fix `wavi_block` stack buffer overflow (`mlv_play_mlv`, lines 1713 & 1724):**
   - Change `mlv_rtci_hdr_t wavi_block;` → `mlv_wavi_hdr_t wavi_block;`
   - Change `memset(&wavi_block, 0x00, sizeof(mlv_rawi_hdr_t));` → `memset(&wavi_block, 0x00, sizeof(mlv_wavi_hdr_t));`
2. **Fix index building leaks, div-by-zero & read-only/full-card resilience (`mlv_play_build_index` / `mlv_play_get_index` / `mlv_play_load_index`):**
   - Guard progress calculation: `uint32_t pct = (size >= 1000) ? (uint32_t)((position / 10) / (size / 1000)) : 0;` (clamped `<= 100`).
   - Return an allocated `mlv_xref_hdr_t *` directly from `mlv_play_build_index()` (converted from `frame_xref_table`), attempt `mlv_play_save_index()` as a best-effort disk cache, and **always `free(frame_xref_table)`** on every normal and error exit path.
   - In `mlv_play_load_index()`: validate that `buf.blockSize >= sizeof(mlv_xref_hdr_t)` and `block_hdr->entryCount > 0` and `(buf.blockSize - sizeof(mlv_xref_hdr_t)) / sizeof(mlv_xref_t) >= block_hdr->entryCount` and `MLVI` header `fileGuid` matches `chunk_files[0]`'s `fileGuid` (if mismatch or corrupt `.IDX`, ignore it and rebuild!).
   - In `mlv_play_mlv()`: before dereferencing `chunk_files[in_file_num]` (line 1809), bounds-check `in_file_num < chunk_count`!
3. **Fix `mlv_play_close_chunks` leak (line 1385):**
   - Call `free(chunk_files)` after closing all `FILE *` handles (and handle `realloc` failure safely in `mlv_play_load_chunks`).
4. **Fix `mlv_play_raw` uninitialized `frameBufferAligned` & allocation (lines 2266-2276):**
   - Allocate with `buffer->frameBuffer = fio_malloc(buffer->frameSize + 0x1000);` and set `buffer->frameBufferAligned = (void *)(((uintptr_t)buffer->frameBuffer + 0x1000) & ~0xFFF);`, read into `buffer->frameBufferAligned`, and return `buffer` to `mlv_play_queue_empty` on every error/stop path (same pattern as `mlv_play_mlv`).
   - Also zero `frame_buf_t` with `calloc(1, sizeof(frame_buf_t))` in `mlv_play_enter_playback()` so no fields (`xBinSkip`, `yBinSkip`, `frameBufferAligned`, etc.) are ever uninitialized!
5. **Fix `mlv_play_mlv` full-queue stop loop & error buffer leaks (lines 1951-2003, 2117-2135):**
   - Add `break;` after returning `buffer` to `mlv_play_queue_empty` at line 2124.
   - On `fio_malloc` failure or `read_size` / `FIO_ReadFile` error or `mlv_play_decomp_buf` error: reset `buffer->frameSize = 0` when `buffer->frameBuffer == NULL`, return `buffer` to `mlv_play_queue_empty`, and jump to a single `cleanup:` label inside `mlv_play_mlv()` so `fps_timer`, `block_xref`, `mlv_play_decomp_buf`, and `mlv_play_decomp_suite` are ALWAYS cleaned up.
   - Check `frame_size == 0` before allocating/reading a `VIDF` frame (in case an MLV has `VIDF` before `RAWI` or corrupt `RAWI`).
6. **Fix clip-switch render flush race (`mlv_play_render_task` & `mlv_play_task`):**
   - Add a `volatile uint32_t mlv_play_render_flush` handshake: between clips in `mlv_play_task` (after `mlv_play()` returns and before clearing screen / loading the next clip), set `mlv_play_render_flush = 1` and wait until `mlv_play_render_flush == 0 || !mlv_play_rendering || ml_shutdown_requested`.
   - In `mlv_play_render_task`, at the top of `TASK_LOOP`, if `mlv_play_render_flush`: release `buffer_paused` (if held) back to `mlv_play_queue_empty`, drain any pending buffers from `mlv_play_queue_render` back to `mlv_play_queue_empty`, clear `mlv_play_render_flush = 0`, and `continue`.
   - Also keep `mlv_play_mlv()`'s `RAWC` handler setting local `rawc_block` only (remove stale writes to global `binning_skipping_x/y` from `raw_capture_info` at lines 1906-1907).
7. **Delete flow integration:**
   - Update `mlv_play_delete()` to remove `mlv_playlist_cur_idx` safely under `mlv_playlist_sem`, adjust `mlv_playlist_target_idx` to the next remaining clip (or previous if last was deleted, or abort if empty), so delete works cleanly with the new index-based playlist.

---

## 6. Verification Strategy

1. **Offline automated test suite (`contrib/mlv_play_test/`):**
   - Extract or `#include`-test the pure playlist logic (ExFAT empty entries, `ATTR_VOLUME`, short filenames, case-insensitive `.mlv`/`.raw`, `ML/` exclusion, chronological timestamp sorting + tie-breaking, case-insensitive `find`, wrap-around Prev/Next, rapid-click coalescing, delete-at-start/middle/end, `raw_movie_filename` fallback insertion) and index validation / `pct` calculation logic on host (via Python or C host test depending on available compiler).
   - Verify every single bug reproduces against the old logic and passes with the new logic.
2. **Build verification:**
   - Ensure strict C99 / ARM GCC 5.4 compatibility (no unsupported compiler extensions, no unresolved module symbols vs `EOSM_202.sym`).
   - Run full EOS M build (`make -C platform/EOSM.202 zip`) if ARM GCC toolchain is available locally or via CI (`.github/workflows/build-eosm.yml`), and verify `ML/modules/mlv_play.mo` md5 inside the zip matches `modules/mlv_play/mlv_play.mo`.
3. **Camera field test checklist (for the user on EOS M 2.0.2):**
   - Record 3+ short RAW clips (with different resolutions/presets if desired) plus 1 Canon `.MOV` / `.JPG`.
   - Press `PLAY` in Live View → latest RAW clip plays; info bar shows `[N/N]`.
   - Press **Left** and **Right** arrow buttons (and spin rear wheel) → smoothly switches across all previous RAW clips, wraps around from 1 to N and N to 1; rapid Left/Right taps skip multiple clips without hanging.
   - Press **UP** / **DOWN** during playback → **no** ML circular hold-progress ring appears; `UP` switches cleanly to Canon's native gallery showing `.MOV`/`.JPG`; `DOWN` opens OSD cleanly.
   - Touch the screen during `mlv_play` → does **not** abort playback.
   - Press `SET` → OSD appears (`<< || >> color fast/all Canon Del Exit`) cleanly within screen width, stays for 3 s; selecting `Canon` switches to Canon gallery cleanly; pressing `MENU` or half-shutter exits cleanly to Live View with intact Live View preview.
   - Test on an ExFAT card (64 GB+) and with 0 RAW clips on card (`PLAY` falls straight into Canon gallery).

---

## 7. Design Calls Made (For User Review)

The following choices were settled directly because they follow cleanly from EOS M hardware and Approach 1 without altering the core goal; any of them can be overridden before implementation:

1. **Wheel navigation keeps OSD hidden:** Turning the rear scroll wheel (`WHEEL_LEFT`/`WHEEL_RIGHT`) switches clips without fading in the bottom OSD (matching `PRESS_LEFT`/`PRESS_RIGHT`), preventing accidental 3-second OSD lockouts on EOS M's combined dial. OSD opens via `SET`, `DOWN`, or `PLAY`.
2. **Shortcut keys inside `mlv_play`:** `LEFT`/`RIGHT` (when OSD hidden) = prev/next RAW clip; `UP` (when OSD hidden) = quick switch to Canon native gallery; `DOWN` (when OSD hidden) = open OSD; `MENU` = exit to Live View; touchscreen = safely ignored (no accidental abort); half-shutter/REC = exit to Live View.
3. **Auto-fallback when no RAW clips exist:** Pressing `PLAY` with 0 RAW clips on the card falls straight into Canon's native gallery without erasing Canon's rendered playback image.
4. **Playlist rules:** Chronological ascending sort (`timestamp`, tie-break `fullPath`) with wrap-around; case-insensitive lookup; skip `ML/`, `MISC/`, `System Volume Information/`, empty ExFAT entries, and 0-byte files.
5. **Returning from Canon gallery:** No custom hotkey inside Canon's native Play mode (press `PLAY` to return to Live View, then `PLAY` again for `mlv_play`), avoiding conflicts with Canon's native playback controls.

---

## 8. Left to the Builder

- Exact helper function decomposition (e.g., whether pure playlist functions live in a small shared header `modules/mlv_play/mlv_playlist.h` included by both `mlv_play.c` and host tests, or directly in `mlv_play.c` with `#ifdef MLV_PLAY_HOST_TEST`).
- Exact semaphore/locking primitives inside `mlv_play.c` for `mlv_playlist_sem` (DryOS `create_named_semaphore` / `take_semaphore` / `give_semaphore` with short timeout).
- Exact formatting of `botLeft` / `botRight` strings within `SCREEN_MSG_LEN` (`64`) so filename + resolution + `[idx/total] frame/frames` never truncate awkwardly.
- Checking whether `mlv_play_trace_ctx` debug log lines should be added for playlist count / clip switches to make future field debugging effortless.
