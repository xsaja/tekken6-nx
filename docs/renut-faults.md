# Renut faults found in this port, and their fixes

The faults this port met with Renut (the renderer), what caused each one and how it was solved. A summary: the measurements
and the full story are in the linked documents. Some were Renut meeting something Tekken 6 does and its first games did not;
others were made by this port's own code around it, or looked like a renderer fault and were not.

## Solved in the renderer

| What was seen | Cause | Fix |
|---|---|---|
| Fights showed only the HUD, and the frame rate fell from 58 to 9 fps during a run | Tekken's indexed strips use the primitive-reset index (0xFFFF / 0xFFFFFFFF). Renut counted it as a vertex, so each such strip converted 65,536 vertices, drew garbage triangles or was dropped | The range is worked out without the cuts, which are passed on as the host's own reset index (`render/draw.cpp`; since 2.0 the ultimate base's form of the fix) |
| Crash about 3.5 s after the start | The game binds shaders through `D3DVertexShader_Bind` (`sub_824DCE60`), which was not hooked and read Renut's vertex declaration as if it were the XDK's | The function is hooked in Tekken's five-argument form, and `XGRegisterPixelShader` too (`hooks/shader.cpp`) |
| The picture stopped after the first frame | Tekken waits for a vertical blank callback, and Renut's device creation replaces the code that sets up that interrupt | A 60 Hz guest thread calls the game's callback (`hooks/device.cpp`, `StartVBlankThread`) |
| The hooks were never called | The calls had already been turned into direct ones while the hooks still had another game's addresses | Code generated again with Tekken's addresses; `tools/direct_calls.py` leaves hooked functions out |
| Fighters, boot logos, portraits and stage thumbnails missing | Their shaders were not in the cache made at build time. Each stage has its own set inside the game's files | `tools/dump_tekken_shaders.py` takes the shaders out of the game's files, so the cache holds them |
| Some of the game's own shaders were ignored when the cache was made | The container scan of XenosRecomp expected a header field to be 0; in Tekken's vertex shaders it is 0xC0 | A file that is exactly one container is accepted whatever that field holds |
| Crash at the start in about one launch of three (PC) | Two threads drew the overlay, and the first could run before the overlay had its first frame | One overlay frame is built before either starts (`overlay_ui.cpp`): 0 failures in 20 launches |
| Azazel's crystal body dark on PC and invisible on the Switch | His shader reads a 2D texture as a cube map. The Xbox 360 allows it; Renut gave the shader an empty cube | The translator marks those reads and the renderer makes a cube with the picture on its six faces (`CubeTwinSlotLocked`) |
| The GPU hung in Azazel's fight with the first version of that fix (Switch) | The copy from the 2D picture to the cube's faces, image to image, with a BC1 texture | The cube is filled from the game's own bytes through the normal upload |
| No motion blur on PC | The D3D12 pipelines never set the stencil reference, so every draw used 0 | `stencilRef` is set when the pipeline is made (`plume_d3d12.cpp`) |
| `tekken_glare_scale` did nothing on the Switch after the move to the ultimate base | The renderer hands a finished target over instead of copying it, and the scale is applied in that copy | The glare's target is not handed over when the scale is not 1 (`ResolveTargetsLocked`) |

## Made by this port's code

| What was seen | Cause | Fix |
|---|---|---|
| 2.0, Switch only: pieces of the characters drawn away from them, and HUD parts missing or displaced for a few frames | Renut looks at one byte for each 64 store cards to know whether memory was written. This port's own skinning and particle code marked the card and not that byte, so old vertices could be kept | `cpu/tekken_card_mark.h` marks both. `tools/tests/card_groups_writers_test.py` now finds this mistake. In the console test after it, no floating piece or HUD fault was seen |
| 2D art missing on the Switch (logos, portraits) | Not the renderer: `tools/loop_locals.py` wrote a loop's results where they were never run, so the 2D matrices were zero | The results are written before the jump, and the tool rejects such loops |

## Looked like a fault and were the game's own

- **Motion blur that comes and goes on the Switch.** The game turns it off by itself when the CPU or the GPU is too busy.
  `tekken_blur_always` skips that check, at about 3 ms a frame.
- **The wide white glow on bright stages.** The game's own glare. `tekken_glare_scale` lowers it; the default is 0 (none).
- **The large 2D portrait of the character select flickers.** The game alternates two opacities. Left as it is.
- **The red strip above the life bar.** The game draws it, and it has no text.
- **A character select with 2D portraits only.** A setting stored in some save files.

None of these was compared with an Xbox 360; they were read from the game's code and data.

## Still open

- Lili's dress looked far too shiny on some stages, and a wall texture flickered once (PC, 2026-11-06). Neither has been
  looked at again since the later fixes.
- A shader the release does not have is compiled the first time it is needed, which can be seen as a short stutter.

## Where the details are

- [tekken6-notes.md](tekken6-notes.md): the device layout, the first Renut runs, the shader dump, the red strip.
- [switch-port-log.md](switch-port-log.md): the 2D art, Azazel, the motion blur, the glare.
- [ultimate-sync.md](ultimate-sync.md): the store cards and the portrait.
- [ultimate-fixes.md](ultimate-fixes.md): the fixes that came with the ultimate base from other ports.
