# Work that could move from the CPU to the GPU (candidates, 2026-12-07)

Not started. Collected here so the heavy stages (Lightning Storm and Cemetery, ~45-57 fps in handheld at stock clocks)
can get CPU time back. Figures are from the console runs in `switch-port-log.md`. They were measured with sampling or
the frame chain on, so they show where the time goes, not exact costs.

## Constraints first

- **Handheld is CPU-bound** (main thread ~14 ms busy plus ~3 ms of waits, frame ~18 ms). Moving work to the GPU helps
  here.
- **Docked was GPU-bound** at 1536x864 (~13 ms of GPU a frame, the CPU half idle). Since 2026-12-07 the docked 3D scene
  is drawn at 720 again. Every candidate below must be measured docked too, because it adds GPU time there.
- The GPU results only have to be right for drawing. Anything the game's own code reads back (collision, gameplay)
  stays on the CPU and must stay bit-exact.
- deko3d has compute shaders. The renderer already has a draw-time buffer path and the shader-side byte swap
  (`banjo_deko3d_uam_prmt`).

## Candidates, most to least promising

### 1. Character skinning (`sub_82548758`, `sub_825481F8`)

- **Cost now:** the five skinning workers use ~7.6-9.4 ms of CPU a frame. The workers are limited by memory traffic,
  not by the arithmetic. The main thread waits ~1.5-2.5 ms a frame on their semaphore (F8000080). The native NEON
  kernel already has the record prefetch and the bone table swapped once a job (`tekken_skin_native.cpp`).
- **Change:** intercept the job where the native hooks it now. Upload the bone matrices (7 vectors each) and the
  records (64/96 bytes, four bones and weights). Run the 112 multiply-adds a record in a compute shader (~18,000
  records a frame). Write straight into the vertex buffer the renderer draws from. Signal the job semaphore at the
  point the game expects.
- **Before it:** confirm on PC (`tekken_memsnap`, a watch on the output range) that the game never reads the skinned
  vertices back on the CPU. If it does, this candidate mostly falls apart.
- **Risk:** the GPU's rounding differs from the CPU's (fused multiply-add), so the vertices are not bit-identical. That
  only matters if the CPU reads them. Large change, so it goes behind a cvar with the CPU path kept.

### 2. Converting and checking the skinned vertices on the render thread

- **Cost now:** the render thread reads back ~2.0-2.3 MB of skinned vertices a frame, swaps them (`SwapWords`),
  hashes them (`TrackConvertedStream`) and copies them to the GPU buffer. That is ~2 ms a frame. `ConvertVertices` as
  a whole is ~5 ms. Part of `PagesClean` (24 % of the render thread) checks those same pages.
- **Change, step one (CPU, no GPU cost, same result):** the skinning native writes its output once, already in host
  order, into a buffer the GPU reads ("shadow without a copy"). Its range is marked as converted, so the render thread
  skips the read, swap, hash and page proofs.
- **Change, step two (GPU):** where a stream must stay in guest memory in the Xbox's byte order, the vertex shader
  fetches it raw and swaps the bytes itself (PRMT). The CPU conversion goes; the change hash is still needed.
- With candidate 1 this disappears on its own. Step one is still worth doing first: it is cheaper and safe.

### 3. Rain and snow particles (`sub_822E05C0`, `sub_822E10F0`)

- **Cost now:** native NEON with prefetch. On the rain stages three worker threads use ~16 % of a core each, two
  thirds of it in these two functions. Rain took the stage from ~44 to ~49 fps when it went native.
- **Change:** a compute shader updates the particle records and writes the vertex slots.
- **Catch:** the respawn uses the game's RNG (0x829C4C90) and the force field `sub_822B71B8` stays on the CPU. Either
  the respawns are left on the CPU, or the RNG sequence the game expects is reproduced.
- Only the rain and snow stages gain from this.

### 4. Smaller renderer items (only if a profile shows them)

- Decompressing depth on the GPU only when a shader reads it (from `ultimate-base-notes.md`).
- Quad index expansion: measured at 0.10-0.12 ms a frame. Not worth moving.

## Not movable

- `PagesClean` / `PmullHash` themselves check guest memory written by the CPU, so the GPU cannot do it. They shrink
  only when fewer pages need checking (candidate 2).
- The main thread's own game logic (frame-locked, flat profile). Its lever is the recompiler (VMX128 lowering, FPCR
  switches grouped per block), not the GPU.
- XMA audio decoding (FFmpeg, ~13-18 % of a core).

## Order

1. A console profile with stack sampling, handheld and docked, on Cemetery, Lightning Storm and Mystical Forest. It
   gives today's numbers after SMAA, the docked 720 change and the bone table. It also shows whether anything is
   skinned twice (the shadow pass, unseen models).
2. Candidate 2, step one.
3. Candidate 1, if skinning is still the main thread's largest wait.
4. Candidate 3, only if the rain stages are still the slowest.

## Findings for candidate 1 (2026-12-07, PC)

- **The skinning inputs do not change.** `tekken_skin_census` (diagnostic, off by default, in
  `tekken_skin_native.cpp`) hashes every job's input records and compares them with the last job at the same address.
  `out/pc_runs/skin_census` covers 130 s through the menus into a Practice fight on Mystical Forest:
  - 720,000 jobs and 172 million records;
  - 374 distinct record addresses, the meshes;
  - same bytes as last time in every job but one.
  The output addresses vary: 23,749 of them, recycled between jobs. So a GPU version uploads each mesh's records
  once, and only the bone matrices every frame.
- **Where the output goes: not traced yet.** Prototype phase 1 below disproved the first guess, that the main thread's
  gather `sub_82533C00` reads the workers' output.
- **Render thread.** The 2026-11-27 profile has the render thread reading ~2.0-2.3 MB of skinned vertices a frame
  (`SwapWords`, raw layout). Streams that change every frame are marked "dynamic" after three drops. Each frame the
  renderer then reads, swaps and writes them in full at the kick, without hashing them.

### Prototype phase 1: the gather is not part of the skinning (2026-12-07, PC)

`tekken_skin_gpu_census` (off by default, `tekken_skin_native.cpp` / `tekken_skin_gpu.h`, needs
`tekken_hand_skin_gather`) has the jobs note their output ranges and the gather check what it reads. Cemetery,
`out/pc_runs/skin_gpu_census`:
- 110,000 gathers and 108 million elements.
- None read a job's output.
- The gathers read 48-byte elements at 0xA8xxxxxx-0xABxxxxxx, some before any job has run. The jobs write at
  0xBACxxxxx.
- So `sub_82533C00` copies other vertex data, static meshes most likely, with a stride of 48. It is not the second
  half of the skinning.

The comment on the gather native in `hot/banjo_hand_natives.h` and its 2026-11-24 entry in `switch-port-log.md` call
its source "the skinning workers' output". That was an assumption; the census shows otherwise.

What this changes:
- The average position traced below belongs to the gather, not to the skinning. That trace stays as a fact about the
  gather. It no longer bears on the design.
- The skinning outputs (64- and 32-byte elements, four or two float4) are most likely bound directly as vertex
  streams. That would make the GPU version simpler: the compute pass writes the stream the draw reads, with no gather in
  between. **To check next:** that the renderer's streams match the job outputs exactly (address, stride 64/32), and who
  creates the jobs and sets job+16.
- Candidate 2 step one needs re-reading too. Its writer would then be the skinning workers, which are off the main
  thread.

### Prototype phase 1b: the renderer reads each job's output as one vertex stream (2026-12-07, PC)

`tekken_skin_gpu_census` now also checks every queued stream fill (`FlushVertexFillsImpl`, `draw.cpp`) against the
job output ranges, by physical offset. Cemetery, `out/pc_runs/skin_gpu_fills`, ~130 s:
- 1.25 million fills, 16.6 GB converted, 11.4 GB of it from job outputs.
- **738,126 fills match a job exactly:** same start, a stride equal to the job's element size (64 or 32), and the same
  count. All of them are endian mode 2 (8in32).
- 665,686 jobs; of the 664,897 replaced by a later job, only 106 were never read by a fill.
- 449 fills sit inside one job. 82,024 "partial" fills are small streams (3-4 vertices, strides 48/32/16) in memory a
  job had used earlier. The registry keeps a job until another job overwrites its range, so these are recycled memory,
  not reads of skinning output.

So each skinning job's output is one vertex stream that a draw reads whole: float4 elements, 64 bytes (four of them)
or 32 bytes (two), swapped 8in32. A GPU version writes exactly that stream. No gather is in between.

**Still open:** whether any CPU code reads the outputs between the job and the draw. The next step tests that, and is
useful on its own:

### Next: phase 2, the output kept off guest memory (CPU, PC test)

- The job writes its results in host order to a side buffer, registered by output range for the frame. Guest memory
  gets a recognisable poison instead (test only).
- An exact-match fill copies from the side buffer instead of reading and swapping guest memory.
- If the game looks and plays the same with the poison, no CPU reader matters, and the render thread skips the read
  and swap of ~2 MB a frame. The extra writes land on the worker threads, which are off the main thread.
- Phase 3 replaces the side buffer with the compute pass. The registry, the fill hook and the checks stay.

### Phase 2 done: the output kept off guest memory (2026-12-07, PC)

`tekken_skin_side` (0 = off, the default; kInitOnly):
- **The side buffer:** a 64 MB host ring (`tekken_skin_native.cpp`, `tekken::skin_gpu::SideAlloc`). The job writes
  its output there in host order (`Run<kFull, true>`, the same floats, so the same bytes after the 8in32 swap). It
  registers the range by physical start; a later job over the range replaces it.
- **The renderer side:** `FlushVertexFillsImpl` (`draw.cpp`) asks `SideCopyFill` first. For a fill that reads a job's
  whole output and converts as a plain 8in32 swap (raw layout: Copy32 elements at their guest offsets, host stride =
  guest stride), it copies the side data. Such a fill never becomes a cached copy. The raw layout needs
  `tekken_vertex_raw_layout`, which is on in the Switch defaults; on PC pass it on the command line.
- **Modes:** 1 = guest memory written as before too (the job also swaps its output into the side buffer); 2 = guest
  output poisoned with 0xFF (NaN), a test; 3 = guest output not written.

PC, Cemetery, Practice with attacks, `--tekken_vertex_raw_layout=true`:
- **Mode 2** (`out/pc_runs/skin_side2`, 150 s): the character select and the fight are drawn complete, with the same
  2-hit, 36-damage combo. 885,281 fills were served from the side buffer, 0 stale, no fault. A draw or any other path
  reading the guest output would have shown NaN vertices.
- **Mode 3** (`out/pc_runs/skin_side3`, 140 s): the same pictures and the same combo, 872,094 fills served.

So nothing that shows on screen reads the skinning output from guest memory, and the game logic did not change in
these fights (the same combo and damage from the same inputs). A CPU reader whose effect never shows cannot be ruled
out by this test.

**Not measured:** the speed. The render thread no longer reads and swaps those streams; it copies them. The workers no
longer write guest memory in mode 3 (they write the side ring instead). It needs a console A/B: mode 0 against mode 3,
the same fight.

Phase 3 replaces the side ring and the copy with the compute pass: the registry, the fill hook and the checks stay.

### Phase 3 prototype: the skinning computed on the GPU (2026-12-07, PC)

`tekken_skin_side = 4`:
- **Worker** (`GpuJobRegistered`, `tekken_skin_native.cpp`): runs only the bone pre-pass (`PrepareBones`, the job's
  bones swapped into the thread's table). It copies that table up to the highest slot named into the side ring and
  registers the job: output range, count, kind, first index, records address and the bones' ticket. It does not
  compute, and it writes no guest memory. An index past the table, or no room in the ring, runs the job on the CPU as
  mode 3 and forgets the range.
- **Render thread** (`DispatchSkinLocked`, `draw.cpp`, called at the start of every draw, fast and slow paths): takes
  the pending jobs.
  - Records go up once per mesh, kept by (address, count, kind) with an 8-byte sample to notice a reused address. They
    live in the first 32 MB of `skin_inputs`. 321 meshes, 7.0 MB.
  - Each job's bones go to a 16 MB ring after that.
  - The upload goes through the upload ring and `copyBufferRegion`. Then `skin_cs` runs once per job into a 32 MB
    outputs ring (`StorageBufferFlags | VERTEX`), with the barriers and pipeline resets of `ConvertExportedStreamsLocked`.
- **BindStreams:** a raw stream that exactly matches a dispatched job binds the outputs ring at that job's place
  (`SkinOutputFor`, which also checks the ring has not passed it).
- **Shader** (`shaders/host/skin_cs.hlsl`, `gpu.cmake`): one thread per record. It swaps the record's words itself and
  does the same operations in the same order as the CPU kernel. The GPU may fuse multiplies and adds, so the result is
  not bit-identical to the CPU. It is only drawn (phases 2-3).

PC (D3D12), Cemetery, Practice with attacks (`out/pc_runs/skin_gpu4`, 140 s):
- The characters are drawn correctly, with the same 2-hit, 36-damage combo as modes 0-3.
- 560,005 jobs dispatched; 1,233,206 stream binds from the GPU outputs; 0 registered jobs drawn before their dispatch.
- No warning, no fault.

**Not done yet:**
- The Switch build of `skin_cs`: the deko3d blob comes from the same `renut_host_shader`.
- The console measurement: mode 0 against mode 4, handheld and docked.
- ~~The worker still reads every record once a frame in `PrepareBones`, to find the bones.~~ Done the same day
  (`MeshBonesOf`): the bone indices a mesh names are found once per mesh and thread, kept by (address, count, kind) and
  checked against the first record's first 8 bytes. A job now reads only its bones from guest memory, and copies them
  swapped into its snapshot at slot (index - first). An index below the first or 256 past it runs the job on the CPU.
  PC, Cemetery (`out/pc_runs/skin_gpu4b`, 140 s): 700,101 jobs dispatched, the characters drawn correctly.
- The registry and queue use a mutex.

### Console test X: the skinning on the GPU in handheld (2026-12-09)

One NRO (PGO + LTO, release shaders), three `tekken_skin_side` values set in `katamari.toml`. Practice, Lili vs Armor
King in Cemetery, handheld, stock clocks (CPU 1020 MHz, GPU 460.8 MHz). Each mode ran once, so these numbers are one
run each. The game's motion blur option was ON in all three. The fight periods are the 10 s `frame_chain` periods
with the main thread busy above 13.5 ms:

| Mode | Fight periods | fps | p90 frame | main busy | render busy |
|---|---|---|---|---|---|
| 0, CPU writes guest memory (as before) | 21 | 53.6 | 21.6 ms | 14.62 ms | 13.48 ms |
| 3, CPU writes only the side buffer | 19 | 54.6 | 20.2 ms | 14.45 ms | 12.81 ms |
| 4, GPU (`skin_cs`) | 21 | 57.0 | 20.4 ms | 14.68 ms | 14.77 ms |

- Mode 4 kept every looked-up skinned stream on the GPU ("registered but not dispatched 0") and stopped at 298 meshes
  kept (6.5 MB). The characters were drawn with the right shapes.
- The render thread is about 1.3 ms busier (the dispatches and uploads), and its wait on the main thread falls from
  ~4.5 ms to ~1.6 ms.
- The smears the tester saw in motion are the game's motion blur. The background, which is not skinned, is smeared
  as well. The game draws its blur only when it thinks it has time to spare, so it showed up more often in mode 4:
  0-35 frames per 10 s in the fight and 134-193 later in the run, against 0-5 in mode 0. With the option off they
  should not appear (not yet checked).
- Not measured yet: docked, a second run of each mode, and mode 4 with the blur option off.

### Design for candidate 1 (to be revised after the check above)

1. **Workers:** do not compute. Note the job (records, count, the two bone tables, the first index) for the frame,
   and swap the named bones once (the existing bone pre-pass) into a per-frame GPU buffer.
2. **Records:** upload each mesh's records once, keyed by address and hash. Upload them again only if the hash changes.
3. **Renderer:** in `BindStreams`, before the stream cache, a registry hit on a job's output range binds the GPU-built
   buffer, the same way as the existing `gpu_streams` (memexport) branch. A compute pass (modelled on
   `stream_convert_cs.hlsl` / `ConvertExportedStreamsLocked`) writes the outputs in host order before the frame's draws.
   The guest-side checks are needed in the other key paths too: `DrawStreamKeys`, the whole-buffer paths and the
   stream proofs.
4. **Open:** whether any CPU code reads the job outputs. If something does, the CPU must keep writing them.
5. **Expected CPU back:** the workers' 7.6-9.4 ms, the main thread's 1.5-2.5 ms wait for them, and the render thread's
   ~2 ms of read and swap. **GPU cost:** ~20,000 vertices a frame, small. Measure it docked anyway.

### Checked: Cemetery, and the gather's average position (2026-12-07)
- **Cemetery** (`out/pc_runs/skin_census_cem`, Practice, Lili vs Lili, rain, 180 s): 1.24 million jobs, 312 record
  addresses, 0 changed. The same result as Mystical Forest. Other characters and stages have not been run.
  Practice input on PC: `20:START,30:A,37:DOWN,40:A,45-50:DOWN x6,54:A,62:A,70:A,78-82:RIGHT x5,83:DOWN,88:A`. The
  stage grid is two rows of eight; Cemetery is row 2, fifth, and Mystical Forest the next one. The menus do not
  always take the inputs at the same pace, so check the captures.
- **The average position is only a draw-sorting value.** `sub_825234A0` passes a 16-byte stack slot (r1+128) as the
  gather's sum address, through `sub_825341F0` (its 9th argument). Right after, it transforms that point by a 4x4
  matrix (`sub_8251C900` -> `sub_8251C578` -> `sub_825154E8`) and keeps the Z plus a bias from the mesh object (+212)
  as a depth. That depth and the object go into a list of (object, depth) records (`sub_82519DB0` ->
  `sub_82528FF8`, buffer at 0x829F0280, at most 4,095 entries). Its consumer was not found; most likely the draw order.
  No game-logic reader was found. When the mesh object has flag 0x40000 at +8, `sub_825341F0` copies a vector cached
  at its +228 instead of gathering.
- This is the gather's average, and phase 1 showed the gather is not part of the skinning.
