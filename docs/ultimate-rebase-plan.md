# Tekken 6 on the ultimate base: the rebase plan

The branch `ultimate` starts as renut_nx_ultimate_base's whole tree at 8ebba818 (port 736; see
[ultimate-sync.md](ultimate-sync.md)). Tekken 6's own layer is grafted onto it, one piece per commit, following the
base's [rebasing-a-port-prompt.md](rebasing-a-port-prompt.md). The original project (tekken6-nx, branch master) is not
changed. The full per-file inventory is [ultimate-rebase-inventory.md](ultimate-rebase-inventory.md).

## Facts

| Item | Value |
|---|---|
| Game | Tekken 6, title ID `4E4D07FC`, XDK 2.0.8276 (Direct3D device of N&B title update 3's layout, 0x5E00) |
| Original project | tekken6-nx, master at fcea23f4 (after release 1.0.1, 6b29114e, plus SMAA default, docked 720, glare 0.5, the bulk removals and the skinning on the GPU, off) |
| Lineage | Started from katamari-nx ab15e3490 (commit 332a8f8c), before the base's port 1. The base took ports 398, 403, 404, 412 and 413 from release 1.0.1. |
| Reference build | The master NRO of 2026-12-07 (the console test X: 53.6 fps with the skinning on the CPU, 57.0 on the GPU, handheld, Cemetery) |
| Player's install | `switch/tekken6-nx/`: `tekken6-nx.nro`, `tekken6.toml` (`katamari.toml` still read) |
| Census scenes | Practice in Cemetery (rain, the heaviest stage), Mystical Forest, Arcade, the 2D character select, the movies |

## The order of work

1. **Codegen.** The two code generation rules Tekken needs and the base lacks (`[[switch_tables]] selector_mask` and
   detectJumpTable's "a table reaching an earlier function is rejected as a whole", sdk/src/codegen), then Tekken's
   codegen data in place of Katamari's (`renut_manifest.toml`, `renut_config.toml` in the base's key names,
   `overrides.toml`, `app/config/renut_*.toml`), and the Katamari lists emptied (hot edges, hot functions, indirect
   promotions, localized lists, `pgo/`, `pgo-inplace/`). Then `tools/codegen.ps1` and `post_codegen.py` in full.
2. **The app shell and the game's guest code.** `renut_app.h` (null device geometry, the root sector probe, the
   `\Device\Image` and Partition0 links, `tekken6.toml`), `tekken6_guest.cpp` (the 364 vtable thunks, the mid-asm
   hooks), the filesystem probes (IOCTL 0x24400, ASF sniffing), the CMake names (Tekken 6, the icon, the NRO name).
   The Katamari layer goes (katamari_keys.cpp's keys, its natives, tomls, dist, tools).
3. **The XDK 2.0.8276 renderer layer.** The device offsets and the 101 hook addresses applied to the base's d3d files
   (never the original project's d3d files over the base's): `tools/renut_device_offsets_tekken.py`,
   `renut_hook_map_tekken.txt` with the base's sigmatch tools, the 48-byte command buffer chunk, the vblank thread, the
   draw entry points, the widescreen functions. The base's flag-form hooks bound at Tekken's addresses.
4. **PC build to gameplay**, then `run_pc_verify.ps1` (0 differences), `built_ptr_scan.py`, the calling convention
   censuses.
5. **The game's renderer pieces:** the composite and SMAA before the HUD, docked 720, glare scale, the cube twin for
   Azazel (with XenosRecomp's cube flag and the container rule for XDK 2.0.8276), the motion blur gate, the shader
   keep list (the base's `renut_release_shaders.py --keep` form).
6. **The game's CPU pieces:** the skinning and particle natives, the skinned gather native, `localized_bulk.txt`, the
   WMV3 movie player, `tekken_cs_spin`, the worker cap.
7. **General work the base has in no form, each only if a test shows it is still needed on the base:**
   `tekken_vertex_raw_layout`, `tekken_pages_clean_neon32`, `tekken_snapshot_delta_grouped` (each against the base's
   own render-thread rounds first), the pulse latch for the rain stage's condition variable, `xam_all_users_signed_in`
   (the second controller), the frame-chain, ring cleaner and guest priority keys.
8. **The skinning on the GPU** (`skin_cs`, `tekken_skin_side`), last, as it was off in the reference build.
9. **The Switch build**, the not-exact censuses of the guide's step 6, hot functions (step 7), PGO + LTO on the
   console (step 9), and the console package with the player's install unchanged.

## Left behind

- Default-off helpers with no console gain: `tekken_stream_hash_backoff`, `tekken_vertex_copy12`,
  `tekken_vertex_fill_helper`, `tekken_texture_row_fast`, `tekken_texture_fill_helper`, the render thread's fill batch.
- Diagnostics: the frame chain report, the hang snapshot, the census keys, `tekken_diag_*`, `tekken_memsnap`,
  `tekken_diag_2d.cpp`, `input_capture_hold_minus`.
- The XCTD bridge (`xfile.cpp` environment switches, `tools/xctd.c`, `build_xctd.bat`): opt-in, unused.
- What the base already has in a later form (inventory section 3): the async present, the address waits, the mutant
  fast paths, the exact PulseEvent, the strip markers (`rr6_strip_markers`), the `language` key (replaces
  `tekken_language.cpp`), the ME stubs.

## Open points

- Ryujinx: the guide checks every step in the emulator; the original project tests on the PC, then on the console.
- The console test of the rebased build against the reference build (ABBA), and a new PGO profile, need console sessions.

## Progress

| Step | Commit | What is in |
|---|---|---|
| Base | 601125a3 | The base's tree at 8ebba818, unchanged |
| 1 | ebfa33ff, f4486864 | `selector_mask`, `jump_table_reject_earlier_target` (a renut_config.toml key, off by default); Tekken's codegen data, Katamari's lists emptied |
| 3 | ef54ecd3 | Every `BANJO_RENUT_HOOK*` of d3d/hooks at Tekken's address (348 matched by hook function and Direct3D name from tekken6-nx's files, 8 by hand: the base's unused-argument lock forms, `D3DVertexShader_Bind_flags_hook`, the gamma flag forms, Begin/EndTiling); no two hooks share an address |
| 3 | 63d76f30 | The device at N&B's layout (132 lines by `renut_device_offsets_tekken.py`, 4 by hand), Tekken's guest data addresses and two guest imports |
| 2 | 7c88889e | The app shell (root sector probe, null device geometry, IOCTL 0x24400, the links, the vtable thunks, `tekken6.toml`), the 48-byte last snapshot chunk, the forwarder "auto", the Switch defaults; the Katamari movie hooks and game files out |
| 4 | c0c0b898, 0d045c98, d5b713c8 | Host and toolchain scripts at this project's paths; two comments the hook rebase left uncommented. Codegen 203 files, no jump-table warnings; the PC build links |
| 3 | cdd2fc66 | tekken6-nx's 60 Hz vertical blank thread (device +0x40A0 / +0x40A4). Without it the boot stopped right after the device was made: every guest thread waiting, the main one in `NtSignalAndWaitForSingleObjectEx` under `sub_824BD200` (stack dump at 20 s) |

| 5 | 7ee70c37, 0a6cfd51, 286ca535, 1039f7a9, 4b200a70 | Tekken's final composite for SMAA and the HUD scale (D1B17C6623378102, `banjo_renut_composite_min_width` 1280); `tekken_glare_scale`; the blur gate, console language and worker cap files; XenosRecomp's one-container rule; the cube twin for Azazel (the recompiler's cube flag bits, `CubeTwinSlotLocked`, the FillTextures pass) |
| 6 | e91b231b, fa226d26 | The skinning and particle natives, the WMV3 movie player and its ASF sniffing in `xboxkrnl_io.cpp`; `render_census.h` as no-ops; `localized_bulk.txt` (982 copies) |

PC runs of cdd2fc66 (2026-12-11):
- Attract loop, 150 s: Dolby logo, title, attract movies, no crash; 60 fps from the third 10 s window.
- `run_pc_verify.ps1`, 300 s, with tekken6-nx's PC save profile and the Arcade input script: main menu, NOW LOADING,
  an Arcade fight (Lili against Panda, models, stage and HUD as in tekken6-nx), the continue screen and back to the
  menu, the lost fight saved. 0 differences in every `[verify]` line; 60 fps after the loads (1 % low about 50).
- No save data, `headless = true` (a message box answered at once with its focused button, as the Switch does):
  "Create Save Data", `XamContentCreate` (mode 4) creates the three files at tekken6-nx's sizes, the new-profile
  intro plays. With `headless` off the PC's ImGui message box closed about 0.1 s after it opened, before any input,
  and the game then waited on the storage device screen; the Switch path does not use that dialog.

PC run of e91b231b (2026-12-12, `run_pc_verify.ps1` with the Arcade script started at 50 s): main menu, an Arcade fight
(Lili against Julia: models, stage, HUD clean), the roulette screen, back to the menu, the fight saved. 0 differences;
SMAA on every fight frame (600 a 10 s window). No `[cube]` line (Azazel was not met). The WMV3 player found the movies
and their configuration, but every frame was decoded by the game ("call outside sub_825D6328": the capture hook never
saw the call), as tekken6-nx's player was never seen working either (its PC build had no FFmpeg WMV3).

PC runs of the bulk copies (2026-12-12): with all 981, the verify guard found three that differed from the original
three passes in a row (sub_82533C00 and sub_825341F0: v0 FLT_MAX where the original has a NaN; sub_82196F18: a byte
0x00 where the original stores 0x41). They are commented out in localized_bulk.txt (224c91e6). With the 978 left: 0
differences in the verify run (915 copies reached, 90.5 M calls compared) and in a plain run (783 reached); the plain run
holds 60 fps in the fight (1 % low 52-54). The verify run drops to about 16 fps in the fight: the comparator's cost, not
the copies.

Also grafted: tekken_cs_spin (9283a5f5, with the Switch defaults for it, the glare scale and the native particles; the
frame-chain and sound-thread priorities it was measured with came later, 4412892a), and --keep reading Tekken's plain
list in renut_release_shaders.py (cfb158d3; the base already reads the installer's package first, then the NRO's own).

First Switch build (2026-12-12, dev, copies in place, no PGO): the PC deko3d tools (spirv-cross is generic and was
copied; uam was built from this tree, the base's differs), tools/switch_shaders.ps1 (6872 shaders, 0 failures, a 16.8 MB
package), then tools/build_switch.bat: renut.nro 92 MB. Ryujinx (the shared ryu-data SD, tekken6-nx's package, pipeline
cache and save set aside for the run and restored): boot, movies (FFmpeg's WMV3: 150 frames, 0 by the game), main menu,
an Arcade fight with the HUD, the result saved; no shader missing, no compile failure, no crash. Fight 27-47 fps in the
emulator, as tekken6-nx's release NRO there (27-45): the emulator is no measure of the console.

Release note: tekken6-nx's installer carries tekken6-nx's translator and uam; a release of this tree needs both rebuilt
from it (the package tag differs), and docs/release.md is still to be carried over.

The widescreen hooks stay off (`KATAMARI_BANJO_ADDRESS_HOOKS` 0), as in tekken6-nx.

Step 7, the rest of tekken6-nx's own fixes and optimizations (2026-12-12):

| Commit | What |
|---|---|
| 8846dfaf | The installed package's tag `renut7-ultglsl1` (tekken6-nx's is `renut7-bnxglsl1`): this build never reads tekken6-nx's package. A release needs the installer's `INSTALLED_TAG` changed to match |
| bf7845fc | The rain stage's pulse latch (`thread_pulse_latch_names`, "RainCondvar"): a PulseEvent that finds nobody waiting is kept for the next wait. On the Switch's address-wait path with `thread_event_pulse_exact`, `thread_mutant_acquire_fast` and `thread_semaphore_address_wait` on (Switch defaults) |
| 10203a6a | `xam_all_users_signed_in`: pads 2-4 count as signed-in local profiles (the second player's controller in Versus); the missing gamer picture is transparent, not a white square |
| 4412892a | `tekken_frame_chain_priority` 58 (the main thread and the skinning workers that release its per-frame semaphore) and `tekken_guest_priority_raise` 57 (the game's raised threads, its sound among them, kept above that) |
| 4629e43e | `tekken_vertex_raw_layout`: word-copy vertex streams keep the guest's offsets and are bound with the guest's stride (one bulk swap, shared by every declaration). The deko3d half sits beside asura-nx's `vtxStateChecked` (off), which takes the given strides itself |
| 157bcccc | `tekken_pages_clean_neon32`: PagesClean's 32-page block, in the loop that `renut_card_groups` leaves ranges to |
| ae0d45c2 | r2 = 0x20000000 at thread start (Xenia's contract); `mw3_thread_cpu_inherit` on for the Switch (tekken6-nx always kept an unpinned child on its creator's hardware thread) |

Already in the base in its own form, so not grafted:
- The ring cleaner's priority: `blur_renut_ring_cleaner_priority` 0x2D, the value of `tekken_ring_cleaner_priority` 45.
- The grouped snapshot-delta compares: `banjo_renut_delta_masks` (on), the same `Lines64DifferMask` per run.
- The auto-reset SetEvent hand-off and SignalAndWait's arming: on the Switch the base's event address waits
  (`thread_event_address_wait`, on) release a blocked thread directly, strict with `thread_event_pulse_exact`, and a
  SignalAndWait arms its wait before it signals.
- The message box's pad input: `xam_message_box_pad`.

Checks of step 7 (2026-12-12; the PC build with 6 jobs, 14 filled the 16 GB machine; build_pc.bat now reads JOBS):
- PC, plain run with the Arcade script: main menu, an Arcade fight (Lili against Heihachi), back to the menu, the lost
  fight saved. 0 differences; 60 fps in the fight (1 % low 38-54).
- Switch build: XThread::thread_name() added for the priority lines (Switch-only code the PC build does not compile).
- Ryujinx, 280 s: boot, menu, an Arcade fight (Lili against Panda) to the post-fight save. Models whole (the vertex raw
  layout on), no missing shader, no crash. Fight 43-47 fps in the emulator against 27-47 before step 7. One
  "[frame_chain] priority 0x3A ... Main XThread: set" line; mw3_thread_cpu_inherit lines; no pulse latch line (no rain
  stage met) and no guest priority line.

First console run (2026-12-12, package Y2, Cemetery practice): 53.4-55.6 fps in the rain, all four cores busy
(CPU 417-464 % of 400 %), main thread 94 %, render thread 88 % (12 ms a frame), GPU 12.4 ms; audio clean (0 requests
without data), the rain latch used 100 times, no visual fault with the motion blur. Only the main thread took the
frame-chain priority: this base numbers the guest handles differently, F8000080 was no longer the frame's semaphore
and none of its releasers was raised (tekken6-nx raised main and four workers). tekken_frame_chain_object is now
"auto": the semaphore the main thread waits on most often, chosen every 600 of its semaphore waits. Package Y3
carries it. Console run of Y3 (Cemetery practice ~3 min, then Mystical Forest ~1 min): "[frame_chain] auto: semaphore
F8000084 (599 of the main thread's last 600 semaphore waits)", then main and the five XT@82526188 workers raised to 0x3A.
Cemetery 55.6-57.7 fps (19 windows, mean ~56.8) against Y2's 53.0-55.6 (22 windows, mean ~54.7); 1 % lows alike (21-27);
main now ~92-105 % CPU (Y2 85-95 %), waiting ~20 %. Mystical Forest 59.4-59.7 fps. A new stage's first load still
compiles shaders (a 9 s stall at Mystical Forest). These builds have no PGO yet.

PGO (in place, `pgo-inplace/`, not committed): the instrumented NRO (`-DBANJO_PGO=generate -DBANJO_SWITCH_LTO=ON`,
app/out/switch-pgo-gen) played about 67 minutes on the console (Arcade and ghost battles on several stages, menus,
results), no crash; one stream of 7.6 MB, merged by tools/pgo_merge.py into 539 .gcda files (largest arc count
1.4e10). The PGO+LTO NRO (app/out/switch-pgo-use, without BANJO_RENUT_RELEASE_SHADERS so the shaders stay inside it for
tests) built with no profile mismatch: package Z1. Console run of Z1 (2026-12-12, handheld, about 26 minutes: Cemetery
practice first, then Arcade; no crash): 154 windows of 10 s, mean 58.2 fps, median 59.2, 59 % of them at 59 fps or more
(Y3's run: 36 windows, mean 55.9, median 57.0, 16 %). The first stage (Cemetery, as played; the log does not
name stages): 58.5-59.6 fps over 10 windows (mean ~58.8, 1 % lows 16-24) against Y3's 55.6-57.7 (mean ~56.8). Arcade
mostly 59.5-59.8; the single windows at 33-50 fps fall between fights (loads).

Visual faults seen during that session (screenshots), never seen in tekken6-nx v1.0.1: the fight HUD's rank
badges and life bars at the wrong size or place, a character's limbs drawn twice (two pairs of boots), a black
rectangle over part of the screen, a results screen with a second, larger copy of the winner in its lower part. The
PC build (Vulkan) ran 10 minutes of Arcade with banjo_renut_store_cards_verify: 0 copies changed under clean cards and
no fault in 59 captures, so the faults are of the Switch's renderer. That verify turns off PagesCleanImpl's NEON blocks
(and the PC has none), so they are not proven by it. Package Z2: the Z1 NRO with three tomls, each turning off one group
of suspects (A: the 64 sasrt-nx GPU-round items on by default; B: tekken_vertex_raw_layout and
tekken_pages_clean_neon32; C: renut_card_groups, renut_page_serial_supers, renut_page_serial_groups,
renut_vertex_halves_one_pass). Reviewed and not at fault: the raw layout's stride binding (the same logic as
tekken6-nx's, consistent with the base's vsInputMask path), CardsClean32 (the same views as the 16-page block), and
renut_vertex_halves_one_pass (raw streams never take it).

Console runs of Z2/Z3 (2026-12-12, handheld, the Z1 NRO): A (the GPU-round items off) 7 min, 54.1 fps mean, one brief
flicker of the top HUD; B (both tekken6-nx grafts off) 10 min, 58.0 fps, no fault; B1 (tekken_vertex_raw_layout off)
12 min, 57.9 fps, no fault; B2 (tekken_pages_clean_neon32 off) 6 min, 58.0 fps, no fault; everything on again 4 min, no
fault. No single graft explains the faults, and the grafts bring no frame rate on this base (B 58.0 against Z1's 58.2).
Not settled: whether the faults belong to the instrumented PGO build (other timings: counters in every function) or need a
long session (that one was 67 minutes; these 4-12).

Menu and controller defaults (2026-12-12, from players' reports; package Z4, not yet on the
console): the game menu opens on L3 + R3 (`input_menu_combo = "LSTICK+RSTICK"` in the built-in settings; the menu row's
default follows); the Switch button layout by letter by default (`input_xbox_layout = false`, the player's file and the
menu row's default; a file written by an earlier version keeps its `true`); the glare (`tekken_glare_scale`) is a menu row
(1x, 0.5x, 0) and is read at each glare resolve, so it changes at once; L+R+ZR no longer opens the system's controller
applet (`input_lr_zr_controllers = false`; a player with L, R, ZL and ZR mapped to combos opened it mid-fight), and the
menu has a Controllers row that closes the menu and opens it (queued on the UI thread:
`rex_input_show_controller_applet_deferred`); in handheld mode with the console's own Joy-Cons attached, they are player 1
and No1-No3 players 2-4 (`input_handheld_player_one = true`; after undocking, the pad used on the TV kept player 1, so the
handheld was player 2 and did nothing in the game). PC build and the Switch PGO+LTO build: no error, no profile warning.
Console run of Z4 (docked and handheld): the menu on L3 + R3, the Switch layout, L+R+ZR going to the game and the handheld
as player 1 after undocking all as intended; the resolution followed the console mode at once (1920x1080 to 1280x720 and
back). The glare row changed the key but not the image: on the Switch the base's colour hand-over
(banjo_deko3d_color_handover) left the glare blur's resolve in its target's image, so the scaled copy was never drawn
(a log line counting the glare's draws and scaled resolves: 1 scaled resolve in thousands of draws on the Switch, every
one on the PC, which has no hand-over). Fixed: a glare resolve with a scale other than 1 is not handed over (console run
Z6: the scale applies at once from the menu). The glare's default is now 0 (none), the menu row's too;
a player's file written by an earlier version keeps its 0.5. Frozen screenshots in those runs came from the Status
Monitor overlay in its Mini mode, not from the game (without it the captures are right).
Later console play (Z7 build): two players each on one Joy-Con held sideways (dual mode) both work.

What stays out of tekken6-nx: diagnostics (`tekken_blur_readback`, `tekken_frame_chain*`, `tekken_hang_snapshot`,
`thread_stall_report_s`, `tekken_cs_trace`, the census and `tekken_diag_*` keys, `tekken_wmv3_bench*`), default-off
experiments that showed no console gain (`tekken_stream_hash_backoff`, `tekken_vertex_copy12`,
`tekken_vertex_fill_helper`, `tekken_texture_row_fast`, `tekken_texture_fill_helper`, `tekken_hand_skin_gather`), and
`tekken_saltynx` (off).

### Frame pacing: the 10 s report off the SD (2026-12-12)

The Z1 console profile (26 min, Cemetery then Arcade): 265 % of the 400 % CPU in fights, the game thread 58 % of a
core, the render thread 49 %; no thread at its limit. The slowest frame of every 10 s window fell at its first
0.1-0.3 s: the renderer's 10 s report, built on the game thread at its Swap, written with spdlog's synchronous file
sink (log_file_writer = false in the built-in defaults, from katamari-nx's skeleton): 41-162 ms, median 57 ms ("the
last 10 s report took"). log_file_writer is now on (no log, the default: no file and no writer thread). Tekken's
streaming thread also looks for the utility drive (cache:\) about once a second: three lines each time; a path that
fails again and again is now logged at its 1st, 2nd, 4th... failure (about 4,000 lines a session to 20).

Console run Z7 (the same toml as Z1: the fps counter and an info log; Cemetery for 3-4 min, then Arcade to the end):

| | Z1 | Z7 |
|---|---|---|
| the 10 s report on the game thread | median 57 ms (max 162) | median 0.99 ms (max 3.6) |
| mean fps (10 s windows) | 58.15 | 58.93 |
| windows at 59 fps or more | 59 % | 69 % |
| mean 1 % low | 19.8 fps | 30.3 fps |

The slowest frames are no longer at the report. Players' builds have no log, so this changes test measurements, not
what players saw. What is left in Z7: shader compiles the first time a shader is seen (12 draws waited, 5.5 s in all;
gone once the DKSH cache holds them, and the release's installer makes that cache). One moment of the "YOU WIN" text
drawn wrong after the last Arcade fight (seen once, too short to capture).

### Skinning output without the render thread's swap: `tekken_skin_side = 5` (2026-12-12, PC only)

New mode, off by default (`tekken_skin_side = 0` stays the default and mode 0's code path is unchanged):
- **Worker** (`tekken_skin_native.cpp`, `RingCopyOut`): the job writes its guest output as in mode 0. Then it swaps
  that output 4 KB at a time into a cached scratch buffer and memcpy's it into the renderer's ring, in host order. It
  registers the range by physical start; a later job over the range replaces the entry. If there is no room, the job
  forgets the range and draws convert guest memory as before.
- **Ring** (`draw.cpp`, `SkinRingLocked`, `VideoState::skin_ring`): a 32 MB plume upload buffer (VERTEX), mapped once
  and kept mapped, made at the first raw stream draw. It is not CPU-cached, so no flush is needed before a submit.
- **Bind** (`BindStreams`): a raw 8in32 stream that exactly matches a registered job (same physical start, stride and
  count) binds the ring at the job's place. There is no conversion and no copy.
- **Guard** (one mutex over the head, the registry and the marks): each bind lowers its frame slot's mark to the
  bound place. `ReleaseCacheCopiesLocked` (DrainSlot, after the slot's fence is waited) clears the slot's mark. A
  worker never takes space that would overwrite a place an unfinished slot bound. A bind is refused if the place has
  been reused since the job was registered.
- **Fallback:** guest memory is still written, so every refusal converts correct, current guest data as in mode 0.
  This also covers non-raw readers and the whole-buffer paths.
- **10 s line:** `[renut] skinning zero copy (tekken_skin_side 5): ...` (binds, jobs, MB written, fallbacks by reason).

PC (D3D12), Arcade script, 180 s each, `--tekken_vertex_raw_layout=true` (`out/pc_runs/skin5`, `skin5_ref0`):
- Mode 5: ~200,000 stream binds from the ring per 10 s in the fight (~2.5 GB not converted). ~90,000 jobs put in the
  ring (~1.24 GB, ~2 MB a frame). 0 fallbacks of every kind. Characters drawn correctly in the captures. No new
  warnings.
- Render thread busy in the 60 fps fight periods: mode 0 3.44-3.79 ms a frame (mean ~3.6), mode 5 2.75-3.16 (mean
  ~2.9). The stages differed (random stage), so this is only indicative.
Console (Z8, 2026-12-13): the same NRO, Cemetery practice, Lili vs Lili, handheld, ~5 min each:
- Mode 5 worked: ~200,000-250,000 binds from the ring per 10 s, 0 fallbacks of every kind, no wrong characters seen.
- Steady fight windows: render thread busy mode 0 ~11.3 ms a frame, mode 5 ~8.6 ms (about 2.7 ms less). GPU the
  same (~13.3 ms).
- But the game got slower: mode 0 ~58.7 fps (median frame 16.62 ms), mode 5 ~57.0 fps (median 17.12 ms). 1 % lows
  about the same (~40 fps). The player also felt mode 0 smoother.
- So the render thread is not what holds the frame. The likely cost is the workers' extra copy into the uncached
  ring (they still write guest memory too), which the game thread waits for. Not measured directly.
- Decision: the default stays 0. Mode 5 stays in the code as an option.

### The main thread's profile in a fight (Z9, 2026-12-13)

Same NRO as Z8, mode 0, `switch_profile_stacks = true`, Cemetery practice, Lili vs Lili, handheld, 21 blocks of 10 s
(the sampling itself costs CPU: 384 % of the 400 % in the fight, against ~345 % in Z8 without it):
- Main XThread ~80 % of a core, 23 % of its samples waiting in the kernel. Render thread ~70 %: `ConvertVertices`
  34 % of its samples, `FastDrawLocked` 18 %.
- The main thread has no dominant function. The largest is `sub_825234A0`'s generated copy (14.8 %), and 13.8 % of
  all its samples fall in one loop inside it: the inlined `sub_82533C00` (the gather of 48-byte elements into a
  contiguous buffer, with their average), stalled on the source loads. Everything else is under 4 % each.
- That loop is the one `tekken_hand_skin_gather` (a native with the source prefetched) already targeted; on the
  console it did not lower the main thread's time (2026-11-24), and it is not in this branch. So no cheap win is left
  there: the loop waits on memory, not on instructions.
- With ~345 % of 400 % in use in a Cemetery fight, the frames' 11-25 ms spread looks like CPU contention more than
  one slow function. Not proven: the profile has stacks only for the hitches.

### Core layout on the console (Z10, 2026-12-13)

`banjo_renut_core_layout` (the guest main thread pinned to core 0) with the new `tekken_core_layout_others_mask` (the
other guest threads' mask) and `asura_guest_workers_round_robin`. One NRO, Cemetery practice, Lili vs Lili, handheld,
~4-5 min each; means over the fight windows:

| | fps | 1 % low | median / 90th / 99th frame (ms) | windows at 59 fps or more | CPU total |
|---|---|---|---|---|---|
| A: as before | 59.70 | 37.4 | 16.64 / 19.80 / 24.08 | 19 of 22 | ~340 % |
| B: main on core 0 alone, others cores 1-2 | 55.53 | 30.6 | 17.62 / 22.91 / 28.48 | 0 of 16 | ~290 % |
| C: main pinned to core 0, others cores 0-2 | 59.69 | 37.5 | 16.61 / 19.85 / 24.46 | 19 of 21 | ~340 % |

- The layout was applied (the profile's masks: main 0x1, the others 0x6 or 0x7, preferred cores spread).
- B is clearly worse: the other threads on two cores, one shared with the render thread, cannot keep up, and the
  main thread waits for them (the CPU total drops). The player felt it too. C is the same as A.
- The profile shows why pinning alone does nothing: the game's own skinning workers run at priority 0x3A, the main
  thread's own, and XT@824F0250 at 0x39, above it. So on its core the main thread time-slices with them.
- Default stays off. Next: C with the main thread at 0x30 (`asura_guest_main_priority_30`).

Z11 (same NRO, C again and D = C + `asura_guest_main_priority_30`): C 57.02 fps, 1 % low 37.0, median frame 17.33 ms;
D 57.15, 35.7, 17.35. The same, because D's priority never held: the profile shows the main thread at 0x3A in both.
`tekken_frame_chain_priority` (58 = 0x3A in the defaults) raised the frame chain's waiters once its "auto" object was
known (after 600 waits, so after the first Swap's 0x30) and so set the main thread back down to 0x3A. That raise now
leaves a thread already above it where it is. (C itself ran ~2.7 fps lower than in Z10: the session matters, so only
runs of one session are compared.)

Z12 (the fix in, same session): the main thread held 0x30 in D ("already at 0x30, above 0x3A: left there"; profile
0x30, core 0 alone).

| | fps | 1 % low | median / 90th / 99th frame (ms) | windows at 59 fps or more |
|---|---|---|---|---|
| C: layout, main at 0x3A | 59.55 | 34.7 | 16.61 / 19.64 / 24.89 | 13 of 16 |
| D: layout, main at 0x30 | 59.11 | 30.5 | 16.76 / 19.62 / 26.10 | 14 of 20 |

No gain; the 1 % lows and the 99th percentile were a little worse. With Z10, the conclusion: where the main thread
runs and at what priority is not what spreads the frames. `banjo_renut_core_layout`,
`tekken_core_layout_others_mask` and `asura_guest_main_priority_30` stay off by default.
