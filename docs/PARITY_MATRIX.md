# Static engine gap matrix — Pack 4

## Campaign and workbook verification (2026-12-02)

| Area | Verified against installed data | Limit |
| --- | --- | --- |
| Story | 4 Tutorials, 12 Dragon, 8 Serpent, 11 Wolf; actual single-player maps, authored cast/landmarks, 81 stages. All 35 openings, replay and leader defeat exercised on host. Actual Tutorial 1 recruitment and both Goal 0 outcomes/unlocks tested. Dragon 1A launched, suspended and resumed from the Android menu. | Independent chapter choreography. The host gate does not play every stage of all 35 chapters to victory. |
| Dialogue | 50 actor-cue references bind to LTE text. 36 have exact English voice members across the chapter set; 13 tutorial cues and one Wolf cue are subtitle-only in these archives. Wolf goals use the expansion table; Goal 0/1/1000 use the Kenji table. | Counts refer to references in the definitions, not every line in the game's dialogue collection. |
| Effects | Runtime world-art index includes `Models.H2O` and `Interface.H2O` alongside Effects and Textures. `check_features` reports 575 resolved descriptors, 561 animated layers, **70 diagnostics**, down from 137. | 53 missing LFX descriptors, 2 missing UVA records, 7 missing texture references, 8 resulting empty-layer descriptors. The 62 missing references have 58 distinct basenames; none occurred in the 39,145-member index of all 25 installed archives. |
| HUD and meshes | `check_models`: 0 model warnings; 1,002 building samples passed. 97 multiplayer maps contain 97 distinct prop meshes and 50 effect/creature kinds, with 0 unresolved prop kinds. Dragon 1A recovered 147 GPU model batches with valid mesh buffers and textures. | The Lotus/Wolf rice buttons have UVA records but their named `Lotus_Buttons_02.tga` / `Wolf_Buttons_02.tga` atlases are absent. `Lotus_Button_Absorption.uva` is absent. The Alchemist building has a skeleton but no `D_ALCHEMIST.lwt` (bind pose); `Channeler_Raven.lmd` still uses the documented substitute. |
| GLES and audio | Real Android surface teardown and invalidated EGL context on `RTS_35_local`: SDL emitted `SDL_RENDER_DEVICE_RESET`, re-uploaded terrain, fog, model and HUD resources, and continued mixing. | Verified on the x86_64 AVD. The signed ARM64 build was verified separately. |

### Gameplay table audit

Counts below are installed data rows, not claims that every column has independently verified semantics.

| Table | Rows | Runtime evidence and remaining limits |
| --- | ---: | --- |
| `Data_Units` | 155 | Initial health percentage and initial fatigue are distinct from caps; recovery starts at the spawned value. Primary/secondary weapon IDs scope techniques independently of melee/missile dispatch. Not every animation or mounted stat has an original-formula comparison. |
| `Data_Buildings` | 111 | Placement, footprint, construction, fire, garrison/dock, production and repair execute in the simulation. Chapter placements can include neutral and third-clan structures. Original scripted per-building behavior is not implied. |
| `Data_Weapons` | 194 | Damage class, cooldown, range, splash, fire and siege are used on actual strikes; projectile launch captures the modified weapon. Poison damage/time produce timed damage. Height and falloff use the documented engine formulas. |
| `Data_Abilities` | 234 | Cast checks, stamina spending, status effects, projectiles, summons and magic payloads have behavioral coverage. All 234 installed `Delay` values are zero; this does not validate nonzero-delay timing or every bespoke ability. |
| `Data_Techniques` | 82 | 72 have research buildings; 71 of those declare at least one effect. Four independent effect/parameter slots, unit/clan eligibility, actual weapon slots, ability and training filters replace icon-derived bonuses. Row 81 declares no effect and receives no invented weapon bonus. |
| `Data_Clans` | 6 | Starting resources, caps, carrying and the peasant spawn schedule are exercised across the four playable clans; the other rows are not counted as playable clans. |
| `Data_WorldVariables` | 1 | `BuildingRepairMult=2.5` is already applied in live repair. Score thresholds and point limits feed the simulation. The presence of a world setting is not a behavioral test of that setting. |

Related tables: the 22 `Data_Spells` rows include the Dragon, Lotus and Serpent heal ranges and stamina costs; the 131 projectile rows retain 104 model, 7 material, 11 effect and 9 streak presentation paths. Avoidance probabilities, raven recovery cadence and bespoke mount/gear interactions have not been matched to the original executable. Weapon slots or effects without a corresponding active attack are not evidence of a visible change.

The force-unseat protection on Stirrups has no nonfatal forced-dismount path to modify in the current simulation. Mounted gear casts and a separate Channeler raven attack also remain incomplete. The Archer regression verifies weapon-slot selection on an actual attack; it does not establish behavioral parity for all 72 research rows.

## Historical Pack 4 baseline

Baseline: `97a2d971618fbd514376c3a41634370cfceceac4`. This is an independent engine compatibility/gap audit, not a recovered specification of the commercial executable. No PC game execution or live capture harness is used. Existing local databases (three I64 files under ignored `docs/re/`) and 67 script DLLs were inventoried by file metadata; IDA Professional 9.5 is installed. Do not publish databases, disassembly, binary extracts, raw decompilation, or original assets. The executable's proprietary implementation, exact original formulas and script VM are not reproduced here.

| Area | Current engine/source evidence | Independent implementation target / gap |
| --- | --- | --- |
| Combat | `engine/sim.cpp`: `multiplier` combines loaded damage-class armor, height and status/technique multipliers; directional bonuses and linear splash falloff; `attack`, `impact`, `damage` and `applyAbility` dispatch real state changes. | Preserve verified behavior; add a distance-earned mounted charge and bounded trample. Do not assert original executable formulas. |
| Crops | `RiceNode`, `findRice`, `think` (Gather/Deliver/WaterRice): reservation and watered harvest bonus, but no stock or growth. Cultivated nodes are removed by vector erase when the field dies, invalidating outstanding indices. | Bounded milli-unit stock, tick-based regrowth curve, watered acceleration and harvest conservation, depletion-aware reassignment and stable indices. Draw depleted/growing crops from state. |
| Mounts | `TameHorse`, `MountHorse`, `Dismount`, `thinkWildlife`: fleeing/wandering, instant storage, fixed mount HP, speed multiplier. | Real escort to friendly storage, owner and capacity validation, preserve mount health, charge/impulse/trample and explicit feedback. |
| AI | `engine/ai.cpp`: profile loader uses existing INI weights; construction excludes towers; gear & hero actions exist; no dedicated horse/tower/technique planner. | Use profile weights and deterministic difficulty-aware planning, respect affordability, visible resources and unit availability. Map goal compatibility is limited to data that has a validated schema (no original mission script execution). |
| Effects | `engine/interface.cpp`, `renderer.cpp`, `game.cpp`: 508 descriptors with usable sprite layers; 506 animated layers, 137 missing/unsupported diagnostics (Pack 3). | Keep actual local texture/frame playback; improve supported generic emitter motion, rate and curves with independently authored, validated parameters. Unknown original fields/atlases remain unresolved rather than guessed. |
| Workbook | `engine/rules.cpp`, `catalog.cpp`: rows retained and selected typed fields used by simulation, audio and rendering. Many columns not explicitly consumed; techniques currently include original engine provisional bonuses. | Add only data with tested execution and clear units. Full column/semantic coverage remains unverified; raw row presence is not gameplay coverage. |
| Audio | `engine/sound.cpp`, `app/src/main/cpp/audio.cpp`: table-resolved speech/SFX, music and dialogue WAV decoding; long tracks currently fully decoded. | Incremental bounded-buffer playback for supported archive WAV streams; preserve clip mixing, empty/malformed guards and fallback diagnostics. |
| Mission runtime | `engine/campaign.cpp`: existing campaign metadata/objective shell; 67 local DLLs found. | Pack 5 will be a generic independent trigger runtime. No recovered mission bytecode, proprietary opcode tables or authored original mission scripts are inferred or implemented. |

The static IDA loader metadata inventory completed for all 68 binaries (the executable and 67 DLLs), without running them or exporting proprietary code. Temporary analysis copies and logs remained in ignored `generated/pack4-static/`. The audio header inventory found 12 archives with 12,767 WAV members: 9,682 direct mono and 42 direct stereo 44.1 kHz Microsoft ADPCM members, and 3,043 compressed archive members. Compressed members need expansion of their encoded WAV bytes; their PCM can still be decoded incrementally. The inventory does not prove every file can be played.

Pack 4 implementation adds renewable crop stock with stable node IDs, escorted and health-preserving mounts, distance-based charge and trample, difficulty/profile-based AI tactics and independently authored map waypoints, bounded PCM streaming, and a generic rate/lifetime/motion/opacity/size emitter model. The installed LFX numerical schema, original LTE goals and script VM opcodes, and full workbook-column semantics remain unverified/unimplemented. No reduction in the 137 unsupported/missing effect diagnostics is claimed. The acceptance tests are the engine behavioral assertions, asset decoder regressions and Android device gate. This matrix deliberately distinguishes facts from independent design defaults and unresolved compatibility gaps.

## Pack 5 — independent mission runtime

Baseline `5625ccff092ec50e4ba9fdec373e622a12ccd79b`. This increment does not infer any proprietary DLL trigger tables, opcodes or story scripts. Legacy metadata readers remain read-only; the active menu uses the independent definitions in `app/src/main/assets/missions/operations.mission`.

| Independent requirement | Implementation and evidence | Remaining scope |
| --- | --- | --- |
| Conditions and scheduling | `MissionRuntime::condition/update`: fixed-tick ordered AND conditions, timer/interval, region edges, alive/dead unit/building counts, resources, flags and counters. Native synthetic fixture checks declaration-order dependencies and restored timer/occupancy state. | No recovered original VM or opcode compatibility. |
| Simulation actions | `MissionRuntime::action`, `World::missionFog/finishCampaign/transferMissionEntity`: real spawns, group orders, faction transfer, region visibility, objective state and victory/defeat. Native assertions check actual world state and both original operations. | No original authored story levels or game-specific quest reproduction. |
| Presentation | `Game::missionCues/drawHud/drawOverlay` and `Menu::drawCampaign`: objective status and collapse, subtitle queue/skip, terrain focus/markers, scripted music and optional streamed local dialogue. | Packaged dialogue is text-only; archive-linked spoken cues are supported but not proof of complete original dialogue coverage. |
| Persistence | `MissionRuntime::save/restore`, `encodeMissionSave/decodeMissionSave/replayMission`, private atomic file APIs and menu unlocks. Tests verify identical saved state/hash, continuation, malformed input and damaged replay rejection. | Version 1 bounded replay saves use the same mission, data and engine version; no original save compatibility. |

The Pack 4 independent LFX/AI/workbook limitations above remain unchanged. The 137 unsupported/missing effect diagnostics are still present; Pack 5 does not claim strict workbook/campaign parity.

Verification: all native and Python host gates, the signed ARM64 build, the focused mission device gate (exact saved hash and scripted victory/unlock), and the full phone skirmish gate passed on `192.168.1.114:41017`. See `docs/PROGRESS.md` for the measured results and local evidence paths.

## Pack 6 — mobile usability and runtime hardening

Baseline `9159d48`. The effect loader now normalizes mixed case, directory separators, repeated separators and current-directory segments, refuses traversal, uses a descriptor-relative atlas path and permits a unique cross-archive basename fallback. Direct UVA effect references are accepted. Ambiguous basename matches are not guessed.

| Diagnostic group | Count | Installed-resource audit |
| --- | ---: | --- |
| Missing LFX descriptor | 120 | Exact basename absent from Effects/Effects.H2O and Textures/Textures.H2O. |
| Missing UVA record | 2 | Exact basename absent. |
| Missing UVA texture | 7 | Exact basename absent; repeated texture references counted per sprite. |
| No decodable sprite layers | 8 | Descriptor present, but referenced layer resources unavailable. |
| Total | 137 | 129 missing references (125 unique basenames), none present by basename across the 979 indexed members of both local archives. |

Source: `check_features` diagnostic list and read-only local archive index comparison. The 508 resolved descriptors and 506 animated layers still pass. The original binary emitter numerical channels remain unknown; the generic independently authored motion/curve sampler is not asserted to decode those channels. No original atlas, particle descriptor, or decompilation is added to the repository.

Audio: bounded incremental PCM playback for local 44.1 kHz supported WAVs, with separate master, SFX, music and dialogue gains and cumulative mixed-sample/underrun/error counters. Unknown encodings retain the guarded fallback; not all archive clips have been individually auditioned. Lifecycle hardening and save/replay are independent engine functions, not original game's save compatibility.

## Systematic runtime bug audit

| Area | Corrected behavior and evidence | Remaining limits |
| --- | --- | --- |
| Projectile rendering | Catalog model bindings from Data_Projectiles/Data_Models; 103 present local models; tangent-aligned mesh and additive streaks, measured release/target height; native cache, arc, alignment and height regressions. | Two unresolved external model references (one missing descriptor, one invalid model row); oriented fallback. Authored weapon sockets/release keyframes and bespoke pure-effect art are not exhaustively decoded. |
| Animation | One-shot attack clamp and native failing-first clip restart regression; 662 loaded authored unit clips sampled at 2,648 poses, finite/deforming geometry and valid attachment ranges; lifecycle and worker checks. | Sampling checks geometry, not every possible attachment/transition visually; no assertion of all original animation events. |
| Movement and economy | Finite commands and placement, valid nav bounds, actual arrival versus partial routes, reachable water and drop-off retries, height refresh; synthetic dry-map, barrier and slope regressions. | Stress samples multiple configurations, not every conceivable terrain bottleneck. |
| Combat and determinism | Reject attacks against newly allied entities, include active projectile state in lockstep hash, checked damage notifications; transfer/hash regressions; twin-world 4P/8P stress and 12 seeded matches. | Same-engine replay required; prior hash format may reject older saves. Full workbook semantics still unverified. |
| Audio and UI | Stereo-linked limiter, archive-qualified bounded clip cache, dialogue ducking and checked feedback; native settings, group, rally, alert, replay, and mixing regressions. Live foreground/suspend and stream counters are verified separately. | No full acoustic audition or forced GLES context-loss test. |

The 137 external effect diagnostics and three missing HUD art references are not silently treated as supported. The independent engine uses available local data and explicit guarded fallbacks; the original binary emitter channels and proprietary mission VM remain outside this audit.

Release follow-up: corrected the alert chip's painted geometry to match its touch target, with a failing-first native regression; control-group badge geometry is unchanged. The installed projectile rows explicitly designate model art for arrow, ballista and crossbow projectiles; the cannonball row uses a different art type, not a model binding. Only declared and present local model references are interpreted as meshes; other art types retain a directional fallback rather than inventing model mappings.

Physical-phone projectile evidence on the final APK: type 4 arrow model ascent/descent pitch +0.214/-0.008 with nonzero launch/target height, and type 22 crossbow model in return fire. Consecutive frames and an inspected full-size in-flight capture are in ignored `generated/pack6-publish-arrow/`; separate full-match and combat gates also recorded model and effect-only directional flight. See PROGRESS for exact results and limits.

## Menu and projectile polish

The installed menu-specific UVA records have one frame each. The independent animation layer uses the local generic effect atlas cells (4 glow, 5 spark, 15 flame) with a bounded presentation clock, original fade and press easing, subtle ember drift, and the existing checked Audio mixer. The exact original menu choreography and binary animation mode semantics are not inferred. Actual physical Title, Setup, Campaign, LAN and Options screenshots and frame-rate/cue telemetry passed the menu gate; see PROGRESS.

Projectile bindings now include the Data_Materials table and the optional declared UVA name. The native 131-row audit reports 104 model, 7 material, 11 usable effect and 9 oriented streak paths. Missing model type 17 uses a logged installed alternate descriptor from model row 330 rather than claiming the absent original model. Type 27 has ArtID=-1, no declared model, and is an intentional streak path when displayed. The material-art cannonball and stoneball have valid local texture records and are rendered as tangent-oriented sprites with a wake plus the referenced in-flight effect; they are not falsely represented as authored LMD meshes. Valid effect-only heads and sampled trails share the directional quad geometry, including camera-parallel direction. The 137 unavailable/unsupported external effect diagnostics remain unchanged; no missing resources were fabricated.

Physical combat review confirmed the material-path blade and wake in consecutive inspected video frames (`generated/polish-material-retry/detail.jpg`, `ranged-volley.png`), plus type 22 model return-fire telemetry; see PROGRESS for heights and pitches.

## Watchtower missile eligibility

The AI no longer treats all garrison-capable fighters as ranged candidates: it checks the loaded missile weapon validity in addition to normal ownership and eligibility. Player-ordered melee lookouts remain valid for tower positioning, sight and power, but have no projectile or damage path. Failing-first tests using the installed melee-only and ranged unit bindings cover all three difficulties and both kinds of manual tower occupant. The existing range and height modifiers are unchanged.

The complete skirmish visual/touch/victory gate passed on the WHPX-accelerated x86_64 emulator. See PROGRESS for results; this is a compatibility check of the independent engine, not an original executable behavior claim.

## Menu emblem and ballistic beam binding

The local Interface archive has three usable textured circular decoration meshes and a one-frame menu cursor record; no nonzero spinning clip was located. The native presentation adds independently authored rotation, circular-center fitting, transient cursor feedback and tested phase advancement. The installed crossbow weapon is class 2 rather than class 0, with an actual projectile model binding and positive MotionTrailBeam, but no EffectInFlight reference. The catalog now binds all 25 positive beam rows and the renderer draws an additive wake sampled from the authoritative projectile curve. Native tests check full projectile art/beam coverage and the actual crossbow's delayed damage and launch/aim heights. Original emitter motion semantics and the existing 137 external effect diagnostics remain unresolved; no new proprietary files or fabricated model mappings are added.

The final emulator menu gate measured 59.9–60.2 FPS across the five menus; the live crossbow gate logged a 0.917-second model-and-beam flight and consecutive inspected frames show the bolt traveling from the firing unit toward the opposing position. See PROGRESS for local evidence and the limits of the combat view.
