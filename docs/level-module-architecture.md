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
