# Ultimate base sync

| Date | Base commit | Last port | How |
|---|---|---|---|
| 2026-12-11 | 8ebba8188c5c | 736 | Full rebase: the branch `ultimate` starts as the base's tree ([ultimate-rebase-plan.md](ultimate-rebase-plan.md)) |
| 2026-12-14 | 67a15767 | 773 | `tools/ult_port_sync.py` over the base's commits for ports 737-773 (143 files merged clean, 194 new, 3 conflicts by hand: `command_buffers.cpp`, `xboxkrnl_io.cpp`, `app/CMakeLists.txt`); the base's changed docs copied whole (none had been edited here) |
| 2026-12-18 | 14672d47 | 948 | All 13 base commits 67a15767..14672d47 (ports 774-948, the natives library, the sync prompt) as one three-way merge over the whole range (ancestor the base at 67a15767, theirs the base at 14672d47, with ult_port_sync.py's skip and hand rules): 144 files clean, 193 new, 6 the same, 19 skipped (docs, Katamari's lists), 21 with conflicts (46 blocks) resolved by hand, no hand ports. See "Sync of 2026-12-18" below |
| 2026-12-22 | 5c5e409a | 987 | All 11 base commits 14672d47..5c5e409a (ports 949-987 and two Switch session-leak fixes) as one three-way merge over the range: 57 files clean, 60 new, 7 skipped (docs, Katamari's hot list), 1 conflict, 5 hand files (the D3D hooks). See "Sync of 2026-12-22" below |

Later base ports: `python tools/ult_port_sync.py --range 5c5e409a..<base commit>` (docs/building.md, section 7).

## Sync of 2026-12-22 (base 5c5e409a, port 987)

**How.** One three-way merge over 14672d47..5c5e409a, as on 2026-12-18. The base docs that changed were copied whole.

**Conflict.** `app/CMakeLists.txt`: the base fixed port 825's specs replace the same way this port had on 2026-12-18; the base's form was
taken.

**Hand files.** The five D3D hook files merged without conflict except `hooks/resource.cpp`: port 984's AddRef and Release hooks
through the hook's base (`AddRefAtBase` / `ReleaseAtBase`, A/B 717) are written at Tekken's addresses (sub_824D5B50, sub_824D6B10),
not Katamari's. No other new guest address came in.

**Keys.** No default of an existing key changed and none was removed; 33 new keys keep the base's defaults. The built-in toml is
unchanged.

**Built and checked on the PC (2026-12-25).**
- Code generation and post_codegen in full (115 steps; the machine copies made afresh with port 974's raw rule).
- Game-code idea 6 (`tools/call_reloads.py`, 272 sites here) stays on: in a whole Arcade fight on the PC, 3,664,516
  forwards checked against the real load and 35,311,822 stack forwards, 0 differences.
- The PC build ran from boot through the menus, character select, a fight, its result and back to the menu.
- The shader package made again (6,872 shaders) with this base's translator passes and uam.
- The DKSH cache: 15,518 variants, 0 failed. `--raw-inputs` was given two lists: the console's own 2.0 list, whose vertex
  layouts already are the raw ones (`tekken_vertex_raw_layout`; 149 of its 175 vertex shaders), and the PC's. With
  `--runtime-log` and the 2026-12-18 console log: 78 of the 83 run-time variants that log names were in the new cache, and
  the other 5 were added. That log's 712 compiles were the raw vertex inputs (79 of the 83 named have them).
- The range's Python tests pass, `build_stamp_test.py` left out.

**Fixes the build needed.** `clkrstOpenSession`'s missing parenthesis in `sdk/src/ui/switch_perf.cpp`; port 981's relative
`.incbin` under LTO (`app/cmake/banjo_renut_gpu.cmake`: the two embedding files are built with `-fno-lto`, as the LTO link
assembles without their include path).

The Switch build (LTO and the 2.0 PGO profile) links; `tools/fixed_ctx_check.py`: 0 and 0 over 25,649 functions.

**Console, first test of this sync (2026-12-25).** One hour over several modes: mean 58.1 fps over 392 ten-second windows, 34 of
them under 55. 989 run-time shader compiles. Pieces of the characters drawn away from them (shoes on Fiesta del Tomate) and HUD
parts missing or displaced for a few frames. Not seen in 1.0.1 nor on the PC.

**Cause found in the code: store cards marked without their group.** Since port 655 the renderer's checks on the Switch read one
byte for each 64 store cards first (`renut_card_groups`); a writer has to zero that byte after the card. Two of this port's own
natives zeroed the card alone: the character skinning (`cpu/tekken_skin_native.cpp`) and the particles
(`cpu/tekken_particle_native.cpp`). Their pages could read as unwritten, so the renderer kept an old copy of the vertices. A card
already zero also makes the next marking store skip the group, so other data in the same pages could go stale too. The PC has no
groups, which is why it never showed there.
- Fix: `cpu/tekken_card_mark.h` (`tekken::MarkCard`), the generated code's rule: only a card that is set is zeroed, then its group
  behind the store barrier.
- `tools/tests/card_groups_writers_test.py` did not know the form `base[ea >> 12] = 0`; it does now, and fails on the old code.
- PC: a whole Arcade fight with `banjo_renut_store_cards_verify`, 0 copies changed under clean cards in 22 reports.
- The shader cache made again with that session's `pipeline_list.bin` and the console's own grown cache (`--merge`): 19,930
  variants, 0 failed.

**Console, second test (2026-12-25, with the fix).** No floating pieces were seen and the HUD showed no fault; 71 run-time compiles in 12 minutes; mean 58.8 fps
over 75 windows, 2 under 55.

**The 2D portrait of the character select flickers: the game's own data.** While it is shown, the game gives its quad (320x360,
vertex shader D26545C3CD8DC897) an opacity (`c133.w`) of 205/256 and 230/256 on alternate frames, about 80 % and 90 %. Read on the PC
from the constants of every frame; the draws and textures are the same in all of them. Not compared with an Xbox 360. The Switch build in Ryujinx shows the same
alternation (7-8 % of the portrait's brightness; PC 6-8 %). Left as the game has it.

**The moon's glow in the character select's background** is there on the console (2026-12-25), as on PC. The Switch build in Ryujinx
showed none in the frames looked at.

**The picture beside the player's name (2026-12-25).** The game asks for the Xbox profile's picture (`XamReadTileToTexture`), which
was a transparent tile here. It now comes from, in this order (`app/src/gamer_picture.cpp`): `gamer_picture_file` in the toml;
`profile.png`, `profile.jpg` or `profile.jpeg` next to the NRO; the icon of the console's first user (`gamer_picture_user = 0`; the
base has it off). One that cannot be read passes to the next, and with none the tile stays transparent. A picture that is not square
is cut to its centre. Only player 1 has one. Checked on the PC: a broken `profile.png` passes to a 900x1600 `profile.jpg`, which shows
in the character select and in an Arcade fight; the opponent has none. On the console
(2026-12-25) the first user's icon (256x256) shows in the main menu, the character select and an Arcade fight.

## Sync of 2026-12-18 (base 14672d47, port 948)

**Why one merge over the range.** The base's own tool merges commit by commit; its dry run here gave 63 conflicted files, and
files that several commits touch (lsfg_present.cpp, banjo_renut_tuning.cpp) would have had their conflict blocks stacked. One
three-way merge of each file over 67a15767..14672d47 takes exactly the same change with 21 files to resolve.

**Conflicts.** Most were this port's own 2.0 work that the base took as ports 802-825 (tekken6-nx 24031519) in its own form:
the base's form was kept in each (`function_types.h`, `control_flow.cpp`, `config.cpp`: selector_mask; `xevent.cpp`,
`threading_posix.cpp`: the pulse latch; `virtual_file_system.cpp`, `xboxkrnl_io.cpp`: the failure throttle; `threading_switch.cpp`:
the "auto" forwarder id; `switch_input_driver.cpp`: the handheld player one and L+R+ZR keys; `xam_user.cpp`: all users signed in
and the transparent tile; `textures.cpp`, `draw.cpp`: the cube twins; `smaa.cpp/.h`, `banjo_renut_tuning.cpp/.h`: the composite
width; `app/CMakeLists.txt`: switch-hot.ld by name; `renut_release_shaders.py`: the .txt keep list). Both sides kept: the game
menu's Controllers and glare rows with the base's LSFG rows (`game_menu.cpp`), `GlareScale` beside the base's accessors, the raw
vertex layout's extent beside pgr3-nx's all-words test (`vertex_format.cpp`), the ASF movie notes beside the async-read wait
(`xboxkrnl_io.cpp`), the game menu's deferred controller applet (`switch_input_driver.cpp`). `switch_shaders.ps1`: the base's
(`PY` picks the interpreter). Two doubles that merged "clean" were taken out by hand: this port's own `RepeatedFailureLogged`
(`virtual_file_system.cpp`) and its `banjo_renut_composite_min_width` definition and accessor (`banjo_renut_tuning.cpp`).

**Keys.** The base keeps those fixes off by default. A comparison of every key's default before and after the sync found four
that were on in 2.0 and are off now, and two new keys whose behaviour 2.0 had always; all six are set in
`app/katamari_switch_defaults.toml` (built into the NRO): `thread_pulse_latch_names = "RainCondvar"` (the rain stages),
`banjo_renut_smaa_after_ps = "D1B17C6623378102"` and `banjo_renut_composite_min_width = 1280` (SMAA, internal resolution and HUD
upscale on Tekken's copy shader), `xam_all_users_signed_in = true` (any controller starts the game), `xam_gamer_picture_transparent
= true` (no white square beside the name), `renut_cube_twin = true` (Azazel's crystal body). `jump_table_reject_earlier_target`
was already in `app/renut_config.toml`. Katamari's `banjo_xma_frame_cache = false` came out of the built-in toml (the prompts:
the base's default is on). No key that is off in the base was turned on beyond these.

**Regenerated.** The code (the generator, post_codegen.py, localize_native.py and codegen batch 8 changed: `tools/codegen.ps1`,
then post_codegen.py, 115 steps, no warning), the shader package (the translator changed: `tools/switch_shaders.ps1`, 6,872 shaders,
0 failed; `tools/renut_release_shaders.py --keep out/release/records_missing.txt`), the PC uam (uam patch 19: `ninja -C
out/deko3d_tools/uam-build uam_tool`) and a DKSH cache from the console's 2.0 pipeline list (`tools/deko3d_variant_cache.py
--list out/release/pipeline_list.console.v9.bin --generic`: 13,192 variants, 0 failed). The cache and package tags are unchanged
(`uam110-sw8-bnx7`, `renut7-ultglsl1`).

**Checked.** The generator, the PC build and the release-configured Switch build. The PC build through the attract movie (150 s)
and, with the scripted input, to an Arcade fight and back to the main menu (200 s): pictures right, no error beyond the usual
`cache:` lookups. Ryujinx was not run (this port runs it only when asked).

**Two fixes the sync needed.** (1) Port 825's form in `app/CMakeLists.txt` replaced `${CMAKE_MATCH_0}` after an
`if(... MATCHES " ")`, which had set it to " ": in a build folder with a space in its path every space of `switch.specs` became
"-T switch-hot.ld" and the Switch link stopped ("cannot find switch-hot.ld--require-defined=main"). It now replaces the
specs' own match. (2) Game-code idea 267 (the guest registers in x27, `sdk/include/rex/ppc/fixed_ctx.h`) came in with this
range: `tools/fixed_ctx_check.py` found 8 host functions of this port calling the game through a function pointer without
RexGuestCall (the particle natives' originals and their force-field call, the skinning jobs' originals, the WMV3 decoder
hooks' originals). They now call through `rex::ppc::CallGuest`; the check says 0 and 0.

**Tests.** 60 of the 67 Python tests the range added or changed pass. Of the 7 others, 4 fail in the base's own checkout too
(`build_stamp`, `pgr3_gpu_round`, `prefetch_ab`, `resolve_clears_held`), 2 check Katamari's own lists and settings
(`katamari_composite_hook`, `port_natives`), and `uam_pgr3_gpu_round` stops when uam runs with its test-only flag bits 30-31
(the base's checkout has no uam.exe, so there it checks nothing); the cache's compiles with the default flags all succeeded.

**Console package.** The release-configured NRO (69.7 MB), the test GLSL package (`app/out/renut_switch_release/sd`) and the
DKSH cache above, for an A/B against 2.0 on the console.

**Left for the console or for a decision.** A/B of the synced NRO against 2.0 in Cemetery and a rain stage; the trail and the
run-ahead helper need this game's rules from console miss recordings (with none, both stay idle); the hot roots' -O2 list is
optional (the base's prompts: ask first); a new PGO training is a release step, not a sync's (the NRO was built with 2.0's
profile, which the regenerated code partly no longer matches). The installer was not changed: its translator and uam would
need rebuilding from this tree before a release.
