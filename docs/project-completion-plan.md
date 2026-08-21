# openblack — Project Completion Plan

*Status assessment and roadmap, based on a subsystem-by-subsystem audit of the codebase at `d804e19`.*

## 1. What "complete" means

openblack is an open-source reimplementation of Black & White (2001) that uses the
original game's assets. The project is **complete** when a player can:

1. Launch into a main menu, start the campaign, and play the tutorial land (Land 1)
   driven by the original `challenge.chl` scripts.
2. Interact with the world through the divine hand: pick up, carry, and throw
   objects and villagers; cast miracles with gestures; gain and spend prayer power.
3. Watch a living village: villagers farm, fish, forest, build, worship, breed,
   eat, sleep, and die; towns track belief, food, and wood.
4. Raise a creature that moves, learns, and acts on its own.
5. Hear music, ambient sound, and voiceover; see animated meshes, particles, and
   the in-game HUD (influence rings, alignment, quest scrolls).
6. Save and load a game.

## 2. Current state by subsystem

| Subsystem | State | Evidence |
|---|---|---|
| File format parsers (`components/`) | **~95% done** | l3d, lnd, anm, glw, pack (.g3d/.sad), chl all parse with round-trip write support and CLI tools. Gap: morph (.cbn/.hbn) parses but is unused by the engine and has 35 unknown header fields; no save-game or video formats. |
| LHVM interpreter (`components/ScriptLibrary`) | **~90% done** | All 31 opcodes implemented; loads and schedules `challenge.chl` (CHL v7). Gaps: `LHVMFile::Write` is a no-op (`LHVMFile.cpp:282-292`), so saving VM state is broken; zero tests run non-empty bytecode. |
| Rendering (`src/3D`, `src/Graphics`) | **~70% done** | Terrain, water/reflection, sky day/night, instanced meshes, footprint decals, sprites, temple interior all render. Gaps: no animation playback (bind pose only, `Renderer.cpp:674`; shader has no blend weights), no particles, no shadows, no LOD selection, single hardcoded light. |
| Audio (`src/Audio`) | **~60% plumbing, ~0% integration** | OpenAL player, WAV/MPEG decoders, 3D emitters, and .sad bank loading all work. Exactly one in-game trigger exists (camera "woosh"); `PLAY_SOUND_EFFECT`/`START_MUSIC` script bindings are stubs. |
| Pathfinding (`src/ECS/.../PathfindingSystem.cpp`) | **~60% done** | Wall-hug/orbit steering port works for simple moves. Unfinished branches degrade to `AbandonMove` (circle-to-circle #865, `CircleSquareSweep` #864, broken exclusion list, first-not-closest obstacle scan). No footpath following. |
| LHScriptX feature scripts (`src/LHScriptX`) | **37% (39/106)** | World construction works (towns, abodes, trees, forests, streams, footpaths). Missing: villager/creature spawns via `CREATE_VILLAGER`, town spells, climate, influence. MapScriptCommands: 0/20 and not wired into the dispatcher. |
| CHLApi script natives (`src/CHLApi.cpp`) | **4% (20/463)** | 441 of 463 natives log "not implemented". Worse: 383 stubs don't pop their declared arguments, and the VM doesn't rebalance stacks for provided impls (`LHVM.cpp:849-880`), so running real challenge scripts silently corrupts task stacks (error callback is `nullptr` at `Game.cpp:797`). |
| Villager AI (`LivingActionSystem`) | **2% (4/255 states)** | Villagers spawn and wander randomly. Farming, fishing, forestry, building, worship, eating, sleeping, breeding: all `k_TodoEntry` stubs. `Villager::Task` enum has one value (`IDLE`); stats are set once and never mutated. |
| Towns / belief / influence | **Data only** | `Town.beliefs` is written by one script command and read by nothing. No `TownSystem::Update`, no economy (nothing consumes `Abode.foodAmount/woodAmount`), no influence rings. |
| Hand interaction | **Cursor only** | Hand snaps to the mouse raycast hit. No grab/carry/throw, no gestures, no miracles, no prayer power. No `Miracle` system exists at all. |
| Creature | **~0%** | `CreatureMind` is `{ uint8_t dummy; }`; the loader ignores its input file. A creature is a static mesh with no `LivingAction`, no physics, no AI. |
| Player / game state | **~0%** | `Player` component holds only a name. No alignment, mana, win/lose, objectives, opponent AI, or save/load (`QUICK_SAVE`/`QUICK_LOAD` actions declared, unhandled). |
| In-game UI | **0%** | Everything is ImGui debug tooling (9 debug windows). No main menu, HUD, spell UI, or quest scrolls. |
| Tests & CI | **Strong for what exists** | 7 CTest targets over synthetic mock game data; CI builds Linux/macOS/Windows (+clang), clang-tidy gate, valgrind memcheck, run-tests against real assets, screenshot job, cross-compile (Android/iOS/ARM/x86), packaging (Arch/Flatpak/AppImage/Snap). Untested: rendering output, audio, CHLApi, most ECS systems. |

**Bottom line:** openblack today is a high-quality asset viewer and engine
skeleton — formats, VM, renderer, and build/CI infrastructure are largely done —
but the *game* on top of it is roughly 5% implemented. The critical path to a
playable game runs through the CHLApi native layer and the villager/hand/creature
simulation, not through the engine.

## 3. Roadmap

Phases are ordered by dependency; within a phase, work items are parallelizable.
Each phase ends with a demonstrable milestone.

### Phase 0 — Script-runtime correctness (foundation, small but urgent)

Real challenge scripts cannot run correctly until the native-call ABI is honest.

- **Fix stack discipline in all 441 CHLApi stubs**: every stub must pop its
  declared `stackIn` arguments and push typed defaults for `stackOut`.
  Mechanical change; consider generating stub bodies from the binding table
  instead of hand-writing 463 of them.
  Alternatively (better): change `LHVM::Opcode05Sys` to always rebalance the
  stack from declared `stackIn`/`stackOut` after calling a provided impl, making
  under-popping impls harmless (`components/ScriptLibrary/src/LHVM.cpp:865-872`
  currently only does this when `impl == nullptr`).
- **Wire the LHVM error callback** (`Game.cpp:797` passes `nullptr`): log
  `ErrStackFull`/`ErrStackEmpty` and script exceptions to the scripting logger so
  failures stop being silent. Surface them in the LHVMViewer debug window.
- **Check `LoadBinary`'s return code** (`Game.cpp:800`) and report unsupported
  CHL versions instead of silently continuing.
- **Add LHVM tests with non-empty bytecode**: extend
  `test/mock/Scripts/Quests/gen_challenge.py` to emit scripts exercising loops,
  waits, exception handlers, native calls with args, and multi-task scheduling.
- Fix `DLL_GETTIME` (declared `0,1` but pushes nothing; also needed by scripts
  for timing).

**Milestone:** original `challenge.chl` runs for thousands of turns with zero
stack errors; unimplemented natives are logged with correct stack accounting.

### Phase 1 — Script API core + world liveliness

Implement the CHLApi families that the tutorial land calls constantly. Suggested
order (each unlocks visible behavior):

1. **Object model**: `CALL`/`CALL_NEAR`/`CALL_IN` (find object of type),
   `CREATE` for all `ObjectType`s (extend `CreateScriptObject`,
   `CHLApi.cpp:106-118`), `OBJECT_DELETE`, `MOVE_GAME_THING`, `SET_TARGET`,
   `THING_VALID` edge cases, `GET_PROPERTY`/`SET_PROPERTY`,
   `ATTACH_TO_GAME`/`DETACH_FROM_GAME`.
2. **Camera & cinematics control**: `SET_FOCUS`, `MOVE_CAMERA_*`, cinema-mode
   enter/exit (the camera model already supports scripted positioning).
3. **Text & dialogue**: `RUN_TEXT`, `GAME_DRAW_TEXT`, `GAME_PLAY_SAY_SOUND_EFFECT`
   — requires the string-table loader for the localized text resources and a
   minimal subtitle/dialogue ImGui overlay (placeholder for the real HUD).
4. **Audio bindings**: `PLAY_SOUND_EFFECT`, `START_MUSIC`, `STOP_MUSIC` — the
   AudioManager plumbing already exists; map script sound IDs to `.sad` groups
   (`src/Audio/Sound.h` already curates 164 IDs).
5. **Timers & flow**: script timer natives, `SET_SCRIPT_STATE`, reward creation
   stubs that at least spawn the reward object.
- In LHScriptX, implement `CREATE_VILLAGER`/`CREATE_TOWN_VILLAGER`/
  `CREATE_SPECIAL_TOWN_VILLAGER` (`FeatureScriptCommands.cpp:344-356`) so maps
  populate fully, and either wire `MapScriptCommands` into the `Script`
  dispatcher or delete the dead table and fold the needed commands
  (`SET_DATE`, `SET_TIME`, `LOAD_FEATURE_SCRIPT`, …) into the feature table.

**Milestone:** loading Land 1 with real assets plays the opening camera moves,
spawns scripted objects, shows narrative text with voiceover audio, and music
plays — even though villagers are still dumb.

### Phase 2 — Villager & town simulation

The largest single block of gameplay work. Drive it from the original's state
machine (255 `VillagerStates` already enumerated in `src/Enums.h:1047-1307`).

- **Core needs loop** first: `EAT_FOOD`, `SLEEPING_AT_HOME`, hunger/energy decay
  on the `Villager` component, death. This forces the town economy to exist:
  food stores consumed from `Abode`/`StoragePit`, `TownSystem::Update` created
  and registered in `Game::GameLogicLoop`.
- **Jobs**: farmer (plant/tend/harvest fields — `Field` component exists),
  fisherman, forester (tree chopping + wood to storage), builder (consume wood,
  raise abodes — `CreatePlannedAbode` ties in), breeder/housewife chain
  (`GIVING_BIRTH` etc.), shepherd once animals exist.
- **Worship**: worship-site state block, prayer-power generation feeding the
  player resource introduced in Phase 3.
- **Belief & influence**: implement `INFLUENCE_OBJECT`/`INFLUENCE_POSITION`/
  `GET_INFLUENCE`/`BELIEF_FOR_PLAYER`/`SET_PLAYER_BELIEF`; make impressive acts
  raise `Town.beliefs`; render influence rings (ties into Phase 5 UI).
- **Pathfinding hardening**, since villagers will now path constantly: finish the
  orbit branches (#864, #865), fix the exclusion list and closest-obstacle scan,
  add footpath following (`.fot` data is already loaded), and add water/bounds
  handling. Extend the recorded-walk test corpus (`test/mobile_wall_hug`,
  re-enable the two `DISABLED_footpath` tests).
- **Generalize `LivingActionSystem`** to non-villager livings (#476) to prepare
  for animals and the creature.

**Milestone:** on a real map, a town runs unattended for an in-game year:
villagers farm, fish, build, worship, breed, and die; food/wood stores rise and
fall; town belief responds to events.

### Phase 3 — Hand, miracles, and the player

- **Hand physics & carry**: give the hand a kinematic body; implement grab
  (raycast + pick), carry (spring or kinematic attach), drop, and throw with
  impulse. Give villagers, trees, and mobile objects rigid bodies (currently only
  features have them, `FeatureArchetype.cpp:58`). Replace transform-snapping with
  velocity-based motion (#480).
- **Player resources**: mana/prayer power on the `Player` entity
  (`GAME_SET_MANA`/`GET_MANA`), alignment (`GET_ALIGNMENT`/`SET_ALIGNMENT`)
  moved by player actions.
- **Miracle system**: new ECS system + components for spell instances; gesture
  recognition on hand movement traces (start with the classic stroke-matching
  approach); dispensers and town spells from LHScriptX; `SPELL_AT_POS`,
  `PLAYER_SPELL_CAST_TIME`, `GET_LAST_SPELL_CAST_POS` natives. Water, food,
  wood, fire, and heal miracles first — they exercise villagers, terrain, and
  the economy.
- **Input**: handle the declared-but-dead actions in `BindableActionMap`
  (leash, talk, villager names, zoom-to-hand, quick save/load hooks).
- `GET_HAND_STATE`/`GET_OBJECT_CLICKED` natives so scripts can react to the
  player.

**Milestone:** the player can pick up a villager, throw them, cast a water
miracle on a field, and watch alignment and mana respond; scripts observe and
react to hand actions (tutorial gating works).

### Phase 4 — Creature

Largest research-heavy chunk; can start in parallel with Phase 3 once Phase 2's
living-action generalization lands.

- **Wire morph data in**: `components/morph` (CBN/HBN) is parsed but unused —
  load creature/hand morph data, and reverse the remaining 35 unknown header
  fields as needed (community docs and the debug MeshViewer help here).
- **Creature body**: animated, physics-backed creature entity (needs Phase 5's
  skinning for visuals, but locomotion/state can precede it); growth/scale.
- **CreatureMind**: replace the dummy struct with needs (hunger, energy,
  bladder), desires, and an action-selection loop; leash behaviors; simple
  learning (reinforcement on player feedback — pet/slap) before attempting the
  full original decision-tree learning model.
- Creature script natives (`CREATURE_*` family, ~40 stubs in `CHLApi.cpp`) and
  `CREATE_CREATURE` in LHScriptX.

**Milestone:** the tutorial creature-selection sequence works; the creature
wanders, eats, responds to leash and pet/slap, and grows.

### Phase 5 — Presentation: animation, UI, particles, audio depth

- **Skeletal animation playback**: upgrade `vs_object.sc` to weighted skinning
  (vertex blend weights from L3D), drive `L3DAnim::GetBoneMatrices(time)` from
  an animation state on `Mesh`/new `AnimationState` component
  (`Renderer.cpp:670-675` TODO), pick animations from `LivingAction` states.
  Finish the unknown `.anm` header fields (#471).
- **In-game UI**: main menu, load/save screens, HUD (alignment meter, mana,
  influence rings, quest scrolls, creature status), gesture trails. Decide the
  UI stack early (custom bgfx-drawn UI vs. RmlUi vs. staying on ImGui with a
  game skin) — this gates everything player-facing.
- **Particles**: minimal particle system for miracles, fires, worship sites
  (bgfx instanced quads is enough).
- **Audio depth**: ambient soundscapes, positional emitters on villagers/
  buildings (`AudioEmitter` component exists), music state machine
  (danger/peace), full `SoundId` coverage.
- **Rendering polish**: LOD selection (`Renderer.cpp:686`), shadows (single
  cascade is fine), real point lights from `.glw` glows, day/night lighting
  beyond the sky texture blend.

**Milestone:** villagers and the creature animate; the game is playable without
any ImGui window open.

### Phase 6 — Persistence, structure, and completion

- **Save/load**: implement `LHVMFile::Write` (static CHL + runtime status;
  `RestoreState` already exists), serialize ECS world state (a versioned custom
  format is fine; `GameThingSerializer` shows the original's shapes), hook
  `QUICK_SAVE`/`QUICK_LOAD`.
- **Win/lose & campaign flow**: objectives, land completion, transitioning
  between lands (`LOAD_MAP` native is empty), reward system
  (`CREATE_REWARD*`).
- **Opponent gods**: script-driven behavior first (much of the original
  opponent behavior lives in challenge scripts — verify how much falls out of
  CHLApi completeness before writing bespoke AI).
- **Cinematics**: cinema mode (letterboxing, input lock, scripted cameras) —
  most of it is CHLApi camera natives from Phase 1 plus UI chrome.
- **Long-tail CHLApi burn-down**: after Phases 1–5, remaining stubs should be
  in the low hundreds; triage against what the shipped scripts actually call
  (instrument the "not implemented" log against a full campaign script sweep to
  build the priority list — the logging is already in place).

**Milestone:** Land 1 completable start-to-finish and progression to Land 2, with
save/load.

## 4. Cross-cutting workstreams (all phases)

- **Script-driven priority discovery**: run the original `challenge.chl` under
  the (Phase 0-fixed) VM and tally which natives the scripts actually invoke.
  Implement in call-frequency order rather than table order. The
  "not implemented" logs make this nearly free.
- **Testing**: every phase adds mock-data-driven tests (the
  `generate_mock_game_data` infrastructure is excellent — extend it: scripted
  villager scenarios, hand-interaction replays like the existing camera
  scenario replays, LHVM bytecode suites). Keep valgrind and clang-tidy gates
  green.
- **Upstream hygiene**: this fork is currently identical to
  `openblack/openblack` master. Gameplay systems are actively moving upstream
  (e.g. villager wandering landed in #862; issue numbers #475, #476, #480,
  #500, #864, #865 are upstream-tracked). Sync regularly and consider
  contributing phases upstream rather than diverging — the reverse-engineering
  knowledge in that community (and the private real-asset CI) is a major asset.
- **Reverse-engineering debt**: morph header unknowns, `.anm` header unknowns
  (#471), `InfoConstants` coverage, original state-machine semantics for the
  255 villager states. Budget explicit RE time per phase; document findings in
  the repo as you go.

## 5. Suggested sequencing summary

| Phase | Depends on | Rough scale |
|---|---|---|
| 0. Script-runtime correctness | — | days–weeks |
| 1. Script API core | 0 | weeks |
| 2. Villager & town sim | 1 (partial) | months (largest) |
| 3. Hand & miracles | 1 | months |
| 4. Creature | 2 | months (most RE risk) |
| 5. Animation, UI, particles, audio | 1 (UI/audio), 2 (anim states) | months |
| 6. Persistence & campaign | 1–5 | weeks–months |

Phases 2, 3, and 5 can proceed largely in parallel once Phase 1 stabilizes the
script surface. The single highest-leverage first step is Phase 0: it is small,
mechanical, unblocks accurate telemetry on what the real scripts need, and turns
the existing "not implemented" noise into a data-driven backlog.
