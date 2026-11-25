# Level Module Architecture

The level runtime is shared. A mission supplies data and scripts through
`LevelProfile`; it should not get a copied `LevelScene` implementation.

## Shared modules

- `level_update.cpp`: input, pause, result and menu state transitions.
- `level_sim_*.cpp`: player/camera, ECL VM, actors, bullets and photo rules.
- `level_photo.cpp`: capture, best-shot and photo presentation.
- `level_render.cpp`: common draw order, masks, HUD and effects.
- `level_replay.cpp`: replay record, playback and save flow.
- `level_world.cpp`: STD loading, camera script and world rendering.

### STD fog

The STD script owns the field haze. Opcode 8 carries `(colour, start, end)` as
an ARGB dword plus two floats, and opcode 9 tweens `(colour, start, end)` over
its duration; retail `0x403440` keeps the colour beside the linear range and
`0x402750` hands it to `D3DRS_FOGCOLOR`. Record nibble 8 (the ground quad) enables
D3D vertex fog; billboard mode 6 fades towards the fog colour by distance.
Billboard mode 4 stays unfogged.

Only `world01` (LV1) keeps black. `world02` starts black and tweens to
`0xFF9080C0` (lavender), `world03` to `0xFFA0B0A0`, `world04` to `0xFF402040`
and so on. Hardcoding black, or dropping the colour while keeping start/end,
turns every stage after LV1 into a night scene: at tick 420 of LV2-1 the retail
field reads `(143,127,191)` on the far edge and `(42,82,158)` near the camera,
while the black-fog port read `(26,32,40)` and `(39,88,163)`.

### World ANM and camera

Each STD record owns an ANM VM, shared by its placed instances (retail `0x402C80`,
`0x402E90`). Its selected sprite, colour, UV scrolling and three-axis rotation are
evaluated rather than treating the script id as a static sprite. Ground records
override scale with nonzero STD dimensions. STD opcodes 10/11 implement Hermite
eye/facing interpolation (`0x4048B0`), and opcode 12 drives eye offsets and camera
roll. LookAt uses `eye + offset` and targets `eye + facing` (`0x425AA0`).

Declaration backgrounds remain shared ANM presentation: descriptor 0 then 1,
native render modes and texture alpha. Their VMs and the declaration ring freeze
with the photo manager; UV increments once per active VM update, independent of
global slowdown. Aiming's outside filter composites over both backgrounds.

## Mission-owned data

`level_profile.hpp/.cpp` exposes `LevelProfile`, which currently contains the
retail scene-table resources and the required photo count. `LevelScene::load`
resolves this object once and passes its values to the shared systems. The
initial photo count is seeded before the first VM tick; ECL opcode 141 may then
confirm or override it exactly as the retail script does.

When bringing up a new level, add or verify the scene-table entry and resource
data first. Add a runtime adapter only when a trace proves that the shared
photo rules, VM services or STD interpreter cannot represent that level. Keep
such an adapter behind a profile capability or a small module; do not branch on
`mission == ...` throughout the renderer or update loop.

## Validation boundary

Every new level should have a replay or fixed-input trace covering actor
spawns, bullets, shutter events, photo scores, result timing and diagnostics.
The shared LV1 regression must continue to pass after profile changes.
