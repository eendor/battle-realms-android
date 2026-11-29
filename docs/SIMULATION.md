# Skirmish simulation

`engine/sim.cpp`, `engine/nav.cpp`, `engine/catalog.cpp` and `engine/ai.cpp` implement the native Skirmish rules. The world advances at a fixed 20 Hz (`sim::TickHz`), separately from rendering. Commands from touch input, mouse and keyboard, and the AI all go through `World::issue`. Entity iteration order is stable and the only randomness is a seeded xorshift, so a given setup and command stream always replays the same way on the same build.

## Verified sources

Event feedback is non-authoritative and must not crash a running simulation. `engine/event_feedback.hpp` validates record indices (including dead subjects), catalog IDs, viewer/player indices and fog/terrain access before Android dispatch. Invalid feedback is discarded with an `event_bounds` diagnostic containing the event type/entity/value/player/viewer and reason. Valid training, combat and corpse effects retain their normal behavior. `World::visible/explored` reject invalid viewers and cells, `Map::tryFloor` rejects incomplete terrain and nonfinite samples, and audio uses checked catalog/decoder/cursor access; the mixer does not index empty looping clips. The native `event_feedback_bounds_ok` regression exercises these cases.

| Rule | Source |
| --- | --- |
| Unit health, stamina (`MaxFatigue`, `FatigueRecovery`, `StaminaWhenRunning`), LOS, `LOSForestMult`, armor (`AM*`), terrain speed multipliers, hill multipliers, train costs, `DeathYinYangAwarded`, Battle Gear lists | Data_Units |
| Weapon damage, `Recovery`, `MinRange`/`MaxRange`, class, damage class, `SiegeMult`, `AreaOfEffect`, `FirePointDamage`, `HeightDifferential` with `UpMultiplier`/`DownMultiplier` (high ground) | Data_Weapons |
| Projectile speed, gravity and homing | Data_Projectiles via `AssociatedProjectile` |
| Building health, LOS, costs, `BuildTime`, training slots, rate and time, fire thresholds, AI priorities | Data_Buildings, Data_BuildingTechTree |
| Starting resources, storage caps per hut and Town Square, carry capacity (×1000 milli-units, routine 0x5E9C62), population caps, peasant schedule (routine 0x580253) | Data_Clans, docs/re/ECONOMY.md |
| Starting towns and armies | Data_StartingTowns, Data_StartingArmies (size index 0 large, 1 medium, 2 small) |
| Battle Gear cost, time, ability, and the building where it is acquired | Data_BattleGear and Enum_BattleGearAcquisitionType, matched to Enum_BuildingType symbols |
| Ability usage, toggle, stamina cost and drain, charges, `SetWeapon`, invulnerability, immobility, healing, direct damage | Data_Abilities |
| Zen Masters: Keep slots with `UnitIn = -1`, rice, water and `YinYangTrainCost` points | Data_Buildings, Data_Units |
| Yin/Yang score: `DamageToYinYangRatio`, `ReceivedDamageYYMultiplier`, `YinYangScoreToPointMin`/`Max`, `MaximumYinYangPoints` | Data_WorldVariables |
| Walk and run speed: root (Pelvis) forward travel over one `*_Walk_00`/`*_Run_00` loop. For example, Dragon Peasant walks 2.398 units in 1.033 s (2.32 u/s) and runs 4.487 in 0.767 s (5.85 u/s). | LSK skeletons |
| Unit radius and building footprint: horizontal bounds of the resolved LMS mesh | LMD → LMS |
| Terrain composition per tile (dirt, forest, grass, mud, rice, rock, snow) | TTS material letter and kind |
| Rice placements (`OBJECT_STATIC_RICEWILD`) | Level object section, docs/LEVELS.md |

## Provisional rules

These rules are marked in code. The workbook or the decompiled code does not yet define them. Each stays here until a focused reverse-engineering check replaces it.

* **Harvest yield:** each work swing yields 1000 milli-units (one rice or water), with a one-second swing. Routine 0x5CE07D adds `(plant[+0x90] × 1000) >> 16` milli-rice per gather, so the plant field is 16.16 fixed point. Its initializer is not yet traced.
* Wild rice regrows without limit and one peasant works each plant. A rice field adds four plant slots.
* Drop-off at Peasant Huts and Town Squares. Water comes from completed Wells or any walkable cell next to water deeper than `Grid::wadeDepth`.
* Construction adds `1/BuildTime` progress per builder per second. Repair restores `MaxHealth × BuildingRepairMult / BuildTime` per second.
* Health regenerates at `HealthRecoveryRate` per second up to `MaxHealthRecovery × MaxHealth`, after five seconds without damage.
* Exhausted units (stamina 0) cannot run until stamina is back to 25 percent.
* High-ground bonus applies when the attacker is more than the weapon's `HeightDifferential` above the target (`DownMultiplier`), and the uphill penalty in the reverse case (`UpMultiplier`).
* The Yin/Yang threshold for the next point interpolates linearly from Min to Max across `MaximumYinYangPoints`.
* Fire level rises by `FirePointDamage/100 × Flammability` per hit and burns `fire × MaxFireDamagePerSec`. It decays below `FireExtinguishPoint` and grows above `FireConsumePoint`. `MilliwaterPerFireUnit` milliwater lowers it by 0.01.
* Forest concealment: an enemy in a forest tile is visible only within `LOS × LOSForestMult` of a friendly unit, or for two seconds after it is hit. Units entering a forest raise a Birds event that briefly reveals the area to every player.
* Navigation uses one-unit cells. Cells are blocked by water deeper than 0.45 units, a rise steeper than 1.1 per unit, map edges and building footprints.
* Magic objects have provisional persistent zone behavior (periodic damage, slow, burning or reveal). Individual object and ability semantics are not fully implemented.
* Lotus and Wolf battle gear acquired through non-building rules (for example `LOTUS_EAT_PEASANT`) has no acquisition building and cannot be bought yet.

## Melee against buildings

Range to a building is measured from the unit's edge to the building's footprint edge.

Blocked navigation cells round the footprint out to whole 1 u cells, so the nearest standing point can be up to one cell beyond the edge. Melee weapons therefore get 1.25 cells of slack against buildings, and melee units walk all the way to the approach point. This is provisional.

Before this rule, units stopped `reach × 0.8 + 0.6` short of a point already 0.8 u outside the footprint. Short-reach units (the Swordsman and Samurai, `MaxRange` 0.5) then stood beside the building without ever swinging.

`check_match <game> melee` orders a Swordsman onto an enemy Peasant Hut. It requires the Swordsman to walk in, swing and destroy the hut: 650 hp in 165 s with 165 swings. The same test fails on the old rule ("never swung").

## Pack 1: generic combat and order extensions

* Facing: calculate the horizontal direction from the target toward the attacker. Front attacks use the existing multiplier, side attacks (45–135 degrees from facing) multiply damage by 1.15, and rear attacks multiply it by 1.30. A successfully struck unit turns toward the attacker. Buildings do not receive directional bonuses.
* A weapon with a positive `AreaOfEffect` hits each hostile unit or building inside the impact radius using its own armor and height multiplier and linear falloff from 100% to 50% at the boundary. Both immediate and projectile impacts use this path. The unit impulse travels outward in small collision-checked steps up to 2.5 world units, with a stagger of up to 0.45 seconds, each scaled by falloff. Projectile directional damage uses the launch position. The renderer draws an expanding impact ring; displaced units visibly stagger.
* Patrol captures the starting location and a separate formation destination, repeatedly alternates the two, acquires visible enemies in local sight, and resumes the original route after combat. The durable order point is independent from the navigation goal. Guard records a separate post and returns after its target leaves the leash (`max(4, 1.5 × LOS)`); Stand Ground never pursues an out-of-range target. Selected patrol or guard units display waypoint or post markers.
* Building stages: construction until complete; idle above half health; damaged at or below half health; destruction for at least 1.25 seconds after death (extended for longer loaded clips); then ruins for 8 seconds before visual removal. Death immediately disables collision and functionality. The renderer samples descriptor-referenced rigid building skeleton clips, with normalized progress for construction, a clamped one-shot collapse and retained ruin pose. Rigid rotation keys are composed with rest orientation, and the animated `bone_model_position` translation is removed from all attachments (median fixed repair/ground-tag offset when the marker is absent). Foundation, stakes and posts are visible immediately; later pieces retain their sampled motion. The visual ring encloses the actual swept scaffolding envelope, without enlarging the simulation's collision footprint. Damage textures and masks are used when loaded. Many installed state clips are short (0.1 s, or a static ruin pose); the staged construction piece reveal is provisional rather than a decoded event script. A missing destruction clip uses a scorched footprint. Fire at intensity 0.65 or above spreads to live structures within 1.5 units of their footprint, increasing intensity by `0.20 × sourceFire × Flammability` per second; burning ruins decay by 0.12 per second. These values are provisional engine tuning, not reverse-engineered original formulas.
* `check_features` uses a flat test arena and synthetic units/weapons/buildings to prove directional HP deltas, defender turning, proximity-based splash and displacement, patrol cycling and combat resumption, guard return versus Stand Ground, fire damage and spread, and collapse/ruins expiry. The phone gate exercises the actual Patrol HUD command.
* The immersive Android HUD receives physical display-cutout insets from the Activity and adds tight viewport-relative edge padding. Hidden system-bar and gesture insets do not reserve battlefield space. Command cells reserve their caption and cost space, group portraits are placed beneath the card header, and the command drawer anchors above the active grid. The device audit sets the HUD to 100% through Setup and checks the live viewport and button rectangles for overlap and cutout containment, as well as capturing actual screenshots.

## Pack 2: ability runtime checkpoint (incomplete)

* All up-front rice, water, point and stamina requirements, charge balance and summon limits are checked before costs are deducted. Limited charges belong to the individual ability and cannot be refreshed by switching selections. Commands reacquire casters by entity ID after spawning.
* Area effects now apply statuses to eligible targets rather than automatically to the source. Damage over time uses a timed status instead of an immediate hit. Healing over time distributes the configured health percentage over the configured duration. Cleansing removes damage over time, movement/attack/LOS penalties, stun/disarm and harmful armor modifiers while preserving beneficial effects.
* Dead, non-hidden units leave a simulation corpse for a provisional 30 seconds. An independently authored ability with `ConsumeCorpse` and `CreateUnit` consumes one nearby corpse and creates a living unit owned by the caster (with the existing ownership and population limits). Invalid casts do not spend resources. Corpse lifetime and charge balances contribute to the lockstep state hash; rendering uses the simulation corpse lifetime, and healing, cleansing, poison and corpse consumption have differentiated feedback.
* `CleanseHarmfulEffects` and `ConsumeCorpse` are optional generic ruleset extension columns; the installed workbook does not supply them. The synthetic arena tests explicitly configure and execute these capabilities. This is an engine foundation, not verification of every installed ability: original ability-specific triggers, innate interactions, building summons, resource transfer and damage links remain open. The existing workbook still supplies the normal ability costs and durations; no proprietary content is bundled by these changes.
* The first failing-first run reported six failures (costs, target effect, periodic damage, self targeting, charges and summon limit). A second failing-first run reported four failures (cleanse, healing over time, corpse prerequisite and lifetime). The expanded native test then passed, along with the complete host suite.

## Work animations and attachments

* Build and Repair orient the worker toward the target center when progress or health increases. A work animation is chosen from the actual simulation order and resource state: Build, RiceHarv, RiceWalk/RiceIdle, WatWalk/WatIdle, WatNat/WatWell, WatPour and WatThrow. Stopped work no longer retains the working pose; loaded transport clips remove root travel so the simulation remains authoritative.
* `Model::workProps` selects rice and water attachments and suppresses conflicting cargo during work, including initially hidden Serpent and Lotus descriptor records. Dragon, Serpent and Lotus have separate sickle attachments; Wolf does not. None of the four Peasant descriptors references a hammer or build-tool attachment. A descriptor-provided tool can be enabled during Build, but no unrelated mesh is substituted. `tools/peasant_model_audit.py` prints the installed skeleton clip names and descriptor attachment references without altering the archives.
* `check_features` loads all four Peasant models, samples ten work/carry clips for each, checks the visible rice and bucket parts in mutually exclusive work poses and verifies that construction progress, repair HP and cargo-driven movement actually change. The asset inventory is local; no model data is shipped.

## Camera, interface and combat presentation

* Camera panning intersects the actual terrain, keeps the touched point at its new screen position and preserves the pinch midpoint under zoom and optional twist. The Options and Pause menus persist Invert Pan. Default yaw is zero, with world +X screen-right and +Y screen-up. The CPU projection, terrain ray and GLES projection use the same forward sign; the north-up minimap shares its drawn content inset and inverse transform with touch input, setting the ground look-at position (including terrain height). A stationary long press issues Move, a drag moves the camera. The viewport is computed at the focus plane, upright at default yaw and rotated with deliberate camera twist.
* Training call-in chooses the closest idle unit compatible with the selected output, and checks the actual rice/water costs before issuing Enter. The HUD draws eligible-building markers, output portraits and costs, active training progress and queued unit portraits/count.
* Individual hit events include actual health damage and direction, including splash victims. Organic hits produce directional particles; organic corpses render a fading ground decal for their simulation lifetime. A local decal texture is loaded from the user's external archives when available. This does not certify all authored particle effects or original timing.
* Ground outlines stream a 64-segment annulus with both radial edges sampled at terrain height plus 0.10 world units; the outline pass uses negative polygon offset (-2, -2). Filled particles retain their own altitude. Completed living buildings at or below half health emit damage smoke independent of the fire simulation, with denser smoke and sparks at or below one-quarter health. Positive building damage produces a damped 0.28-second visual shake and short-lived directional debris; none of these presentation effects alters authoritative positions or HP. Synthetic sloped-terrain and damage-threshold assertions in `check_features` verify the ring, smoke classification and shake decay.
* Audio warnings are owned by the audio subsystem, not borrowed from a constructor-local vector. Missing or undecodable clips can be diagnosed safely during later events, with duplicate diagnostics suppressed. The physical-device match regression passed after this lifetime correction.

## Pathfinding and movement

A* runs on 8-connected cells with octile cost, no corner cutting and a node budget. When the goal is unreachable it returns the path to the closest node found. Paths are string-pulled using an exact Amanatides-Woo cell traversal. Units replan every two seconds and when blocked. They slide along an axis around grazed corners. A unit that stays stuck for about four seconds abandons the move. Formation slots fan group moves out on a square grid. Soft separation pushes overlapping units apart, except units that are harvesting or building. This prevents stacking and deadlock.

## Skirmish AI

`parseProfile` reads `[AIPlayerSettings]` from AIProfiles/*.ini. Attention span sets how often the AI replans (1–3 s). Intelligence sets the peasant reserve. Aggressiveness sets the size of the first attack wave, and each later wave adds two units. Battle_Gear_Usage and Hero_Usage set the chance of buying gear, toggling it in combat and summoning Zen Masters. Buildings are ordered by `AIMustHaveFirstPass` and then `AIBuildingPriority`. The number of huts grows with population. Rice fields are built when idle workers have no free plant. The AI fills training buildings before it adds more of them. It advances existing warriors to tier 2 before converting peasants. It defends when enemies come within 22 units of a building. It attacks the nearest known enemy building, then sweeps the remaining units.

## Verification

From `android_port/` build the host target with Ninja and run `check_match <game-dir> scenario` and `check_match <game-dir> match [seconds] [map] [clanA] [clanB] [seed]`. The scenario checks peasant spawning, rice and water deposits, Dojo and Target Range construction, a tier 1 Spearman and tier 2 Dragon Warrior, stamina drain and recovery, the high-ground multipliers (×1.25 and ×0.75 for the Dragon Warrior's sword), Fire Arrows bought at the Fireworks Factory and fired, Otomo summoned with a Yin/Yang point, and victory over the enemy. A match fails if it softlocks (no health change in ten minutes), has no winner, grows entities or projectiles past their limits, or the AI never builds or trains.
