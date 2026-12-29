<p align="right"><b>English</b> | <a href="README.ru.md">Русский</a></p>

# GoldNav

Waypoint-free navigation for Counter-Strike 1.6 / GoldSource. A native Metamod module plus
AMXX natives: any entity (except players) walks to the given coordinates in a sensible way —
around walls and crates, up stairs and ramps, down ledges, and around players standing in
its way.

The navigation grid is built automatically when a map starts (a fraction of a second to a
couple of seconds). No waypoint files to prepare.

Version: **2.1.0-dev** · Author: **Hozon** · Telegram: [@AmxM0dX](https://t.me/AmxM0dX)

## 2.1.0-dev

Predictive pursuit with a configurable time horizon. Per-NPC stuck penalties expire and bypass shared path caching. See pawn/include/goldnav.inc.

[GitHub](https://github.com/H0z0n/GoldNav/releases/tag/v2.1.0-dev)

## 2.0.0-dev

Explicit map actions for nearby doors, buttons, breakables and lifts. Route via a selected teleport or scripted link. Pawn owns damage and custom transport. Use goldnav_stop_following to cancel pending travel.

[GitHub](https://github.com/H0z0n/GoldNav/releases/tag/v2.0.0-dev)

## 1.9.1-dev

Vault now sweeps a parabolic jump arc and emits jump and landing events. Speed sets horizontal units per second. Blocked arcs are rejected. Auto animation uses distance-synchronized run (goldnav_sync_gait) for the standard CS player rig to avoid the walk T-pose.

[GitHub](https://github.com/H0z0n/GoldNav/releases/tag/v1.9.1-dev)

## 1.9.0-dev

Optional stance interpolation, sequence matching, target-facing strafing, checked vault and direct 3D swim segments. See pawn/include/goldnav.inc. Vault and swim require a centered 32×32×72 NPC. Chain swim goals for bends.

[GitHub](https://github.com/H0z0n/GoldNav/releases/tag/v1.9.0-dev)

## 1.8.1-dev

Fixed NPCs floating above the floor when crouching. A centered standing hull now lowers its origin by 18 units on crouch and restores it on standing. Foot-anchored models retain their original floor offset.

GN_ANIM_CROUCH takes priority over run_sequence. Stopping under a low ceiling holds the crouched pose until there is room to stand. The GIGN examples use crouchrun.

## What's new in 1.8

GoldNav 1.8.0-dev adds an in-game navigation editor for administrators. Edit nodes, links between neighboring cells, crouch-only passages and exclusion zones. Changes affect routing and can be saved per map. Undo individual edits or discard changes since the last save.

Update both modules and goldnav.inc. Enable FakeMeta and goldnav_editor.amxx, grant ADMIN_RCON to the editor and run `gn_edit on` in the game console. All 37 Pawn natives and 15 forwards now have Russian documentation. The C++ version query now reports 1.8.0.

[Editor commands](docs/editor.md)

## What's new in 1.7

A bounded route cache, BSP-specific disk cache and priority scheduling reduce repeated planning work. See [commands and limits](docs/debug_commands.md). The optional [stress plugin](pawn/examples/goldnav_stress.sma) is for isolated local de_dust2 tests only. Dense opposing traffic can still block routes.

## What's new in 1.6

Find cover or escort a leader in a column, line, wedge or escort formation. [API and limitations](docs/public_api.md). Run `gn_tactics` on local de_dust2 with FakeMeta and [goldnav_tactics.amxx](dist/common/addons/amxmodx/plugins/goldnav_tactics.amxx). A temporary blocked slot forces the line into a column. Removing the zone restores the line.

## What's new in 1.5

NPCs can patrol with timed stops and retreat from danger. [API and limitations](docs/public_api.md). Run `gn_behavior` on a local de_dust2 server with FakeMeta and [goldnav_behavior.amxx](dist/common/addons/amxmodx/plugins/goldnav_behavior.amxx). The log shows pause, resume, and the final separation.

## What's new in 1.4

Routes can avoid temporary danger zones and react to rotating doors and other moving brushes. Standard 32×32×72 NPCs can crouch under obstacles. Acceleration and braking limits are opt-in. See the [API and limitations](docs/public_api.md).

Enable [goldnav_lab.amxx](dist/common/addons/amxmodx/plugins/goldnav_lab.amxx) on a local test server with FakeMeta. Run `gn_lab` from the server console on de_dust2. Watch the log for crouch, standing, two route changes and arrival (result 3). The lab creates a temporary invisible obstacle between the spawns.

## What's new in 1.3

- **Target tracking.** `goldnav_follow_entity` follows a moving target, stops at the requested distance and resumes when the target moves away.
- **Crowd movement.** NPCs anticipate oncoming traffic, yield and queue at occupied ladders. Pawn plugins can set personal space and avoidance priority.
- **Surrounding a target.** `goldnav_surround_entity` assigns positions around a moving target. When a position is blocked, GoldNav tries another angle or a wider radius.
- **Animations.** Assign model sequences by name or index for eight movement states and adjust playback speed.
- **Events and diagnostics.** Nine new Pawn forwards cover movement start, jumping, landing, ladder entry and exit, getting stuck, route updates, target loss and obstacle detection. Run `goldnav_stats` for navigation counters and average frame time.
- **Demo.** Enable `goldnav_scene.amxx` on a test server, join a team on `cs_assault` and run `gn_scene` in the server console. Run `gn_scene_stop` to end the demo early.

Update both the Metamod and AMXX modules along with `goldnav.inc`. All 10 automated tests passed on Windows and Linux. All five scenes were tested on a local Windows HLDS server.

[Download for Windows and Linux](https://github.com/H0z0n/GoldNav/releases/tag/v1.8.1-dev) · [goldnav_scene.sma](pawn/examples/goldnav_scene.sma)

## What's new in 1.2

- **Run animation.** Pass the model sequence as the optional sixth argument to
  `goldnav_move_to`. GoldNav restores the previous sequence on stop. Existing calls still work.
- **Ladders.** Entities can climb and descend vertical `func_ladder` brushes with a clear exit.
- **Gap jumps.** Set both height and horizontal range. GoldNav checks the arc and compares
  jump and detour costs. A range of zero disables gap jumps.
- **Movement.** Smoother turns and ladder transitions, with momentum preserved on landing.

Update both modules and `goldnav.inc` together. The [hostage example](pawn/examples/goldnav_hostage.sma)
provides `gn_spawn`, `gn_go` and `gn_remove` for admins with ADMIN_RCON.

## What's new in 1.1

- **Dynamic objects.** The navmesh follows the map: when a door opens or closes, glass breaks, or
  someone places a crate or any other `SOLID_BBOX` entity, the grid around it is rebuilt
  automatically and walking entities re-plan. Turn off with `goldnav_dynamic 0`.
- **Jumping.** `goldnav_set_jump_height(ent, height)` lets an entity jump onto ledges and crates up
  to that height; `goldnav_set_max_drop(ent, height)` limits how far it is willing to drop.
- **Smoothness.** Acceleration and braking with inertia, turns along an arc, earlier turn-in.

## What's inside

| File | Where to put it | What it is |
|---|---|---|
| `goldnav_mm.dll` / `goldnav_mm.so` | `addons/metamod/dlls/` | the module itself (Metamod plugin) |
| `goldnav_amxx.dll` / `goldnav_amxx_i386.so` | `addons/amxmodx/modules/` | natives for AMXX plugins |
| `goldnav.inc` | `addons/amxmodx/scripting/include/` | header for `.sma` files |
| `goldnav_chicken.amxx` | `addons/amxmodx/plugins/` | test plugin with a chicken |
| `goldnav_hostage.amxx` | `addons/amxmodx/plugins/` | optional hostage.mdl example |

Prebuilt files are in [`dist/`](dist/) (and attached to the release).

## Installation

1. Copy the files according to the table above.
2. `addons/metamod/plugins.ini`:
   ```
   win32 addons\metamod\dlls\goldnav_mm.dll
   linux addons/metamod/dlls/goldnav_mm.so
   ```
3. `addons/amxmodx/configs/plugins.ini`: `goldnav_chicken.amxx` (needs the fakemeta module).
   You don't have to list `goldnav_amxx` in `modules.ini` — plugins load it automatically.
4. Start the server. The console should print `[GoldNav] navmesh [32x32] ready: N nodes ...`.

## Try it: the chicken plugin

| Command (console / chat) | Action |
|---|---|
| `goldnav_chicken` / `/chicken` | spawn a chicken (`models/chick.mdl`) where you are aiming |
| `goldnav_goto` / `/goto` | send your chickens to the point you are aiming at (the path is drawn as a beam) |
| `goldnav_goto x y z` | ...or to explicit coordinates |
| `goldnav_follow` / `/follow` | chickens follow you |
| `goldnav_block` / `/block` | place an obstacle (a red chicken) where you aim — chickens walk around it |
| `goldnav_unblock` / `/unblock` | remove your obstacles |
| `goldnav_stop`, `goldnav_remove`, `goldnav_where` | stop / remove / print aim coordinates |

Plugin cvars: `goldnav_chicken_speed 150`, `goldnav_chicken_jump 45`, `goldnav_chicken_path 1`,
`goldnav_chicken_admin 0`.

## Using it in your own plugin

```pawn
#include <goldnav>

public send(ent, Float:goal[3])
{
    goldnav_set_jump_height(ent, 45.0);  // optional: can jump onto 45-unit ledges
    goldnav_move_to(ent, goal, 200.0);   // the module does everything else
}

public goldnav_move_finished(ent, result)
{
    // result: GOLDNAV_STATE_ARRIVED or GOLDNAV_STATE_FAILED
}
```

Docs (in Russian): [public API](docs/public_api.md) · [architecture](docs/architecture.md) ·
[server commands and cvars](docs/debug_commands.md) · [limitations](docs/roadmap_deferred.md).

## Building

```
git submodule update --init --recursive
```
Windows: [docs/build_windows.md](docs/build_windows.md) · Linux: [docs/build_linux.md](docs/build_linux.md).
The core and its unit tests build without any SDK: `-DGOLDNAV_BUILD_ENGINE_MODULE=OFF`.

## What has been tested

- 10 unit-test suites for the core (generator, pathfinding, walker, path following) on a synthetic world.
- A live Windows HLDS (build 6153, Metamod 1.21-am, AMX Mod X 1.9, ReGameDLL): an entity walks
  spawn ↔ spawn routes on de_dust2, de_nuke, de_inferno, de_aztec, de_train, de_cbble,
  cs_office, cs_italy, cs_assault, cs_militia and stops within ~2 units of the goal.
- The Linux build (`.so`) is compiled from the same sources and passes the same unit tests;
  this version has not been run on a live Linux server yet.
- Version 1.1 on a live server (de_dust2): walking around an obstacle placed on the path, a jump
  onto a 59-unit ledge, 4 routes without a single re-plan. Doors were not tested on a live server
  (they use the same grid-update mechanism as obstacles, which is covered by a unit test).
- Checked in a Windows client on cs_assault: running, climbing and descending 376 units, jumping and taking a detour.

## Limitations (short)

The module does not move players or bots. An entity does not open doors itself (it waits until one is opened, or goes around). Full list:
[docs/roadmap_deferred.md](docs/roadmap_deferred.md).

## License

Copyright © 2026 H0z0n.

GoldNav is licensed under the [GNU General Public License, version 3](LICENSE) (`GPL-3.0-only`).
Third-party components retain their respective licenses and copyright notices.
