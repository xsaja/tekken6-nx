# Tekken 6 port (PORT) onto renut_nx_ultimate_base (BASE): rebase inventory

PORT = tekken6-nx (master, 86 commits over 332a8f8c, 194 files changed). BASE = renut_nx_ultimate_base (8ebba818, port 736). Read-only; nothing was edited or built.

Legend: a = Tekken's own layer to graft; b = base already has it (port number / key); c = general work the base lacks. "a+b" etc. = the file mixes pieces. doc = documentation or Katamari dist leftovers. E column: Y = file exists in BASE, N = new file there.

## 0. Counts

| Item | Count |
|---|---|
| Files changed in PORT since 332a8f8c | 194 (148 exist in BASE, 46 do not) |
| Files by class (whole-file) | a 82, b 40, c 28, doc 22, mixed: a+c 10, a+b 7, b+c 5 |
| Port cvar defines added | 200; 65 not defined in BASE (see section 4) |
| Player toml key lines | 12 (frame_cap, user_language, 2 tekken_*, 2 banjo_renut_*, 3 input_*, [input_p1], [input_p2]); 2 missing in BASE (tekken_blur_always, tekken_glare_scale) |
| BASE Katamari-layer items checked | 31 of 31 present |

## 1. Lineage notes that change the work

- The PORT started as a copy of katamari-nx (ancestor of BASE) at 332a8f8c plus Tekken codegen data. Every file the port did not touch still equals the Katamari original, so for those the base's own version wins.
- BASE already took from tekken6-nx v1.0.1 (6b29114e = local 595599eb): ports 398 (kernel_sigwait_alertable_r6 on, xam_message_box_pad on, loop_locals open-block fix), 403 (thread_mutant_acquire_fast, off), 404 (thread_event_pulse_exact, off; no pulse latch), 412 (game_xex() in post_codegen.py), 413 (D3D12 stencil reference in plume_d3d12.cpp). Port 398 explicitly left out: D3D vblank callback (XDK 2.0.8276 offsets), xam_all_users_signed_in, cube twin, forwarder id "auto", codegen jump-table options, PC pointer-return offset, raw vertex layout, diagnostics.
- Work after v1.0.1 (not in BASE): SMAA default composite D1B17C6623378102 + banjo_renut_composite_min_width (12-06), docked render 720 (12-07), glare scale (12-07), two bulk copies removed from localized_bulk.txt (12-07), skinning on the GPU phases 1-3 (12-07, off), docs.
- XDK layout: Tekken is XDK 2.0.8276 (N&B layout, device size 0x5E00); BASE Renut is Katamari's 2.0.5632 (0x5700). This is the single biggest graft: `d3d.h`, `d3d_native.h`, `d3d_native_state.cpp`, `hooks/*.cpp` of PORT carry ~152 remapped offsets and 101 hook addresses. BASE tooling to regenerate: `tools/xdk_sigmatch.py`, `renut_sigmatch.py`, `xdk_*_sigs.json`; PORT tools: `renut_device_offsets_tekken.py`, `renut_hook_map_tekken.txt`, `renut_hook_remap_tekken.py`. Do not copy the PORT's d3d files over BASE's (BASE d3d files carry 700+ ports); apply the offset/hook remap to BASE files.
- Codegen: the base's codegen data is a superset (keys, 104 shards). `selectorMask` (`[[switch_tables]] selector_mask`, two dispatchers 0x8256D5E0 / 0x8256CBF0) exists only in the PORT sdk/src/codegen (config.cpp, function_types.h, builders/control_flow.cpp): BASE has no `selectorMask` (grep empty). The detectJumpTable change (a table whose entries reach an earlier function is rejected as a whole, function_scanner.cpp ~1799) is also missing in BASE (BASE: `if (jt.targets.empty()) return nullopt; break;` at ~1855). Both are category (c) and REQUIRED for Tekken (they are in the files list git diff 332a8f8c only through the skeleton commit, so they do not appear in the 194-file list; they are listed here because the rebase needs them). Also BASE `docs/codegen-crash-fixes.md` row mentions `indirect_calls` (port 5), same as Tekken's `indirect_calls = [0x82390788]` form: b.

## 2. Category (a): Tekken game layer to graft (PORT path -> BASE hook-in)

| # | Piece | PORT path(s) | Purpose | BASE file(s) to hook into |
|---|---|---|---|---|
| a1 | Codegen data | `app/overrides.toml` (226 lines), `app/renut_manifest.toml`, `app/config/renut_funcs.toml`, `renut_hooks.toml`, `renut_crt.toml`, `app/renut_config.toml` | functions list, switch tables (selector_mask), mid-asm hooks, rexcrt memcpy 0x826A1130 / memset 0x826A03B0, indirect_calls 0x82390788, register-diet keys, setjmp 0x826C8510 / longjmp 0x826C81F0, `non_argument_as_local_keep` (80 addresses) | same-named files in BASE app/ (replace contents, these are the Katamari layer); `app/config/hot_edges.txt`, `hot_functions.txt`, `locals_optout.txt`, `lr_write_same_choice.json`, `r1_local_choice.json`, `indirect_promotions.txt`, `indirect_no_cache.txt` (port empties them, content was Katamari's) |
| a2 | Guest thunks and mid-asm hooks | `app/src/tekken6_guest.cpp/.h`, `tekken6_vtable_thunks.inc` | 364 vtable tail-call thunks registered with `FunctionDispatcher::SetFunction` before guest start; hooks 0x8251C1FC (startup spin yield), 0x82219DB4/0x82219A28 (internal 3D res 1024x576), 0x821AB410 (1024x1024 offscreen 0x20000004) | `app/CMakeLists.txt` RENUT_SOURCES; call from `RenutApp::OnPostLoadXexImage` in `app/src/renut_app.h` |
| a3 | App shell | `app/src/renut_app.h` | `null_device_sectors_per_allocation_unit=0x40`, Partition1 root-sector probe, symlinks `\Device\Image` and `\Device\Harddisk0\Partition0` -> Partition1, `tekken_saltynx`, `tekken6.toml` with katamari.toml fallback, paths_given wizard skip, `REX_SWITCH_FALLBACK_EXE=/switch/tekken6-nx/renut.nro` | BASE `app/src/renut_app.h` (BASE has game_menu.cpp and `language` cvar: keep) |
| a4 | Filesystem probes | `sdk/src/filesystem/devices/host_path_entry.cpp`, `host_path_file.cpp/.h`, `host_path_device.h`, `null_device.cpp/.h`, `sdk/src/system/runtime.cpp`, `sdk/include/rex/runtime.h`, `sdk/src/kernel/xboxkrnl/xboxkrnl_io.cpp` | Josh root-sector probe (EnableRootSectorProbe), NtDeviceIoControlFile 0x24400 image-mount probe, ASF sniffing (TekkenLastAsfRead), null device geometry | same-named SDK files in BASE (BASE has none of these symbols) |
| a5 | Natives | `app/src/cpu/tekken_skin_native.cpp` (REX_HOOK_RAW sub_82548758, sub_825481F8, NEON; `tekken_native_skin`, `_bones`, `_prefetch`), `tekken_particle_native.cpp` (sub_822E05C0, sub_822E10F0; `tekken_native_particles`), `banjo_hot_guest.cpp` (`tekken_hand_skin_gather`), `hot/hand.txt` (`82533C00 exact=v0`), `hot/banjo_hand_natives.h`, `hot/localized_bulk.txt` | CPU speedups for skinning, rain/snow, skinned gather, 982 bulk copies | BASE `app/src/cpu/banjo_hot_guest.cpp`, `hot/*` and CMake RENUT_SOURCES (Katamari natives n_82C111C0, n_82759C98 and `katamari_hand_*` keys to remove) |
| a6 | Video | `app/src/cpu/tekken_video_wmv3.cpp` (+ `tekken_wmv3_bench.cpp`, `tools/wmv3_bench_extract.py`) | XMV player WMV3 via FFmpeg: hooks sub_825CF600, sub_825D6328, sub_825EA6F8 and the I/P functions (`tekken_video_wmv3_native/_shadow/_diag`) | BASE already compiles FFmpeg WMV3 (sdk/thirdparty/FFmpeg/config.h includes config_masseffect_wmv3.h; port 267). Link libavcodec/libavutil in CMake. BASE `katamari_wmv_ffmpeg.cpp` is Katamari-only. |
| a7 | XDK 2.0.8276 renderer layer | `d3d.h`, `d3d_native.h`, `d3d_native_state.cpp`, `hooks/{device,draw,resource,shader,state}.cpp`, `guest/command_buffers.cpp` (TakeLastChunk 48 B), `guest/widescreen.cpp` | N&B offsets (kDeviceAllocSize 0x5E00), state tables 0x827D6A20 / 0x827D6EE0, kFormatTable 0x82092B00, kFullViewport 0x82092A50, kGameNoLargePagesVa 0x8297EB78, kHiZOwnerVa 0x82980620, XMemFree sub_824C6550, GetCurrentThreadId sub_826B5528, kVdGlobalDeviceImportSlot 0x820007BC, kGlobalQwordVa 0x827D6FD0, 101 hook addresses, vblank thread 60 Hz (callback device+0x40A0, count +0x40A4), draws sub_826B6828 / sub_826B6C18, HOOK_RAW sub_824DD2C8 and sub_824DD928 (BASE has sub_824EFBC8, sub_824F0150) | BASE same files; remap with sigmatch tools; bind BASE's flag-form hooks at Tekken addresses (see b section) |
| a8 | Composite, SMAA, docked, glare | `banjo_renut_tuning.cpp/.h` (`banjo_renut_composite_min_width` 1280, `banjo_renut_smaa_after_ps` D1B17C6623378102), `smaa.cpp/.h`, `ui_scale.cpp/.h`, `render_scale.h`, `resolve_copy_ps.hlsl` (`tekken_glare_scale`), `draw.cpp` NoteGlareLocked, `surfaces.h` glare_writes, `ui_upscale*_ps.hlsl` | recognise Tekken's final composite, SMAA before HUD, 720 docked render scale, glare scale | BASE tuning (cvars smaa/docked exist: set defaults), `draw.cpp`, `surfaces.*` |
| a9 | Cube twin (Azazel) | `draw.cpp` (DrawCubeMask), `textures.cpp` (UploadCubeTwinFaces, CubeTwinSlotLocked), `shader_cache.h` (kShaderFlagCubeShift, ShaderCubeFetchMask), XenosRecomp `shader_recompiler.cpp/.h` (SHADER_FLAG_CUBE_SHIFT = 4) | 2D texture bound to a cube fetch gets a cube made of it | BASE draw.cpp/textures.cpp/shader_cache.h; XenosRecomp changes must be re-run so the shader cache regenerates |
| a10 | Blur / stencil | `tekken_blur_always` (governor gate sub_8242BB78 / sub_821C6738), `tekken_stencil_census`, blur readback in textures.cpp | motion blur on Switch (D3D12 stencil ref is b, port 413) | draw.cpp, graphics_options.cpp |
| a11 | GPU skinning | `skin_cs.hlsl`, `video.cpp` (BuildSkinPipeline, CreateSkinSet), `tekken_skin_gpu.h`, `tekken_skin_native.cpp` tekken::skin_gpu, `draw.cpp` | `tekken_skin_side` 0 off / 3 side buffer / 4 GPU; handheld console test 53.6 / 54.6 / 57.0 fps | `gpu.cmake` (`renut_host_shader(skin_cs cs_6_0)`), backend/video.*; off by default so may be deferred |
| a12 | Kernel game specifics | `xboxkrnl_rtl.cpp` (`tekken_cs_spin` "829CA098:1024", `tekken_cs_trace`), `function_dispatcher.cpp`, `thread_state.cpp` r2 init (c) | skinning job queue spin | BASE same files |
| a13 | Shaders | `tools/dump_tekken_shaders.py`, `tekken_shader_records.py`, `renut_release_shaders.py --keep`, `banjo_renut_deko3d.cpp` CreateGameShader, XenosRecomp `main.cpp` (container field20 != 0 for XDK 2.0.8276, 0xC0 in VS; a file that is exactly one container taken whatever field1C/20) | Tekken's 964 VS of DATA301 built into NRO | BASE `tools/renut_release_shaders.py` already has `--keep records.json (nro_shaders)`: adapt the list format |
| a14 | Misc tools/docs | `tools/renut_device_offsets_tekken.py`, `renut_hook_map_tekken.txt`, `renut_hook_remap_tekken.py`, `switch_profile_groups.py`, `memsnap_diff.py`, `publish_snapshot.sh`, `run_pc.ps1`/`run_ryujinx.ps1` (game ../game, data folder switch/tekken6-nx), docs (11 files), README, CREDITS.md, THIRD_PARTY_NOTICES.md | | BASE `tools/`, `docs/` (BASE has katamari_shader_files.py, make_katamari_tomls.py to remove) |
| a15 | Diagnostics (optional) | `tekken_memsnap.cpp`, `tekken_workers.cpp` (`tekken_workers_per_pool`), `tekken_diag_2d.cpp` (out of build), `tekken_diag_*` cvars | leave diag_2d behind; memsnap/workers optional | CMake |

Do not graft: `xfile.cpp`, `xfile.h`, `xboxkrnl_io_info.cpp` TD-bridge env hacks (TEK6_RUNTIME_TD_REMAP, TEK6_RUNTIME_TD_IDX_BRIDGE, TEKKEN6_XCTD_REPORT_UNCOMPRESSED, `tools/xctd.c`, `build_xctd.bat`): opt-in, unused.

## 3. Category (b): BASE already has it (port number / key / function)

| PORT work | BASE form |
|---|---|
| async present | `banjo_async_present`, row 145, `sdk/src/ui/switch_perf.cpp`; plume quiesce `RexSwitchPerfPresentQuiesce` |
| semaphore wake-one / address wait | `thread_semaphore_wake_one`, `thread_semaphore_address_wait` (row 148) |
| event address wait | `thread_event_address_wait` (row 65) |
| mutant fast paths | `thread_mutant_release_lockfree` (row 146), `thread_mutant_acquire_fast` (port 403, off) |
| stolen auto-reset SetEvent | exact pulse: `thread_event_pulse_exact` (port 404, off); NOT the pulse latch |
| alertable sigwait | `kernel_sigwait_alertable_r6` (port 398, on) |
| message box with controller | `xam_message_box_pad` (port 398, on) |
| loop_locals 2D art fix | port 398 (open-block) |
| game_xex() | port 412 (`tools/post_codegen.py`) |
| D3D12 stencil reference | port 413 (`plume_d3d12.cpp`) |
| language mapping | cvar `language` (default System) + `rex::system::EffectiveLanguage()` (port 177) replaces `tekken_language.cpp`; `user_language` still exists; Tekken maps 1,2,3,4,5,6,7,12 |
| strip cut markers / primitive reset (commit 64cf2c2e) | `rr6_strip_markers` (row 03), draw.cpp ~8684-8745 replaces MarkStripCuts |
| D3D hook argument forms | `LockResource_unused_hook`, `D3D_LockSurface_unused_hook`, `D3D_Lock2DSurface_unused_hook` (port 287, resource.cpp ~943); `D3DVertexShader_Bind_flags_hook` (port 173); `D3DDevice_SetGammaRamp_flags_hook`, `SetPWLGamma_flags_hook`; `BANJO_RENUT_UNHOOKED_HOOK_RAW(sub_BeginIndexedVertices)` |
| four-core NPDM forwarder | row 252 (no "auto") |
| PagesClean / store cards | draw.cpp PagesClean, rows 90, 260, 655 `renut_card_groups`, 662 `renut_page_serial_supers`; `banjo_renut_stream_redeem` (row 145); `tools/store_cards.py` already has REX_CARD_ADDR_TWICE |
| vertex conversion bulk | ConvertVertices same_layout path, `renut_vertex_halves_one_pass` (row 570); lacks raw layout |
| pending stream fills | PendingStreamFill, FlushVertexFillsLocked, CachedStream, DrawLog (draw.cpp 30,308 lines vs port 13,532) |
| stall watch | `banjo_stall_watch` (row 592), profiler `stall_watch_switch.cpp`, `RexSwitchSetCurrentThreadPriorityOk`, `ignore_thread_priorities` |
| WMV3 FFmpeg | enabled (port 267) |
| XenosRecomp cube array | `cubeMapDirections[16]` for RENUT_RECOMP (port halo3-nx), enough for Tekken's 4 cube ops; PORT change [9] must not be copied |
| XenosRecomp VS container flags | BASE (port 68, blur-nx) accepts `flags & 0x20` or field1C/20 == 0; Tekken still needs field20 != 0 (see a13) |
| failed shaders left out of cache | BASE main.cpp prints "Those N shaders are left out of the cache" (g_failures): b |
| `renut_release_shaders.py --keep` | BASE has --keep records.json |
| M E / PC stubs | `me_keys.cpp`, `me_pc_stubs.cpp`, `me_platform_compat.h`, `me_verify.h`, `banjo_pmull_fingerprint.h`, `nfsmw_nativo_captura.*`, hooks.cpp yield: BASE has the full ME/PM4 layer |
| keys | `banjo_renut_smaa`, `banjo_renut_smaa_after_ps`, `banjo_renut_render_height_docked`, `banjo_forwarder_program_id`, `kernel_critsec_spin` (base default 0), whole banjo_*/masseffect_* block |
| tests | `sdk/tests/*` -> BASE `tools/tests/` (`pulse_event_test.cpp` etc.) |
| comment-only edits ("the user's request" -> "on request") | ~25 shared files, no code: ignore |

## 4. Category (c): general work BASE lacks (may or may not be needed)

| Work | PORT location | Needed? |
|---|---|---|
| `[[switch_tables]] selector_mask` + detectJumpTable "table reaches earlier function rejected as a whole" | sdk/src/codegen (config.cpp, function_types.h `selectorMask`, builders/control_flow.cpp, function_scanner.cpp ~1799) | REQUIRED for Tekken codegen (0x8256D5E0, 0x8256CBF0 mask `& 0xF`). Harmless for other games (default mask 0xFFFFFFFF); verify BASE codegen against Tekken's 25,234 functions |
| `tekken_vertex_raw_layout` (4.9 -> 2.75 ms/frame render thread, console) | vertex_format.cpp/.h, draw.cpp, plume_deko3d.h/_commands.cpp (wantStride, applyVtxStrides, strideBound) | strongly wanted (on in Switch defaults) |
| `tekken_pages_clean_neon32` | draw.cpp (PagesCleanImpl) | wanted (on in defaults); BASE has own PagesClean: compare |
| `tekken_snapshot_delta_grouped` | queued.cpp (DeltaChunkRuns, grouped AppendChangedDeltaChunks), draw.cpp | wanted (on in defaults) |
| `tekken_stream_hash_backoff` (no fps gain on console), `tekken_vertex_copy12` (slower), `tekken_vertex_fill_helper` (-1.4/2.0 ms conversion, fps fell), `tekken_texture_row_fast`, `tekken_texture_fill_helper`, deferred texture batch sharing (render_thread FillBatch/ShareFillBatch) | draw.cpp, textures.cpp, render_thread.* | NOT needed (all default off, no measured fps gain); leave behind |
| pulse latch (`thread_pulse_latch_names` default "RainCondvar"): rain freeze at guest event 0x82945CB8 (sub_822E1AA0, sub_822E1B28) | xevent.cpp, threading_posix.cpp (EnablePulseLatch, PosixConditionBase::Wait), thread.h | needed for Tekken rain stage (BASE `thread_event_pulse_exact` does not cover it) |
| `tekken_frame_chain_priority` 58 / `_object` F8000080, `tekken_ring_cleaner_priority` 45, `tekken_guest_priority_raise` 57 / `_max` | xobject.cpp (NoteFrameChainObject, FollowGuestPriority), xsemaphore.cpp, video.cpp RingCleaner::Run | performance tuning, in Switch defaults; wanted |
| parent-CPU inheritance (`TEK6_REX_ROUND_ROBIN_CPU`), `r2 = 0x20000000` thread init, `ctx.last_indirect_lr`, DumpKernelObjects (`REX_DEBUG_DUMP_TRIGGER`) | xthread.cpp, thread_state.cpp, context.h | r2 init and CPU inheritance: check; the rest diagnostics |
| `xam_all_users_signed_in` + transparent gamer picture (second controller "profile changed" loop) | xam_user.cpp | needed for 2nd controller on Switch |
| forwarder id "auto" | threading_switch.cpp | optional (BASE uses explicit `banjo_forwarder_program_id`) |
| PC `REX_HOOK_RAW` memcpy/memset | sdk/src/kernel/crt/memory.cpp | PC only (physical-heap host offset on Windows) |
| overlay_ui.cpp startup ImGui crash (BuildOnUIThread) | overlay_ui.cpp | check in BASE; likely general bug |
| `tekken_cs_spin`, `tekken_cs_trace` | xboxkrnl_rtl.cpp | needed (skin job queue, section 0x829CA098) |
| `thread_stall_report_s`, `tekken_hang_snapshot`, `tekken_frame_chain*` diagnostics (frame_chain.cpp/.h, hang_snapshot.cpp/.h, MainScope/SetWaitNote hooks in xboxkrnl_threading/rtl, xthread) | sdk | NOT needed (diagnostics) |
| `input_capture_hold_minus` | switch_input_driver.cpp | not needed |
| `tekken_saltynx` | renut_app.h | optional |
| `banjo_renut_diag_show_alpha`, `_diag_stop_after_draw`, `tekken6_dump_vs_nsxr`, `tekken_diag_*`, `tekken_render_census`, `tekken_skin_census`, `tekken_ffxiii_census`, `tekken_pipeline_trace`, `tekken_poke` | diagnostics | not needed |
| `loop_locals.py` open-block fix | | already b (port 398) |
| `store_cards.py` REX_CARD_STORE_D/X (effective address once) | tools/store_cards.py | check: BASE keeps REX_CARD_ADDR_TWICE gate; BASE's #if branch at line 114 already exists |
| `build_switch.bat` VSROOT/PYEXE parametrisation, `-DREXGLUE_SWITCH_NVK=OFF` | tools/build_switch.bat | optional |

## 5. Per-piece breakdown inside the big shared files

- `app/src/renut_engine/gpu/render/draw.cpp` (PORT 13,532 lines; BASE 30,308): (b) PendingStreamFill, FlushVertexFillsLocked, CachedStream, PagesClean, `rr6_strip_markers`, DrawLog; (c) PeekStreamCards, ObserveDynamicFill, UpdatePromotionProbe, RepeatedStabilityProof, TrackConvertedStream backoff, SwapWords bulk vertex swap, raw layout, snapshot_delta, FFXIII consecutive-draw reuse (deferred, low value), render_census; (a) NoteGlareLocked, DrawCubeMask, composite recognition, motion blur governor gate, `tekken_stencil_census`, skin_gpu registration. Sub-sections to take: raw layout, PagesClean neon32, snapshot_delta_grouped, cube twin, glare.
- `queued.cpp`: (c) DeltaChunkRuns / grouped delta, CountRepeatCandidate; (a diag, drop) LogSpriteNodes, LogSpriteDrawCallers, tekken_diag_sprite_*.
- `render_thread.cpp/.h`: (c) FillBatch/ShareFillBatch/StopFillWorker (default off), TraceStage/PublishStage/TraceSlowAhead/FrameChainOn (frame_chain diagnostic).
- `video.cpp`: (a) skin_cs pipeline, (c) RingCleaner priority.
- `textures.cpp/.h`: (a) cube twin, motion blur readback census; (c) tekken_texture_row_fast, tekken_texture_fill_helper, PrepareFill.
- `plume_deko3d*`: (c) stride override (raw layout); (b) async present quiesce (row 145).
- `threading_posix.cpp`: (b) address wait / semaphore; (c) pulse latch.
- `xobject.cpp`, `xsemaphore.cpp`, `xthread.cpp`: (c) priorities, CPU inheritance, hang snapshot hooks.
- `xboxkrnl_rtl.cpp`: (a) cs spin/trace (c-like general idea, Tekken address), diagnostics.
- `xboxkrnl_io.cpp`: (a) probes, ASF sniffing; diag read watch (drop).
- `hooks/device.cpp, draw.cpp, resource.cpp, shader.cpp, state.cpp`: (a) offsets and addresses; (b) arg-form hooks already in base.

## 6. Player toml keys (`app/katamari_switch.toml`; file written as `tekken6.toml`, `katamari.toml` still read)

| Key | In BASE? |
|---|---|
| `frame_cap` | yes, same |
| `user_language` (commented) | yes (BASE also has cvar `language`, default System) |
| `tekken_blur_always` (false) | NO: graft (a10) |
| `tekken_glare_scale` (0.5) | NO: graft (a8) |
| `banjo_renut_smaa` (true) | yes |
| `banjo_renut_render_height_docked` (720) | yes |
| `input_xbox_layout` | yes |
| `input_joycon_sideways`, `input_joycon_sideways_stick` | yes |
| `[input_p1]`, `[input_p2]` button maps | yes |
| BASE-only keys in its own file | `msaa_level`, `katamari_dlc_unlock_packs` (Katamari: remove) |

Switch built-in defaults (`katamari_switch_defaults.toml`) add: `tekken_native_particles`, `tekken_pages_clean_neon32`, `tekken_snapshot_delta_grouped`, `tekken_vertex_raw_layout`, `tekken_frame_chain_priority`=58, `tekken_ring_cleaner_priority`=45, `tekken_cs_spin`="829CA098:1024", `tekken_guest_priority_raise`=57, `banjo_system_core`=2, `banjo_forwarder_program_id`="auto" (BASE: set the explicit id), `banjo_renut_render_height_docked`=720, `banjo_renut_display_height_docked`=1080, `banjo_renut_smaa`=true, `banjo_renut_smaa_after_ps`=D1B17C6623378102.

### Port cvars not defined in BASE (65 of 200)

banjo_renut_composite_min_width, banjo_renut_diag_show_alpha, banjo_renut_diag_stop_after_draw, input_capture_hold_minus, tekken6_dump_vs_nsxr, tekken_blur_always, tekken_blur_gate_log, tekken_blur_readback, tekken_cs_spin, tekken_cs_trace, tekken_diag_matrix, tekken_diag_read_watch, tekken_diag_sprite_callers, tekken_diag_sprite_nodes, tekken_ffxiii_census, tekken_frame_chain, tekken_frame_chain_object, tekken_frame_chain_priority, tekken_frame_chain_slow, tekken_glare_scale, tekken_guest_priority_raise, tekken_guest_priority_raise_max, tekken_hand_skin_gather, tekken_hang_snapshot, tekken_memsnap, tekken_native_particles (+_check, _check_control, _prefetch), tekken_native_skin (+_bones, _check, _check_control, _prefetch, _prefetch_out), tekken_pages_clean_neon32, tekken_pipeline_trace, tekken_poke, tekken_render_census, tekken_ring_cleaner_priority, tekken_saltynx, tekken_skin_census, tekken_skin_gpu_census, tekken_skin_side, tekken_snapshot_delta_grouped, tekken_stencil_census, tekken_stream_hash_backoff, tekken_texture_fill_helper, tekken_texture_row_fast, tekken_vertex_copy12, tekken_vertex_fill_helper, tekken_vertex_raw_layout, tekken_video_wmv3_diag, tekken_video_wmv3_native, tekken_video_wmv3_shadow, tekken_wmv3_bench (+_frames), tekken_workers_per_pool, thread_pulse_latch_names, thread_stall_report_s, xam_all_users_signed_in.

Full cvar lists were made during the inventory (200 port keys, 2005 base keys).

## 7. Katamari-only layer in BASE (rebasing-a-port-prompt.md step 1): confirmed present

All 31 checked paths exist in BASE: `app/src/katamari_keys.cpp`, `app/src/katamari_builtin_config.h.in`, `app/src/cpu/katamari_stage_diag.cpp`, `app/src/cpu/katamari_wmv_ffmpeg.cpp`, `app/katamari_switch.toml`, `app/katamari_switch_defaults.toml`, `app/indirect_promotions.txt`, `app/indirect_no_cache.txt`, `app/config/{hot_edges.txt,hot_functions.txt,locals_optout.txt,lr_write_same_choice.json,r1_local_choice.json,renut_funcs.toml,renut_hooks.toml,renut_crt.toml}`, `app/overrides.toml`, `app/renut_config.toml`, `app/renut_manifest.toml`, `app/src/cpu/hot/{localized.txt,localized_bulk.txt,hand.txt}` (+ `banjo_hand_natives.h`, `banjo_merged_loads.h`), `pgo/`, `pgo-inplace/`, `dist/switch/katamari-nx/`, `dist/switch/README.txt`, `tools/make_katamari_tomls.py`, `tools/katamari_shader_files.py`, `tools/renut_hook_map_katamari.txt`, `tools/renut_hook_remap_katamari.py`, `tools/renut_device_offsets_katamari.py`, `docs/katamari-notes.md`, `app/icon`, `tools/switch/icon`, and `set(RENUT_GAME_NAME "Beautiful Katamari")` in `app/CMakeLists.txt`.

Other Katamari-only items found: `katamari_*` keys in BASE `katamari_keys.cpp` (179 lines) and the `katamari_hand_*` keys / natives `n_82C111C0`, `n_82759C98` in `banjo_hot_guest.cpp` / `banjo_hand_natives.h`; the keys `msaa_level`, `katamari_dlc_unlock_packs`, `user_language` in `app/katamari_switch.toml`; `out/hot_insns.json` and `out/hot_entries.json` are absent (nothing to clear). PORT removed Katamari's `pgo/`, icons, hot lists and `dist/switch` (the 9 `dist/switch/katamari-nx/*` files in the 194-file list are deletions). BASE also has files the PORT lacks (not Katamari-only, keep): game_menu.cpp, gamer_picture.cpp, blur_small_alloc.cpp, shader_prep_screen.cpp, renut_branch_thunks.cpp, build_stamp.cpp, guest_fibers.cpp, banjo_hot_card_runs.h.

Known pitfall noted in PORT docs: `switch_hot_bulk.py` treats every address named in `app/src` as a hook, so Katamari natives at other addresses must be removed before Tekken bulk copies are merged.

## 8. Per-file classification of all 194 changed files

| E | Class | PORT file | Note |
|---|---|---|---|
| Y | doc | `.gitignore` | ignore list |
| N | a | `CREDITS.md` | project credits (GPL note, tekken6-recomp); new file |
| Y | a | `README.md` | Tekken 6 README; replace base README text, keep base-specific sections |
| Y | a | `THIRD_PARTY_NOTICES.md` | adds tekken6-recomp entry |
| Y | a+b | `app/CMakeLists.txt` | a: Tekken sources in RENUT_SOURCES (tekken6_guest, tekken_language [drop, b], tekken_memsnap, tekken_workers, cpu/tekken_*), NRO NAME "Tekken 6"/AUTHOR/icon, ffmpeg link, skin_cs shader; b: icon.rc removal not needed. Base: RENUT_GAME_NAME "Beautiful Katamari" -> Tekken 6 |
| Y | a | `app/katamari_switch.toml` | player toml: tekken_blur_always, tekken_glare_scale + keys list (see toml section) |
| Y | a+b | `app/katamari_switch_defaults.toml` | a: Tekken Switch defaults (tekken_*, banjo_system_core=2, forwarder auto, smaa/docked720/glare); b: banjo_* lines already base defaults |
| Y | a | `app/renut_config.toml` | Tekken codegen switches: register diet keys, setjmp 0x826C8510 / longjmp 0x826C81F0, non_argument_as_local_keep list (rename to base codegen keys; base keys are the superset) |
| Y | a | `app/src/cpu/banjo_enhancements.cpp` | tekken_native_particles / tekken_hand_skin_gather hooks into the enhancement registry |
| Y | a | `app/src/cpu/banjo_hot_guest.cpp` | tekken_hand_skin_gather native; Katamari natives (n_82C111C0...) removed; memcpy/memset re-bound to 0x826A1130/0x826A03B0 |
| Y | a | `app/src/cpu/banjo_xaudio_native.cpp` | Tekken XAudio addresses (audio fix 2026-11-24); check vs base ported xaudio natives |
| Y | a | `app/src/cpu/hot/banjo_hand_natives.h` | Katamari hand natives removed + Tekken skinned-gather native (82533C00) |
| Y | a | `app/src/cpu/hot/hand.txt` | Tekken hand list: 82533C00 exact=v0 ... |
| Y | a | `app/src/cpu/hot/localized_bulk.txt` | 982 Tekken bulk copies (less sub_824B3040, sub_824B4888, sub_8242BB78) |
| N | a | `app/src/cpu/tekken_diag_2d.cpp` | diagnostic, out of build; leave behind. Hooks via CMake RENUT_SOURCES + banjo_hot_guest registry |
| N | a | `app/src/cpu/tekken_particle_native.cpp` | rain/snow native sub_822E05C0/sub_822E10F0 (REX_HOOK_RAW). Hooks via CMake RENUT_SOURCES + banjo_hot_guest registry |
| N | a | `app/src/cpu/tekken_skin_gpu.h` | skin GPU registry (tekken::skin_gpu) shared by native + renderer. Hooks via CMake RENUT_SOURCES + banjo_hot_guest registry |
| N | a | `app/src/cpu/tekken_skin_native.cpp` | skinning NEON natives sub_82548758/sub_825481F8, + skin_gpu path. Hooks via CMake RENUT_SOURCES + banjo_hot_guest registry |
| N | a | `app/src/cpu/tekken_video_wmv3.cpp` | XMV player WMV3 through FFmpeg (hooks sub_825CF600/sub_825D6328/sub_825EA6F8). Hooks via CMake RENUT_SOURCES + banjo_hot_guest registry |
| N | a | `app/src/cpu/tekken_wmv3_bench.cpp` | WMV3 benchmark; optional. Hooks via CMake RENUT_SOURCES + banjo_hot_guest registry |
| Y | a | `app/src/katamari_keys.cpp` | Katamari-key layer: base has own (179 lines); keep base, port only drops Katamari keys |
| Y | b | `app/src/me/masseffect/banjo_pmull_fingerprint.h` | stub for ME layer; base compiles the full ME layer |
| N | b | `app/src/me/me_keys.cpp` | 814 lines of stub cvars; base defines all banjo_*/masseffect_* cvars |
| Y | b | `app/src/me/me_pc_stubs.cpp` | stub for ME layer; base has the real one |
| Y | b | `app/src/me/me_platform_compat.h` | stub for ME layer; base has the real one |
| Y | b | `app/src/me/me_verify.h` | stub for ME layer; base has the real one |
| Y | b | `app/src/native/nfsmw_nativo_captura.cpp` | stub/edit; base has full native layer |
| Y | b | `app/src/native/nfsmw_nativo_captura.h` | stub/edit; base has full native layer |
| Y | a | `app/src/profiler/profiler.cpp` | tekken profile groups (switch_profile_groups) |
| Y | a | `app/src/renut_app.h` | null_device_sectors_per_allocation_unit=0x40, Partition1 root-sector probe, \Device\Image + Partition0 symlinks, tekken_saltynx, tekken6.toml name with katamari.toml fallback, OnPostLoadXexImage -> tekken6_guest, NRO fallback path switch/tekken6-nx/renut.nro, paths_given wizard skip |
| Y | b | `app/src/renut_engine/display_sync.cpp` | comment edit only |
| Y | b | `app/src/renut_engine/dlc_install.cpp` | comment edit only |
| Y | a | `app/src/renut_engine/gpu/backend/gpu_profile.cpp` | tekken pass names in GPU profile (optional) |
| Y | a | `app/src/renut_engine/gpu/backend/present.cpp` | banjo_renut_diag_show_alpha diagnostic; low value |
| Y | a+c | `app/src/renut_engine/gpu/backend/queued.cpp` | c: tekken_snapshot_delta_grouped (DeltaChunkRuns, AppendChangedDeltaChunks grouped path), CountRepeatCandidate; a: sprite diag cvars (leave behind) |
| Y | c | `app/src/renut_engine/gpu/backend/render_thread.cpp` | FillBatch helper worker (ShareFillBatch, StopFillWorker), TraceStage/PublishStage frame-chain trace, FrameChainOn; texture/vertex fill helper (default off) |
| Y | c | `app/src/renut_engine/gpu/backend/render_thread.h` | FillBatch, TraceStage, WaitKind |
| Y | a+c | `app/src/renut_engine/gpu/backend/video.cpp` | a: skin_cs pipeline (BuildSkinPipeline, SkinSetBuilder, CreateSkinSet); c: tekken_ring_cleaner_priority (RingCleaner::Run) |
| Y | a+c | `app/src/renut_engine/gpu/backend/video.h` | skin_cs state, ring cleaner |
| Y | a+c | `app/src/renut_engine/gpu/backend/video_internal.h` | skin_cs state |
| Y | a+c | `app/src/renut_engine/gpu/banjo_renut_deko3d.cpp` | CreateGameShader reads NRO built-in shader table (renut_release_shaders --keep): Tekken 964 VS |
| Y | b | `app/src/renut_engine/gpu/banjo_renut_record.cpp` | comment / small |
| Y | a | `app/src/renut_engine/gpu/banjo_renut_select.cpp` | Tekken shader select |
| Y | a | `app/src/renut_engine/gpu/banjo_renut_tuning.cpp` | banjo_renut_composite_min_width, smaa_after_ps default D1B17C6623378102, render_height_docked; base has smaa/docked cvars (b), composite_min_width and Tekken defaults new (a) |
| Y | a | `app/src/renut_engine/gpu/banjo_renut_tuning.h` | same as tuning.cpp |
| Y | a | `app/src/renut_engine/gpu/d3d/d3d.h` | XDK 2.0.8276 (N&B) device layout: kDeviceAllocSize 0x5E00, ~152 offsets, state tables 0x827D6A20/0x827D6EE0, kFormatTable 0x82092B00, kFullViewport 0x82092A50, VdGlobalDeviceImportSlot 0x820007BC; regenerate with tools/renut_device_offsets_tekken.py |
| Y | a | `app/src/renut_engine/gpu/d3d/d3d_native.h` | XDK 2.0.8276 (N&B) device layout: kDeviceAllocSize 0x5E00, ~152 offsets, state tables 0x827D6A20/0x827D6EE0, kFormatTable 0x82092B00, kFullViewport 0x82092A50, VdGlobalDeviceImportSlot 0x820007BC; regenerate with tools/renut_device_offsets_tekken.py |
| Y | a | `app/src/renut_engine/gpu/d3d/d3d_native_state.cpp` | XDK 2.0.8276 (N&B) device layout: kDeviceAllocSize 0x5E00, ~152 offsets, state tables 0x827D6A20/0x827D6EE0, kFormatTable 0x82092B00, kFullViewport 0x82092A50, VdGlobalDeviceImportSlot 0x820007BC; regenerate with tools/renut_device_offsets_tekken.py |
| Y | a+b | `app/src/renut_engine/gpu/d3d/hooks/device.cpp` | a: 101 hook addresses remapped (tools/renut_hook_map_tekken.txt), vblank thread 60Hz (device+0x40A0), Tekken-address binds; b: *_unused_hook (port 287), D3DVertexShader_Bind_flags_hook (173), rr6_strip_markers replaces MarkStripCuts |
| Y | a+b | `app/src/renut_engine/gpu/d3d/hooks/draw.cpp` | a: 101 hook addresses remapped (tools/renut_hook_map_tekken.txt), vblank thread 60Hz (device+0x40A0), Tekken-address binds; b: *_unused_hook (port 287), D3DVertexShader_Bind_flags_hook (173), rr6_strip_markers replaces MarkStripCuts |
| Y | a+b | `app/src/renut_engine/gpu/d3d/hooks/resource.cpp` | a: 101 hook addresses remapped (tools/renut_hook_map_tekken.txt), vblank thread 60Hz (device+0x40A0), Tekken-address binds; b: *_unused_hook (port 287), D3DVertexShader_Bind_flags_hook (173), rr6_strip_markers replaces MarkStripCuts |
| Y | a+b | `app/src/renut_engine/gpu/d3d/hooks/shader.cpp` | a: 101 hook addresses remapped (tools/renut_hook_map_tekken.txt), vblank thread 60Hz (device+0x40A0), Tekken-address binds; b: *_unused_hook (port 287), D3DVertexShader_Bind_flags_hook (173), rr6_strip_markers replaces MarkStripCuts |
| Y | a+b | `app/src/renut_engine/gpu/d3d/hooks/state.cpp` | a: 101 hook addresses remapped (tools/renut_hook_map_tekken.txt), vblank thread 60Hz (device+0x40A0), Tekken-address binds; b: *_unused_hook (port 287), D3DVertexShader_Bind_flags_hook (173), rr6_strip_markers replaces MarkStripCuts |
| Y | a | `app/src/renut_engine/gpu/gpu.cmake` | renut_host_shader(skin_cs cs_6_0) |
| Y | a | `app/src/renut_engine/gpu/guest/command_buffers.cpp` | TakeLastChunk 48 bytes, N&B packet layout |
| Y | a | `app/src/renut_engine/gpu/guest/widescreen.cpp` | unhooked N&B widescreen functions |
| Y | b | `app/src/renut_engine/gpu/log.h` | trivial |
| Y | c | `app/src/renut_engine/gpu/overlay/overlay_ui.cpp` | startup ImGui crash fix (BuildOnUIThread); likely general |
| Y | a+c | `app/src/renut_engine/gpu/render/draw.cpp` | see draw.cpp pieces |
| Y | a+c | `app/src/renut_engine/gpu/render/draw.h` | see draw.cpp pieces |
| Y | a | `app/src/renut_engine/gpu/render/graphics_options.cpp` | tekken_stencil/blur gate options |
| N | c | `app/src/renut_engine/gpu/render/render_census.h` | tekken_render_census diagnostics; optional |
| Y | a | `app/src/renut_engine/gpu/render/render_scale.h` | tekken composite recognition / scales |
| Y | a | `app/src/renut_engine/gpu/render/smaa.cpp` | SMAA after composite D1B17C6623378102 and min width |
| Y | a | `app/src/renut_engine/gpu/render/smaa.h` | same |
| Y | a | `app/src/renut_engine/gpu/render/surfaces.cpp` | glare_writes tracking |
| Y | a | `app/src/renut_engine/gpu/render/surfaces.h` | glare_writes |
| Y | a+c | `app/src/renut_engine/gpu/render/textures.cpp` | a: cube twins (UploadCubeTwinFaces, CubeTwinSlotLocked), blur readback census; c: tekken_texture_row_fast, tekken_texture_fill_helper, PrepareFill |
| Y | a | `app/src/renut_engine/gpu/render/textures.h` | cube twin API |
| Y | a | `app/src/renut_engine/gpu/render/ui_scale.cpp` | composite upscale 1280x720 -> display, HUD at display scale |
| Y | a | `app/src/renut_engine/gpu/render/ui_scale.h` | same |
| Y | c | `app/src/renut_engine/gpu/render/vertex_format.cpp` | tekken_vertex_raw_layout conversion |
| Y | c | `app/src/renut_engine/gpu/render/vertex_format.h` | tekken_vertex_raw_layout |
| Y | a | `app/src/renut_engine/gpu/shaders/host/resolve_copy_ps.hlsl` | glare scale (param1) |
| N | a | `app/src/renut_engine/gpu/shaders/host/skin_cs.hlsl` | GPU skinning compute shader (off by default, console tested handheld) |
| Y | a | `app/src/renut_engine/gpu/shaders/host/ui_upscale_bicubic_ps.hlsl` | composite upscale tweak |
| Y | a | `app/src/renut_engine/gpu/shaders/host/ui_upscale_ps.hlsl` | composite upscale tweak |
| Y | a | `app/src/renut_engine/gpu/shaders/shader_cache.h` | kShaderFlagCubeShift, ShaderCubeFetchMask (cube twins) |
| Y | b | `app/src/renut_engine/hooks.cpp` | yield replacement; base has own |
| N | a | `app/src/tekken6_guest.cpp` | 364 vtable thunks + midasm hook bodies (0x8251C1FC yield, 0x82219DB4/0x82219A28 res, 0x821AB410 1024x1024 target) |
| N | a | `app/src/tekken6_guest.h` | header |
| N | a | `app/src/tekken6_vtable_thunks.inc` | 364 thunk table |
| N | b | `app/src/tekken_language.cpp` | replaced by base cvar language + EffectiveLanguage() (port 177)  |
| N | a | `app/src/tekken_memsnap.cpp` | memory snapshot diagnostic (P/O/C keys); optional |
| N | a | `app/src/tekken_workers.cpp` | worker pool cap (tekken_workers_per_pool); small |
| Y | b | `app/thirdparty/plume/CMakeLists.txt` | PLUME_SWITCH_NVK_LINK guard; check base |
| Y | b | `app/thirdparty/plume/plume_d3d12.cpp` | stencil reference (port 413) |
| Y | c | `app/thirdparty/plume/plume_deko3d.h` | wantStride/applyVtxStrides (tekken_vertex_raw_layout) |
| Y | c | `app/thirdparty/plume/plume_deko3d_commands.cpp` | applyVtxStrides; banjo_async_present quiesce (b, port row 145) |
| Y | a+c | `app/thirdparty/reblue-XenosRecomp/XenosRecomp/main.cpp` | container field20!=0 for XDK 2.0.8276 (a); leave failed shaders out of cache (c) |
| Y | a | `app/thirdparty/reblue-XenosRecomp/XenosRecomp/shader_common.h` | cubeMapDirections[9] for RENUT_RECOMP (base has [16], already enough: b) |
| Y | a | `app/thirdparty/reblue-XenosRecomp/XenosRecomp/shader_recompiler.cpp` | cube-fetch shaderFlags bits (cube twin) |
| Y | a | `app/thirdparty/reblue-XenosRecomp/XenosRecomp/shader_recompiler.h` | SHADER_FLAG_CUBE_SHIFT |
| Y | doc | `dist/switch/README.txt` | Katamari dist; remove |
| Y | doc | `dist/switch/katamari-nx/configs/renut_648_864.toml` | Katamari dist config; deleted by port, base keeps |
| Y | doc | `dist/switch/katamari-nx/configs/renut_720_docked.toml` | Katamari dist config; deleted by port, base keeps |
| Y | doc | `dist/switch/katamari-nx/configs/renut_audio_dump.toml` | Katamari dist config; deleted by port, base keeps |
| Y | doc | `dist/switch/katamari-nx/configs/renut_dynamic.toml` | Katamari dist config; deleted by port, base keeps |
| Y | doc | `dist/switch/katamari-nx/configs/renut_pgo.toml` | Katamari dist config; deleted by port, base keeps |
| Y | doc | `dist/switch/katamari-nx/configs/renut_verify.toml` | Katamari dist config; deleted by port, base keeps |
| Y | doc | `dist/switch/katamari-nx/renut.toml` | Katamari dist config; deleted by port |
| Y | doc | `dist/switch/katamari-nx/renut_ab.toml` | Katamari dist config; deleted by port |
| Y | doc | `dist/switch/katamari-nx/renut_play.toml` | Katamari dist config; deleted by port |
| N | doc | `docs/gpu-offload-candidates.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/plan.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/progress.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/reference/building.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/reference/optimising-functions.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/release-notes/v1.0.0.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/release-notes/v1.0.1.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/release.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/switch-port-log.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/tekken6-notes.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| N | doc | `docs/ultimate-base-notes.md` | Tekken documentation (a): copy as is, Tekken-only; new in base |
| Y | b | `sdk/cmake/rexglue_switch.cmake` | NVK link flags |
| Y | a | `sdk/include/rex/filesystem/devices/host_path_device.h` | Josh root-sector probe |
| Y | a | `sdk/include/rex/filesystem/devices/host_path_file.h` | Josh root-sector probe |
| Y | a | `sdk/include/rex/filesystem/devices/null_device.h` | sectors_per_allocation_unit |
| N | c | `sdk/include/rex/frame_chain.h` | tekken_frame_chain diagnostic |
| Y | b | `sdk/include/rex/frame_latency.h` | small |
| Y | c | `sdk/include/rex/ppc/context.h` | ctx.last_indirect_lr (hang snapshot) |
| Y | a | `sdk/include/rex/runtime.h` | null device geometry config |
| N | c | `sdk/include/rex/system/hang_snapshot.h` | diagnostic |
| Y | c | `sdk/include/rex/system/kernel_state.h` | hang/frame chain hooks |
| Y | c | `sdk/include/rex/system/xevent.h` | pulse latch (rain freeze) |
| Y | a | `sdk/include/rex/system/xfile.h` | TD-bridge env hacks; leave behind |
| Y | b | `sdk/include/rex/system/xmutant.h` | mutant fast paths (ports 146/403) |
| Y | c | `sdk/include/rex/system/xobject.h` | frame chain priority, guest priority raise |
| Y | c | `sdk/include/rex/system/xthread.h` | parent CPU inheritance, priority raise |
| Y | c | `sdk/include/rex/thread.h` | pulse latch API |
| Y | a | `sdk/src/audio/xma_context.cpp` | Tekken XMA fix (check) |
| Y | c | `sdk/src/core/CMakeLists.txt` | frame_chain.cpp |
| N | c | `sdk/src/core/frame_chain.cpp` | diagnostic |
| Y | b | `sdk/src/core/frame_latency.cpp` | small |
| Y | b | `sdk/src/core/logging.cpp` | small |
| Y | b+c | `sdk/src/core/threading_posix.cpp` | b: semaphore address wait; c: EnablePulseLatch / PosixConditionBase::Wait (pulse latch, rain freeze) |
| Y | b+c | `sdk/src/core/threading_switch.cpp` | b: four-core forwarder (row 252); c: forwarder id auto |
| Y | b | `sdk/src/core/threading_switch.h` | small |
| Y | b | `sdk/src/core/threading_win.cpp` | small |
| Y | a | `sdk/src/filesystem/devices/host_path_entry.cpp` | Josh sector probe |
| Y | a | `sdk/src/filesystem/devices/host_path_file.cpp` | Josh sector probe |
| Y | a | `sdk/src/filesystem/devices/null_device.cpp` | null device geometry |
| Y | c | `sdk/src/input/switch/switch_input_driver.cpp` | input_capture_hold_minus (diagnostic) |
| Y | c | `sdk/src/kernel/crt/memory.cpp` | REX_HOOK_RAW memcpy/memset (physical-heap host offset on Windows; PC only) |
| Y | b | `sdk/src/kernel/xam/xam_ui.cpp` | xam_message_box_pad (port 398) |
| Y | c | `sdk/src/kernel/xam/xam_user.cpp` | xam_all_users_signed_in + transparent gamer picture |
| Y | a | `sdk/src/kernel/xboxkrnl/xboxkrnl_io.cpp` | IOCTL 0x24400 probe, ASF sniffing (TekkenLastAsfRead), root sector probe, tekken_diag_read_watch |
| Y | a | `sdk/src/kernel/xboxkrnl/xboxkrnl_io_info.cpp` | TD bridge; leave behind |
| Y | a+c | `sdk/src/kernel/xboxkrnl/xboxkrnl_rtl.cpp` | tekken_cs_spin / tekken_cs_trace (section 0x829CA098), SetWaitNote |
| Y | b+c | `sdk/src/kernel/xboxkrnl/xboxkrnl_threading.cpp` | b: kernel_sigwait_alertable_r6 (398); c: frame chain / hang snapshot MainScope hooks |
| Y | c | `sdk/src/system/CMakeLists.txt` | hang_snapshot.cpp |
| Y | a | `sdk/src/system/function_dispatcher.cpp` | SetFunction for 364 thunks if not already present |
| N | c | `sdk/src/system/hang_snapshot.cpp` | diagnostic |
| Y | c | `sdk/src/system/kernel_state.cpp` | diagnostic hooks |
| Y | a | `sdk/src/system/runtime.cpp` | null device geometry |
| Y | c | `sdk/src/system/thread_state.cpp` | r2 = 0x20000000 init |
| Y | b | `sdk/src/system/xam/content_manager.cpp` | check small |
| Y | b+c | `sdk/src/system/xevent.cpp` | b: event address wait (row 65), pulse_exact (404); c: pulse latch |
| Y | a | `sdk/src/system/xfile.cpp` | TD bridge; leave behind |
| Y | b | `sdk/src/system/xmemory.cpp` | small |
| Y | b | `sdk/src/system/xmutant.cpp` | mutant fast (146/403) |
| Y | c | `sdk/src/system/xobject.cpp` | NoteFrameChainObject, FollowGuestPriority |
| Y | b+c | `sdk/src/system/xsemaphore.cpp` | b: wake-one / address wait; c: priority raise |
| Y | c | `sdk/src/system/xthread.cpp` | parent CPU inheritance, DumpKernelObjects, hang SetWaitNote |
| Y | b | `sdk/src/ui/switch_perf.cpp` | banjo_async_present (row 145) |
| N | b | `sdk/tests/event_address_wait_test.cpp` | base keeps tests under tools/tests/ |
| N | b | `sdk/tests/mutant_fast_test.cpp` | base keeps tests under tools/tests/ |
| N | b | `sdk/tests/pulse_event_test.cpp` | base keeps tests under tools/tests/ |
| N | b | `sdk/tests/semaphore_wake_test.cpp` | base keeps tests under tools/tests/ |
| Y | b | `sdk/thirdparty/FFmpeg/config.h` | WMV3 decoder enabled in base |
| Y | b | `sdk/thirdparty/FFmpeg/config_switch_aarch64.h` | same |
| Y | a | `tools/build_switch.bat` | paths/PYEXE parametrised; adopt only if wanted |
| N | a | `tools/build_xctd.bat` | XCTD tool; leave behind |
| Y | b | `tools/difftest/dump_variants.py` | comment edit |
| N | a | `tools/dump_tekken_shaders.py` | Tekken shader dump |
| Y | b | `tools/gate_ryujinx.ps1` | comment edit |
| Y | b | `tools/loop_locals.py` | open-block fix (port 398) |
| Y | b | `tools/make_enhancement_configs.py` | comment edits only |
| Y | b | `tools/make_test_toml.py` | comment edit |
| N | a | `tools/memsnap_diff.py` | memsnap diagnostic |
| Y | b | `tools/package_switch.ps1` | comment edit |
| N | a | `tools/publish_snapshot.sh` | orphan snapshot publish |
| N | a | `tools/renut_device_offsets_tekken.py` | device offset generator for XDK 2.0.8276 |
| N | a | `tools/renut_hook_map_tekken.txt` | hook-address map |
| N | a | `tools/renut_hook_remap_tekken.py` | hook remapper |
| Y | a | `tools/renut_release_shaders.py` | --keep <list>: Tekken 964 VS built into NRO (base has --keep <records.json> nro_shaders: equivalent form, adapt) |
| Y | b | `tools/run_emulator_test.bat` | comment edit |
| Y | a | `tools/run_pc.ps1` | game path ../game, quoting for path with space |
| Y | a | `tools/run_ryujinx.ps1` | Tekken data folder names, tekken6.toml |
| Y | c | `tools/store_cards.py` | REX_CARD_STORE_D/X (effective address once), REX_CARD_ADDR_TWICE; base has REX_CARD_ADDR_TWICE already (b) |
| N | a | `tools/switch_profile_groups.py` | profile groups |
| N | a | `tools/tekken_shader_records.py` | records_missing list for --keep |
| N | a | `tools/wmv3_bench_extract.py` | WMV3 bench |
| N | a | `tools/xctd.c` | XCTD tool; leave behind |