# Native Android port progress

## Current gate

### Well water surfaces (2026-12-02)

* All four Well descriptors reference `Water_Shimmering.lfx`, which uses `Water Shimmering.UVA`. Dragon and Serpent also reference intact water meshes. Lotus references a construction water plane. Wolf's three intact meshes contain stone, supports and foliage, while its shimmer emitter sits only 0.038 model units above ground and its construction water mesh is outside the intact descriptor.
* Finished Wells now render an animated pool at the authored basin tag or emitter, with enough lift to clear the terrain sampled within the pool. The opaque rim and props still occlude the water. The failing-first model test checks all four basin anchors, bounds and slope clearance. All host gates passed with zero model warnings, 12/12 crash-seed victories and 22 Python tests. The signed ARM64 APK passed v2 verification.

* Inspected all four completed wells on `emulator-5554` / `RTS_35_local`. Wolf was built through the skirmish HUD. The other three used a local visual fixture with the production renderer. Captures and a comparison are in `generated/well-water-emulator/`. The emulator was restored to the regular x86_64 test APK.

### Campaign and skirmish playtest polish (2026-12-02)

* The 35-entry host audit covers map and site resolution, voiced archive members, entity groups, checkpoint restore and defeat on leader loss. It also tests progression on both alignment branches and prioritizes the choice made in the current run. Thirteen tutorial cues and one Wolf cue have English subtitles with no matching local WAV and are explicitly subtitle-only.
* Active objectives pulse on the minimap. A focused objective can briefly pulse in the world. Mission victory offers Next Chapter, Replay and Campaign Menu. The emulator advanced directly from Relay Watch to Supply Route and accepted the Chapter 1A alignment prompt.
* Building assembly follows authored child descriptors for model-space pieces and bone attachments, including water, banners and foliage. The model audit checks each clan building and verifies exact intact part counts on the four wells and the multipart buildings. The Wolf Well has three intact textured pieces. The pre-fix audit found a missing Dragon Shrine piece. The separate worker regression reproduced lost gather orders after repair and verifies that Stop clears the assignment.
* Unit and building selection use distinct rings and badges. Training tiles show the required input and send the nearest reachable eligible idle unit. The card shows the active slot and queue, and the active output tile is highlighted. On the emulator, a Peasant dispatched from the Wolf Combat Pit tile trained into a Brawler.
* All host gates passed. `check_models` reported zero model warnings, `check_match scenario` reached victory at 388 seconds, `melee` recorded 165 swings, and `crash 12` reached victory in all 12 seeds with zero coordinate repairs. `check_rules`, `check_sound`, `check_features` and 22 Python tests passed. The requested icon build produced a signed ARM64-only APK with a verified v2 signature and one signer. Emulator tests used a separate x86_64 APK on `emulator-5554` / `RTS_35_local`. Inspected local captures in `generated/campaign-playtest/`: `02-wolf-well-close.png`, `04-training-queued.png`, `05-mission-objective.png`, and `06-mission-victory.png`. The Wolf Well was built through the skirmish HUD before capture.

### 35 playable chapters, workbook techniques and GLES recovery (2026-12-02)

* Campaign now has Tutorials (4), Dragon (12), Serpent (8), and Winter of the Wolf (11). The 35 definitions run in `MissionRuntime` on their installed single-player maps; Relay Watch and Supply Route remain on the Operations tab. The host gate loads each opening, checks a controllable leader, restores a checkpoint, and verifies defeat on leader loss. It also walks Kenji to Sperri in Tutorial 1, verifies recruitment and the next objective, and tests both Goal 0 alignments through journal replay, victory and the branch-specific unlock. An explicit attack on a horse originally triggered alignment; `generated/chapter-branch-before.txt` records the failure.
* The installed Arrow Craftsmanship row takes primary bow range from **15 to 19.5**, with unchanged HP and damage. The independent four-effect fixture produces a 315-HP Archer with a 32-damage, 45-range shot; other units and the opposing Archer keep their base stats. The same fixture failed before the scoped implementation. `check_features` also reports 575 resolved effect descriptors, 561 animated layers and 70 diagnostics. The all-archive accounting and gameplay table limits are in `PARITY_MATRIX.md`.
* Host: `check_models` **0 model warnings** (1,002 lifecycle samples); `check_rules` 155 units / 111 buildings / 58 training paths; `check_sound` 74 members verified; `check_match scenario` victory at 393 s, `melee` 165 swings in 165.15 s, `crash 12` **12/12 victories** and zero coordinate repairs. `check_features` passed including `chapter_runtime_ok`, `archer_technique_ok`, `arrow_craftsmanship_ok`, Operations and LAN lockstep. Python discovery passed **22/22**. Logs: `generated/chapter-final-*.txt`.

### Rotating planar menu art and ballistic motion beams (2026-11-30)

* Runtime Interface archive inventory found separate Yin, Yang and ring model descriptors (140, 54 and 88 triangles respectively), and one actual menu cursor UVA frame. The supplied menu skeleton has no usable rotation interval. The independent menu composition renders those textured planes from the local archive, fits their circular exterior centers to account for separate mesh origins, holds the surrounding ring stationary, and rotates the two halves every six seconds. The cursor fades at the outer edge of a touch target. Existing glow, spark and flame atlas motion, button cues and fade transitions remain intact. No original menu choreography is claimed.
* Failing-first `generated/emblem-before.txt` caught the stationary phase; `generated/bolt-before.txt` caught the missing motion-beam binding after the phase fix. Native tests now cover phase advance at frame cadence, bounded phase/opacity, paused motion, circular-pivot fitting, projected mesh inputs and cursor binding. All 131 projectile rows still resolve to the tested 104 mesh, 7 material, 11 effect and 9 directional streak paths. The 25 positive MotionTrailBeam rows now sample a capped 150 ms segment of the actual flight curve, fading toward the release point without replacing the head. The installed crossbow unit uses weapon 34 class 2, projectile 22, model row 315 (STATIC_DART.lmd), speed 18 and gravity 1; the real binding passes delayed damage, height, arc and missile-release assertions.
* All native gates passed, including zero model warnings, scenario victory at 393 s, melee 165 swings, crash 12/12 to victory, and `check_features`; Python 22/22 passed. The final circular-pivot adjustment passed a fresh `check_features` run (`generated/emblem-final-features.txt`). Signed ARM64 build with `python tools/build_android.py --icon-file "D:\Downloads\download.jpg"`: 4,745,443 bytes, SHA-256 `4CD3AA6B42929F2E98F02132F2E7643FF8FB3DC569DDFEFC55A8668B479B2E0F`, v2 verified, one signer. x86_64-only emulator APK built separately with the ignored ABI init script. Both zip inventories had no H2O, LMD, LSK, workbook or IDA files; ARM64 build configuration and private generated icon directory unchanged.
* Final emulator menu gate passed: Title 59.9, Setup 60.1, Campaign 60.0, LAN 60.0 and Options 60.2 FPS; 50,339 changed inner-emblem pixels, actual phase progression, all five screen layouts and press/release/transition audio cues. Inspected corrected title shot at 2400x1080 with actual cutout insets 128,0,0,0. Local evidence `generated/emblem-emulator-final/01-title.png`, `01-title-later.png`, `game.log`.
* Final emulator ranged capture passed. Two Crossbowmen trained via the actual production UI and received a touch-issued Attack-Move to the opposing position. On-screen projectile 22 reported `mesh=1 visual=mesh trail=beam flight=0.917 yaw=-0.842 pitch=0.082 launch=2.88 aim=3.74`. The 84.5-second recording was reviewed: consecutive 100 ms frames 25–27 clearly show the directional bolt and fading wake moving away from the firing unit. The enemy position is partly obscured by foliage/HUD in that view; impact timing/arc are verified independently by the native tests. Local evidence: `generated/crossbow-emulator-final/crossbow.mp4`, `crossbow-in-flight.png`, `crossbow-flight-detail.jpg`, and `game.log`. The initial attempt missed the airborne shot because the second unit was still training; the final run followed both units. All ADB work was restricted to emulator-5554.

### Watchtower ranged-only combat correction (2026-11-30)

* The tactical planner now filters eligible tower candidates by a valid missile weapon before choosing the nearest one. Manual garrison remains available to melee-only lookouts. The tower update still maintains elevation, sight bonus, status updates and power recharge, but no longer substitutes a melee weapon for a missile or emits a melee attack animation/projectile.
* Failing-first regression `generated/watchtower-before.txt` reproduced incorrect AI selection at Easy, Normal and Hard and a manually garrisoned melee-only unit firing. The corrected `check_features` includes the installed unit weapon bindings, nearer melee vs farther ranged selection, no lookout projectiles/attack event/damage, retained vision and power and positive elevated missile fire. Existing melee cavalry fixtures are unchanged; the separate planner fixture explicitly has a missile weapon.
* All native host gates passed (`check_models` 0 model warnings, `check_rules`, `check_sound`, scenario, melee, crash 12/12 victories, `check_features` including `watchtower_ranged_only_checked`); Python 22/22 passed. Signed ARM64 APK with the requested private icon passed v2 signature verification, one signer. Local x86_64-only test APK built using an ignored Gradle init script; tracked ABI remains arm64-v8a.
* WHPX-accelerated `RTS_35_local` (`emulator-5554`, x86_64) completed the full visual, touch and unattended match gate. At 2400x1080, actual insets were 128,0,0,0. Inspected menu, setup, HUD, training queue, build tray and ruins contact sheets; all directed touch checks passed, including minimap taps/drags. Winner player 1 after 25.6 simulated minutes, kills 34/52; 105 decoded clips, 4764 played, audio device open; median 59.2 FPS (minimum 43.9). Evidence: ignored `generated/watchtower-emulator/game.log` and `generated/watchtower-emulator-layout/`. No physical phone was used.

### Menu and projectile presentation polish (2026-11-30)

Baseline `d45b38a`, clean working tree at entry. Read-only archive inventory found that the menu-specific UVA records are single-frame; the local effect records provide actual 4-frame glow, 5-frame spark and 15-frame flame sequences. The independent menu presentation now plays those validated cells at their recorded intervals with subtle fire/ember motion, pulsing accent/pressed plates, eased touch feedback and a 240 ms entry fade without moving hit rectangles. The shared animation clock freezes on backgrounding and menu audio follows Android foreground state. Runtime UI cues resolve the selected clan's button press/release events and the named transition event through the existing Audio mixer and persisted volume settings. No claim of original menu script/choreography decoding.

* Failing-first native run `generated/polish-before.txt` failed on abrupt press/release, absent entry fade, direct material loading and the missing model binding. Corrected run `generated/polish-features.txt` passed all native behavior checks, including real atlas frame progression and full 131-row projectile classification/geometry: **104 mesh, 7 material, 11 effect, 9 oriented streak**. A declared unavailable bird descriptor uses the installed alternate model row 330, with an explicit substitution diagnostic. The unbound dummy row has no ArtID and deliberately uses an oriented fallback. All seven bound material records load at runtime (UVA where declared and valid, otherwise direct TGA), including the ball, disc and blade cases. Every row is sampled at five positions with normalized mesh alignment or nondegenerate directional quad orientation, including camera-parallel flight. The engine continues to render the actual in-flight effect at earlier arc positions; material heads also have a short direction-indicating wake. No asset files are added.
* All required host gates passed: `check_models` 0 model warnings; `check_rules`, `check_sound`, `check_match scenario` (393 s victory), `melee` (165 swings), `crash 12` (12/12 victories), `check_features`. Python discovery passed 22/22 in 46.584 s. Signed ARM64 build with `python tools/build_android.py --icon-file "D:\Downloads\download.jpg"`: 4,727,283 bytes, SHA-256 `76f0c3982f67de35435cfab309b017944e577f16b5a86c9a8da7bf2eeebeb924`, v2 verified, one signer, arm64-v8a only; APK archive inspection found none of the prohibited proprietary formats.
* Physical menu gate `tools/check_android_menu.py` passed on serial SS7TX4VWVCZ9ZLVW via `192.168.1.114:34667`. Title settled at 60.4 FPS; Setup 60.5, Campaign/LAN/Options 60.4. All 6/25/4/15/11 action rectangles respectively fit the 2400x1080 viewport with insets 93,0,0,0 and no overlap. Press/release/transition cues logged actual decoded/played counts, and distinct title frames confirmed movement. Inspected full title capture and six-screen sheet `generated/polish-menu/review.jpg`; full captures and log in that directory.
* Full physical skirmish gate passed on the final APK (`generated/polish-skirmish/`, `generated/polish-layout/`): standard menu and HUD audit, 0% construction, training queue, ruins, valid/invalid placement, order/control group, all eight minimap cardinal touch directions, pause/resume and player 0 victory at 610 simulated seconds (38 kills/6 losses). 67 clips decoded, 3,116 played, audio output open, zero reported stream underruns/errors; ten FPS windows median 60.4/minimum 59.4. On-screen type 31 model pitch +0.161/-0.005 and type 33 streak +0.077/-0.162 recorded, with nonzero upper-body launch/target heights. Inspected training/ruins/pause sheet `generated/polish-layout/review-1.jpg`.

* Focused live ranged review passed after repeating a snapshot-loop interruption: three type 38 units trained via normal touch controls; material type 35 logged pitch +0.124, launch 2.18, aim 4.24; return-fire model type 22 logged pitch -0.081, launch 3.24, aim 1.82. The 28-second phone recording and inspected frames are local in `generated/polish-material-retry/` (`ranged-volley.png`, `detail.jpg`, `game.log`). Consecutive frames visibly show the directional blade and attached wake moving away from its caster. The model return fire is separately confirmed by telemetry, not claimed as a live visual audit of all projectile IDs.

### Systematic engine and Android regression audit (2026-11-30)

Release follow-up: the combat capture exposed a wide attack-alert touch target painted as a tiny square with an overflowing label. A failing-first native assertion reproduced the mismatch (`generated/audit-alert-before.txt`); non-numbered chips now paint their full touch rectangle and fit their captions, while numbered control-group badges retain compact square faces. All native gates and the 1,200-second stress configuration were rerun on the correction (`generated/pack6-final-*.txt`), including 0 model warnings and 12/12 seeded victories. Python 22/22 passed in 50.220 s. The requested icon-file build and v2 signature/ABI/archive checks passed; current APK SHA-256 `90702917fd7a9bebd98aa458858bd510f24aaf582f7bf52caa8211c211d8d710`. The earlier device evidence below belongs to the preceding build.

* Current APK physical mobile and mission gates passed on SS7TX4VWVCZ9ZLVW at `192.168.1.114:34667`: exact skirmish restore tick 409/hash 9496999944138322150; suspend and resume tick 505; 5,271,552 mixed music samples, 285,792 dialogue samples, zero reported underruns/errors. Mission exact restore tick 417/hash 1751235681626202847, victory at 40 simulated seconds and unlock. Inspected all non-background mobile/mission screenshots in `generated/pack6-publish-mobile-mission-review-0.jpg` and `-1.jpg`; corresponding logs are in `generated/pack6-publish-mobile/` and `generated/pack6-publish-mission/`.
* Current APK full physical skirmish gate passed: all normal menu, training/queue, ruins, orders, placement, 0% construction, cardinal minimap and pause checks. Unattended player 1 victory after 1,721 simulated seconds (28.7 min; player 0 defeat, 29 kills/61 losses), 98 decoded sound clips, 6,121 played, 19 FPS windows with 60.4 median and 60.1 minimum, zero reported stream underruns/errors. Real on-screen arrow model type 62 (resolved to the local arrow descriptor) logged pitch +0.135 on ascent and -0.025 on descent, launch z=3.52 and aim z=4.24. Inspected layout/touch contact sheets `generated/pack6-publish-layout-review-{0,1}.jpg` and `generated/pack6-publish-touch-review-{0,1,2}.jpg`, plus full-size `generated/pack6-publish-skirmish/11-match-25min.png` (corrected rectangular attack-alert button and minimap ping) and `12-victory-overlay.png` (defeat). Full log in the same ignored directory.
* Additional combat gate: the first recording stopped on a transient HUD lookup race (attack alert expired before the second lookup); the test harness now consumes a single layout snapshot, with no APK change. The retry passed, capturing six 2400x1080 screenshots and 55 seconds of phone footage in `generated/pack6-publish-combat-retry/`. Inspected the combat contact sheet and the later footage contact sheets; on-screen model type 31 logged ascent/descent, and effect-only type 33 logged both pitch signs. Visible building fire, combat and the corrected alert are present in the captures.

* Targeted live arrow review on the current APK: trained two ranged units using normal touch controls, issued an attack-move and recorded 74.95 seconds of physical-phone gameplay. Type 4 logged `mesh=1`, launch z=1.92, aim z=4.24, ascent pitch +0.214 and descent pitch -0.008; returning type 22 crossbow fire also logged `mesh=1`. Inspected consecutive frames in `generated/pack6-publish-arrow/flight-review-1.jpg` showing the detached arrow traveling forward along the shoreline, and full frame `generated/pack6-publish-arrow/ranged-volley.png` showing the visible shaft and fletching clear of the bow. A later frame is saved as `ranged-volley-later.png`; original footage and `game.log` remain local in that directory. This confirms real airborne arrow geometry on the phone, not a static HUD-like sprite. Other projectile types are covered by the host model/trajectory checks, not an exhaustive live visual survey.

Baseline `9159d48` plus the Pack 6 changes below. This is an independent engine stability and presentation audit, not exhaustive proof of original-game parity.

* Projectile display: resolve model-type projectile art through Data_Projectiles and Data_Models, cache runtime-loaded meshes, and draw each along the instantaneous 3D arc tangent using a quaternion. Separate additive directional in-flight effects and streak fallbacks replace flat icons. Release and impact points use explicit launch height or measured upper-body height, mounted elevation and target body height. A failing-first cache assertion now passes; 103 local model bindings are available, two are unresolved and reported independently from model decoder warnings. Release timing is synchronized to the engine attack tick, not an inferred original animation event.
* Animation: 662 authored loaded unit clips sampled at four phases each (2,648 poses), all finite with geometry movement and valid attachment ranges. The failing-first one-shot attack assertion exposed a clip restarting within a single attack; missile, mounted missile and melee attacks now hold their terminal pose until a new attack. Existing lifecycle samples and worker attachment assertions also pass.
* Simulation/navigation: failing-first assertions exposed nonfinite placement, invalid paths, water collection without a water source, remote building work across an unreachable barrier, and stale height after unit separation. Validate placement/commands and nav inputs, distinguish reaching a partial path from reaching a work target, retry reachable resource/drop-off selection while preserving cargo, and refresh ground elevation. Prevent direct or continued attack damage to targets that have become allied (failing-first transfer regression); include the airborne projectile trajectory and source state in the deterministic hash (failing-first hash regression). Old saves with earlier hashes can be rejected by replay validation.
* Feedback and audio: damage alerts use the same checked event boundary as other feedback, including finite terrain and owner validation. Archive-qualified sound cache keys prevent same-name cross-archive aliasing, oversized clips are not cached, dialogue ducks music for streamed and fallback clips, and a stereo-linked peak limiter preserves channel ratios before integer conversion. Added native safety/behavior regression coverage for the changed paths.
* Final host gates (local ignored `generated/audit-final-*.txt`): check_models **0 model warnings**; check_rules (155 units, 111 buildings, 58 training paths); check_sound (74 sound members); check_match scenario (victory at 393 s), melee (165 swings, 165.15 s), crash 12 (12/12 victories, zero repairs); check_features; Python 22/22 (4.878 s). Extended `check_match stress 1200` compares two independent worlds per map each simulated second, rejects malformed commands and checks entity invariants: Old Gods Land 4P ran to its 1,200 s time limit (81 trained, peak 220 entities, 720 malformed commands per world); After the Eruption 8P reached victory at 901 s (178 trained, peak 265 entities and 18 airborne shots, 543 malformed commands per world). Matching hashes throughout, zero repairs. This is same-build determinism, not a cross-architecture LAN synchronization guarantee.
* Signed APK from the requested local-icon command: `app/build/outputs/apk/debug/BattleRealms-debug.apk`; SHA-256 `612dfa16338ea8de5218f651e1c0430a8123a5454c2f5e3fc407671cb85120ea`, v2 verified, only arm64-v8a native libraries, no H2O/LMD/LSK/LFX/IDA files in the package. The local icon and all generated evidence remain ignored.
* Final physical mobile gate on serial SS7TX4VWVCZ9ZLVW at wireless ADB `192.168.1.114:44505`: group assignment/recall/clear, minimap rally, exact skirmish restore tick 396/hash 5811978145861646079, six settings sliders and FPS, streamed music and spoken dialogue (5,378,048 cumulative music samples and 285,792 dialogue samples, zero underruns/errors), suspend checkpoint and foreground recovery both at tick 486. Final mission gate passed objective collapse/expand, subtitle skip, exact replay tick 372/hash 6974081800832973451, victory at 40 simulated seconds and branch unlock. Inspected fresh settings, rally, resumed HUD, mission selector, objectives/dialogue, saved/pause and victory screenshots in `generated/audit-final-mobile-mission-review.jpg`; actual full logs in `generated/audit-final-mobile/game.log` and `generated/audit-final-mission/game.log`.
* Final full skirmish device gate passed on the same phone/APK: normal title/options/setup, unit close-up, training highlight and queue, demolition/ruins, selection/patrol/orders, placement invalid and valid, construction at progress 0.00000 with clip=1, all eight cardinal minimap tap/drag checks, Pause/Invert Pan, and unattended victory at 1,001 simulated seconds (16.7 min), 52 kills/11 losses, 75 decoded clips and 3,197 played, median 60.4 FPS/minimum 59.2 FPS across 18 windows, open audio device and no reported stream errors/underruns. On-screen projectile telemetry for model types 67 and 31 includes positive and negative pitches; effect-only type 33 uses the oriented fallback. Reviewed the fresh HUD, controls, placement, water and ground visuals, training, ruins and victory captures from `generated/audit-final-layout/` and `generated/audit-final-skirmish/` (contact sheets `generated/audit-final-layout-review-0.jpg`, `-1.jpg`, `generated/audit-final-touch-review-0.jpg`, `-1.jpg`, `-2.jpg`); all audited touch rectangles fit 2400x1080 with cutout 93,0,0,0. No game assets or personal captures are committed.

### Engine Pack 6 — mobile touch, checkpoint and audio/FX hardening (2026-11-30)

Starting from `9159d48`, wired four touch groups, same-unit double-tap, minimap orders, production rally points and defender-oriented off-screen attack feedback. Implemented local Skirmish Save/Load and title Resume using the Pack 5 deterministic replay serialization, independent persisted audio/camera/FPS settings, and Android suspend checkpoint/audio/GLES recovery. The physical launcher-reentry test originally reproduced a second SDL window failure; `MapActivity` is now single-task and reuses the live activity.

* Failing-first native rally assertions failed on terrain move, Gather assignment and crop harvest. The implemented behavior passes actual production-to-harvest tests. Expanded `check_features` verifies control-group filtering, same-type selection, damage alerts/throttling, skirmish exact-hash replay including AI continuation, settings encoding/file persistence, and non-silent local dialogue decoding. All required host gates passed: `check_models` **0 model warnings**, `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12/12 victories, zero repairs), and `check_features`. Python 22/22 passed (6.275 s). Final additional feature assertions also passed.
* Signed ARM64 APK built with `python tools/build_android.py --icon-file "D:\Downloads\download.jpg"`: 4,685,099 bytes, SHA-256 `720cfe7ce4ac4640e6988e948fbe73da057999de49d199243f48ad9f9f30104f`, signature scheme v2 verified; generated launcher resources remain ignored.
* Physical `SS7TX4VWVCZ9ZLVW` (wireless ADB reconnected at `192.168.1.114:44505`, previous port refused): `tools/check_android_mobile.py` passed assignment/recall/clear, minimap rally, exact reload at tick 383/hash 11568583399139036635, six settings controls and FPS, local music/dialogue streams with cumulative 4,913,152 music and 285,792 dialogue samples, **0 underruns / 0 stream errors**. Background checkpoint and foreground resume both at tick 469; original activity reused, FPS overlay rendered at 60. Restored test-modified preferences to defaults. Evidence `generated/pack6-mobile-final/game.log`; inspected the rally, settings and resumed HUD screenshots on the tested builds. A normal foreground return is verified; forced EGL context loss and acoustic quality are not claimed.
* LFX/UVA resolution fixes normalize and validate virtual archive paths without guessing absent/ambiguous assets. The 137 diagnostics remain fully accounted for: 120 missing LFX references, 2 missing UVA, 7 missing atlas references and 8 no-layer results; none of the 125 unique missing basenames exists in the 979 indexed installed effect/texture members. 508 descriptors and 506 animated layers pass; original binary emitter numeric channels remain unverified. See `docs/PARITY_MATRIX.md`.
* The physical mission gate passed on the same APK: objective panel collapse/expand and subtitle skip, saved tick 379/hash 14825637539007815939, exact restore, primary objective completion, scripted victory at 40 simulated seconds and branch unlock. Evidence `generated/pack6-mission/game.log` and seven captured UI screenshots.

### Gameplay engine Pack 1 (2026-11-29)

Implemented and verified the generic combat and order mechanics: a repeating two-waypoint Patrol (including combat interruption and resumption), independent guard posts/leashing, stationary Stand Ground reactions, directional damage and defender facing, weapon-radius splash with per-target falloff and nav-safe knockback/stagger, and construction/damage/collapse/ruins states with adjacent fire propagation. The HUD now uses the existing Patrol art only for its actual command and shows selected route endpoints; the Force control remains a separate text control. The renderer draws collapse/ruins procedurally and uses the loaded damaged texture where available; original authored model-state animation is not decoded by this change.

* Baseline `c189e4d`: new combat assertions failed before implementation (side/rear damage, facing, splash, displacement, patrol, guard return and fire spread). The expanded `check_features` suite subsequently passed, including patrol combat/resumption and lifecycle expiry. All required host gates passed: `check_models` reported **0 model warnings**, `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12/12 matches reached victory), and `check_features`. Python discovery passed 18/18 tests in 50.364 s.
* Signed asset-free ARM64 APK: `app/build/outputs/apk/debug/BattleRealms-debug.apk`, 4,104,575 bytes, SHA-256 `f9b30da17c49502c098643de238f56c896ae25100b5c1c262be2e2efbb0b5ce0`; APK Signature Scheme v2 verified, only `arm64-v8a` native libraries, zero APK asset entries. The build script recreates the APK output to prevent orphaned bytes from earlier bundled builds.
* Physical ARM64 phone `SS7TX4VWVCZ9ZLVW`: the final asset-free installation passed the native menu audit, all HUD interactions (including the Patrol waypoint and long-press control group), and the unattended match at 12x simulation speed. Victory after 10.2 simulated minutes, kills 32/6, 53 audio clips decoded and 1,175 played, output device open, 12 frame windows at median 60.1 FPS (minimum 41.4 FPS). The phone reported cutout insets `93,0,0,0` in its 2400×1080 landscape viewport. This final audit exercised 100% HUD scale through Setup, and the six requested screenshots plus Setup and victory were inspected. Evidence is in ignored `generated/pack1-phone-edge100/`, `generated/pack1-phone-edge100-audit/`, and `generated/pack1-layout-audit-100.jpg`. The gate uses timestamped log markers to tolerate rolling log buffers; the previous byte-offset monitor missed a control-group event that succeeded on direct retest. Game data remains external to the APK; the original installation was read-only. Audible quality was not manually assessed.
* Remaining: generic abilities, persistent corpses and companions, renewable economy and expanded cavalry/AI, mission triggers and persistence (Packs 2–5). Their baseline code and tests are not credited as completion.

The immersive landscape HUD reserves the physical display cutout only, plus viewport-relative edge padding (about 12 px top, 16 px bottom, 14 px on either side at 2400×1080). It does not reserve hidden status/navigation bars or system gesture margins. At the default 100% HUD setting the unit size is 25% larger than the initial 80% audit on this phone. Layout reserves explicit space for command captions, costs, selection headers and portrait rows; panel borders stay inside their assigned rectangles. The device gate uses the real Setup scale control, checks the actual rendered touch rectangles against the cutout and other controls (except portraits intentionally contained by their card), and captures screenshots at each audited state. All host gates were repeated after the gameplay and initial layout corrections and passed, including 18/18 Python tests.

### Gameplay engine Pack 2 — in-progress checkpoint

Added and verified the shared generic ability runtime, including atomic costs, persistent limited charges, correct enemy/allied status application, damage and healing over time, selective cleansing, persistent simulation corpses, corpse-consuming creation and summon ownership checks. The renderer and Android client consume the same corpse and effect state and provide distinct feedback. Failing-first native assertions exposed six casting failures and then four healing/corpse failures; both groups now pass.

The full host suite passed at this checkpoint: `check_models` 0 model warnings, `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12/12 victories, no coordinate repairs in seeded matches), `check_features`, and Python 18/18 (5.427 s). The ARM64 Android build completed. This is not Pack 2 sign-off: the installed workbook does not provide the generic corpse-consumption/cleansing extension columns, and other ability-specific execution paths are outstanding. Packs 3–5 have not been started.

### Follow-up integration and acceptance audit

The subsequent HUD, camera and animation requests reopened the acceptance checklist for the Pack 1 checkpoint. `tools/parity_audit.py` inventories 2,306 installed workbook row/recipe identities, including 58 input-to-output training paths and 21 Zen Master entries. Inventory integrity passes; the strict evidence gate intentionally fails while any required item is unchecked. `docs/PARITY_CHECKLIST.md` records individual proof rather than extrapolating support from parsed fields.

* Placement Confirm now displays a hammer icon and visible OK/check in either validity state; invalid placement does not issue Build. Minimap rendering and input share the 5.5% inset and coordinate conversion, with terrain-height focus and stationary-long-press Move. Terrain pan and simultaneous pinch/twist midpoint anchoring have numerical host assertions; Options and Pause expose Invert Pan.
* Training destination rings/arrows, actual output portraits with rice/water costs, nearest eligible idle-unit call-in, and active training/queue portraits use simulation state. The earlier physical phone capture `generated/parity-hud-camera-building-audit/06-dojo-training-queue.png` showed an active trainee and two queued units. The Options and Pause screens, training and ruins images were inspected on that build. These are local ignored screenshots.
* The lifecycle loader now resolves real construction, destruction and ruin clips (73, 77 and 77 model references respectively); `check_features` verifies sampled geometry, clamp and actual stage transitions. Short installed clips use a provisional progressive reveal, not a reverse-engineered original event timeline. No idle-mesh squashing remains.
* Hit events carry direction and actual HP damage. Organic hit particles and a fading terrain blood pool use local decal art when present; pools follow the simulation corpse lifetime.
* Peasant model audit: `python tools/peasant_model_audit.py` reports actual names and attachment paths in local `generated/peasant-model-audit.txt`. All four clans pass work/carry clip sampling and rice/bucket visibility checks, including initially hidden parts. Build/Repair turn toward the target; cargo controls work, carry and idle animation. No separate hammer/build-tool is referenced by any of the four descriptors; Wolf has no separate sickle reference. The actual Build clip is used and the unresolved tools remain unchecked.
* Rebuilt host suite on the follow-up code: `check_models` 0 model warnings; `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12 seeds completed, 10 victories and two simulation time limits, zero seeded coordinate repairs), `check_features` and 18/18 Python tests (5.119 s), all exit 0. Inventory-only audit passes. A signed arm64-v8a debug APK was rebuilt and installed on `SS7TX4VWVCZ9ZLVW`. The physical-phone gate passed after the drag assertion was updated to match the injected endpoint. It reached victory at 25.6 simulated minutes (kills 64/33), decoded 84 audio clips and played 3,319 with the output device open; 18 measured frame windows, median 59.8 FPS. Evidence: `generated/parity-latest-retry/game.log`, touch screenshots and victory overlay. This is the pre-origin-fix checkpoint.

### Building origin and north-up camera correction

The live construction screenshot showed an empty blue ring. Added failing-first `check_models` visible part and bone bounds checks, including 1%, 5%, 25%, 50%, 75% and 100% phases for all loaded lifecycle clips. The initial audit failed 743 of 1,002 samples. The scene-space `bone_model_position` offset and rest-relative rotation were corrected, foundation pieces are enabled from the first frame, and the fixed visual ring encloses the authored scaffolding envelope; collision and placement dimensions remain unchanged. The repeated audit passed all 1,002 cases, with no model warnings (`generated/lifecycle-bounds-after.txt`). The visibility staging is still a model-data-based engine interpretation rather than the original executable's event script. On the physical phone, the first logged construction frame was at progress 0.00000 with clip=1; the inspected `generated/parity-construction-camera/construction-early-detail.jpg` shows foundation timbers inside the blue ring.

The north-up minimap now matches the default 3D camera: yaw 0, +X right, +Y up. The GLES and CPU projection, terrain picking and footprint math agree. A new failing-first camera test rejected the old default axes; it passes with four cardinal directions, coordinate round trips, upright viewport corners and rotation checks. The complete host suite passed again, including twelve crash seeds (10 victories, two time limits; zero seeded coordinate repairs) and 18/18 Python tests (4.567 s). Signed arm64-v8a APK rebuilt, signature verified, and installed. The physical-device gate passed on SS7TX4VWVCZ9ZLVW on Crescent Island: all eight cardinal tap/drag checks matched the reported touch point and expected world direction, with the viewport marker within 0.05 px and upright corners. The inspected `generated/parity-construction-camera/minimap-directions-review.jpg` contains the four direction captures. Unattended match reached victory after 11.5 simulated minutes (kills 34/4), with 52 decoded audio clips, 1,144 played, output device open, 11 measured windows, median 54.4 FPS and minimum 47.4 FPS. The local evidence is `generated/parity-construction-camera/game.log` and its screenshot directory. The broader strict parity checklist remains incomplete; these fixes are not a new completed milestone or pushed pack.

### Terrain markers, structural damage feedback and launcher icon (2026-11-30)

This is a general engine/UI checkpoint, not a gameplay-parity milestone. Ground selection/team rings now use terrain-conforming vertices with a 0.10-unit lift and negative polygon offset. Completed living buildings emit light damage smoke at 50% HP and heavy smoke/sparks at 25% HP, regardless of the separate fire state. Hits produce a damped model shake and short-lived procedural fragments. The Android manifest now references an original dark geometric terrain/compass launcher mark with adaptive and round icons (and pre-26 vector fallbacks).

The rebuilt host suite passed: `check_models` (0 model warnings, with separate missing optional icon/gear notices), `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (all twelve seeds completed, ten victories and two time limits, zero coordinate repairs in the seeded matches), `check_features` (including `terrain_ring_and_damage_feedback_ok`), and Python unittest discovery (18/18, 5.181 s). The signed debug APK built in 26 s, 4,247,328 bytes, SHA-256 `1efca177e399f305877dd041a5f13c05fbd5a25adf3644d89cde493d3a446b42`. APK Signature Scheme v2 verifies; only `arm64-v8a` native libraries are present, no original archive/model/workbook files are bundled, and AAPT resolves the application icon to the v26 adaptive icon resource. The evidence inventory format now reports zero invalid checked entries; the broader strict checklist remains incomplete (77 checked, 2,619 unchecked).

The optional `--local-icon [PNG-or-ICO]` build flag stages original or authorized user-supplied artwork into `app/build/generated-res/mipmap-xxxhdpi/`. With no path it looks for gitignored `local-icon.png` or `local-icon.ico` inside the port; Pillow is needed for this optional conversion. The default build still resolves the checked-in original adaptive vector, even if generated resources from a local build remain on disk. Gradle includes the generated resource directory and switches the manifest icon references only with `-PlocalLauncherIcon=true`. The option does not extract executable resources. Three additional Python tests cover source preservation, PNG and ICO staging, circular alpha masking and executable rejection; all 21 tests passed (4.980 s on the final host rerun). The local-icon validation used an independently drawn original demo under ignored `app/build/local-icon-demo.png`, not the installed game's icon.

The Wi-Fi device touch retry passed placement, all eight cardinal minimap gestures, Pause and Invert Pan, but the subsequent unattended match failed at 570 simulated seconds with `simulate: events: vector`. Inspection found the audio subsystem retained a dangling reference to a startup-local warning vector; audio now owns and deduplicates its warnings and the game logs newly produced diagnostics safely. Both default and opt-in APK variants rebuilt. AAPT confirmed the default excludes staged local images and the opt-in resolves the local PNG; the latter has only ARM64 libraries, two generated icon resource PNGs and no original archives/model/workbook data, signed with v2, 4,274,392 bytes, SHA-256 `521408bc7d9e4a436e40669f86abce6d1bfaeb8bb51fbe8337ef4b8c224a3cd9`.

The final opt-in installation on `192.168.1.114:41017` succeeded. The match-only regression after the audio-lifetime correction completed at 755 simulated seconds (12.6 minutes), winner 0, kills/losses 38/8, 65 clips decoded and 1,673 played with an open output device; 13 measured frame windows, median 50.1 FPS, minimum 27.8 FPS. `generated/engine-improvements-local-icon/game.log` and the victory capture contain the evidence. A fresh `launcher-app-info.png` in that directory was inspected and shows the original amber local demo instead of the checked-in teal adaptive default. The separate earlier touch run passed all controls and cardinal gestures; the final run deliberately repeated the unattended phase rather than claiming a second full touch/layout audit. The phone was relaunched with the local build still installed. No complete gameplay-parity or additional pack completion is claimed.

### Local adaptive launcher and event-boundary regression (2026-11-30)

The generic `--icon-file PATH` option now accepts JPEG (.jpg/.jpeg), PNG and ICO, with the previous `--local-icon` option retained for compatibility. Pillow removes the surrounding black/near-black JPEG border, preserves aspect ratio and fits the artwork within the centered 66% zone and Android's 66dp circular safe area. The generated 432px xxxhdpi foreground, API 26+ adaptive and round XMLs, black color and 192px legacy launcher PNGs are in ignored `app/build/generated-res/`. Gradle selects either these resources or the unchanged original checked-in vector set (now under `app/src/defaultLauncher/res/`), never both. Four Python icon tests cover source preservation, JPEG border/aspect behavior, resource XML and background, ICO, round mask and invalid extension. Both default and override builds succeeded; AAPT confirmed the default vector and the local adaptive/legacy variants are selected as expected. The phone App Info capture `generated/event-bounds-regression/local-jpeg-app-info.png` was inspected: the requested user-provided JPEG is centered on a solid black circle and not clipped. Neither the source artwork nor the generated resources are tracked.

Following a reported intermittent `simulate: events: vector` crash at training completion, the event dispatcher now shares a host-testable checked lookup path (entity records including dead entities, viewer/player bounds, catalog values, fog buffers and terrain samples). It logs malformed feedback with event type, entity, value, player, viewer and the reason. The sound bank uses nonthrowing lookups; WAV decode and conversion sizes, clip cursor and empty loops are guarded, and the callback mixes bounded chunks. Audio warnings emitted during dispatch carry the originating event context. Effects remain size-bounded. The original invalid viewer regression exited with Windows access violation `-1073741819` before these changes; `event_feedback_bounds_ok` passes afterwards, including malformed training/hit notifications and invalid terrain/audio inputs. The exact intermittent training crash has not been conclusively attributed to a specific failing index.

All host gates passed again: `check_models` (1,002 lifecycle bounds, 0 model warnings; separate optional icon/gear notices), `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12 seeds, 10 victories and 2 time limits, zero seeded coordinate repairs), `check_features`, and Python discovery (22/22, 5.066 s). The new signed JPEG-option APK was rebuilt successfully; signature v2 verified, native ABI exactly arm64-v8a, no original archives/model/workbook files bundled.

The final JPEG-option APK (4,293,231 bytes) was installed directly on Wi-Fi phone `192.168.1.114:41017`. The focused match-only device gate on Crescent Island at 12x reached victory at 720 simulated seconds (34 kills/6 losses), with 53 audio clips decoded, 1,042 played, and the output device open. Thirteen frame windows measured median 58.9 FPS, minimum 50.2 FPS. The log `generated/event-bounds-regression/game.log` contains 27 local training notifications, including two actual Chemist completions (logged between seconds 430–440 and 530–540), then continued beyond the prior crash with two Yin/Yang points until victory. No `event_bounds` or application failure was logged; one missing optional audio clip was reported with the originating Hit context. The two live Chemist events occurred at one point, not two; the native regression separately exercises every catalog training-output ID with points set to two and passes. This verifies a live crash regression, not proof that the intermittent fault can never recur. The latest gate was match-only; earlier touch/HUD verification is not recounted as a new full audit. Pack 2 remains in progress.

### Engine Pack 2 — generic data-driven abilities and summon lifecycle (2026-11-30)

Current local and remote baseline was `fb4cd70` (the separately mentioned `4b4cd78` was not present). Pack 2 adds explicit organic ground corpse records, atomic corpse consumption, owned temporary summons with decay/rice upkeep, damage links, bounded resource transfer and upgrade removal/refund, self-sacrifice burst/knockback, effective disarm for direct attack orders, passive healer cleansing, and a moving multi-unit dock ability sweep. User-visible controls, class-specific original FX and procedural audio cues consume the same runtime events; no game assets were imported into the repository. Positive catalog durations are converted from milliseconds. Synthetic authored rules exercise optional corpse/cleanse/upkeep/link/theft fields; no claim is made that every commercial game ability or every workbook column is implemented.

The initial native behavioral run failed twelve targeted assertions, and a later explicit-attack test reproduced a disarm bypass. All pass on the updated engine (`generic_pack2_behavior_checked`), with source models, camera, fog/terrain/event bounds and lockstep regressions retained. All host gates passed: `check_models` 1,002 lifecycle samples and 0 model warnings (separate optional icon/gear notices), `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12 seeds, 10 victories and 2 time limits, no seeded coordinate repairs), `check_features`, and Python discovery 22/22 (5.064 s). The requested JPEG-icon APK built in 18 seconds, verified with APK signature scheme v2 and native ARM64 only. No original archive/model/workbook assets are bundled; generated icon resources remain ignored.

The full physical-device gate passed on Wi-Fi serial `192.168.1.114:41017` after a retry. The first run captured a black screen and timed out at the training queue; the app continued simulating. The retry verified the active trainee and two queued units, all touch controls, construction from 0%, all eight directional minimap checks and pause settings. Victory on Crescent Island at 1,132 simulated seconds, 49 kills/16 losses, 72 decoded audio clips and 1,977 plays, audio output open; 9 measured frame windows, median 43.9 FPS and minimum 32.2 FPS. The actual log is `generated/generic-pack2-retry/game.log`; inspected HUD contact sheet `generated/generic-pack2-retry-audit/review.jpg`. No event bounds or fatal exception markers in the retained match log. The synthetic generic abilities are directly exercised by the native assertions, not individually demonstrated through the phone HUD. A final native feature rerun including the technique-removal/refund assertion also passed.

### Engine Pack 3 — generic companion mechanics and local sprite effects (2026-11-30)

Starting from published `f72fbda`, added worker-sacrifice gear acquisition, timed hostile contagion and armor shred, resource/population-limited den production, master-bound companions with follow/assist/nearby bonuses and howl, feral combat and regeneration, reactive armor and area blessings. Magic-object payloads drive real periodic effects and distinct classes of zone feedback. HUD controls and event/audio feedback are connected to authoritative state. Original authored extension fields are optional; these additions are generic engine behavior, not a claim of complete commercial gameplay parity.

The failing-first native run exposed nine missing-behavior assertions. The completed suite passes those and the added movement, armor, ownership, expiry and zone-cap regressions. The local effect gate parses bounded LFX sprite-layer references and decodes timed UVA/TGA atlases from external Effects/Textures archives: 508 workbook descriptors have usable layers, 506 animated layers, and 137 missing/unsupported diagnostics (not a unique-row count). Projectile and magic effects and projectile audio resolve through their table references; smoke, fire, ripples, impacts, blood and healing use actual available local sprites. The full original emitter parameter/curve format and all workbook columns and audio resources remain open; background music is not yet streamed.

All host gates passed: `check_models` (1,002 lifecycle samples, zero failures, 0 model warnings; separate optional icon/gear notices), `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12 seeds, 10 victories, 2 time limits, zero seeded coordinate repairs), `check_features` (`generic_pack3_behavior_checked`, `local_effect_layers_ok`, retained Pack 2, camera, bounds, lifecycle and lockstep regressions), and 22/22 Python tests (4.740 s). The requested JPEG override APK built in 16 seconds; 4,380,103 bytes, SHA-256 `29430abb56dcda2ba104d748266e603500407bef9151f001ab32933569558aea`. APK signature scheme v2 and ARM64-only contents verified; no installed archives, models or workbook files are bundled. The local launcher resources remain gitignored.

The full physical-device gate passed on `192.168.1.114:41017` without a retry. Normal menu launch, selection and training queue, ruins, placement, 0% construction, Patrol/Attack-Move, eight cardinal minimap taps/drags and Pause/Invert Pan all passed. Victory after 705 simulated seconds (11.8 min), 38 kills/8 losses, 67 decoded sound clips and 3,027 plays, audio output open; 10 measured frame windows, median 60.4 FPS, minimum 45.6 FPS. The retained log `generated/generic-pack3/game.log` shows runtime three-layer projectile, four-layer impact/blood, two-layer weapon spark, five-layer explosion, ten-frame explosion and six-frame smoke playback markers, with a missing-descriptor warning for one unavailable projectile reference. No event-bounds or fatal markers were found in that log. Inspected screenshots: `generated/generic-pack3-audit/review.jpg`, `generated/generic-pack3/touch-review.jpg`, and the victory capture. This gate verifies the integrated Android match and runtime asset use; the individual generic companion/contagion/feral scenarios are covered by native behavior tests, not independently reproduced on the phone. Audio mixing output was verified by the gate, not by manual listening. The final APK remains installed.

### Engine Pack 4 — independent renewable economy, cavalry, tactical AI, streaming and emitter checkpoint (2026-11-30)

Baseline `97a2d97`: the static local IDA Professional 9.5 loader inventory completed for the executable and all 67 script DLLs without launching the PC game, producing a live capture harness or exporting decompilation. `docs/PARITY_MATRIX.md` documents engine-source gaps, supported archive data and independently authored design targets. No proprietary formula or original mission VM reconstruction is claimed.

Finite renewable crop stock, depletion-aware worker selection, watered regrowth, stable crop indices, horse taming and escort, health-preserving mount/dismount, charge/trample combat, difficulty/profile-driven AI tactics, bounded PCM music/dialogue streaming and generic animated emitter motion now execute in the engine. Eleven initial failing-first behavioral assertions passed after implementation; the expanded suite checks stock conservation, accelerated growth, mounted event feedback, streamed WAV samples and emitter curves. The Android client uses real crop fullness, field stock and combat event visuals, existing local sprite layers and sound cues.

All required host gates passed: `check_models` (1,002 lifecycle samples, zero failures and **0 model warnings**, separate optional icon/gear notices), `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12/12 victories, no seeded coordinate repairs), `check_features` (`generic_pack4_behavior_checked`, `bounded_audio_stream_ok local_tracks=3`) and Python unittest discovery (22/22, 56.222 s). The effect audit still reports 508 resolved descriptors, 506 animated layers and 137 unsupported/missing diagnostics. Exact original LFX numeric semantics, complete workbook-column behavior, original LTE tactical scripting and mission VM remain outside this independent verified checkpoint. See the static matrix and simulation notes for actual defaults and limitations.

The signed APK was built using `python tools/build_android.py --icon-file "D:\Downloads\download.jpg"`: 4,431,839 bytes, SHA-256 `65e161dd1d9c2eba09254342052ed82518e375e5d02a22bd2fc274fd306cd678`. Signature scheme v2 verified; exactly `arm64-v8a` native libraries, no original model/archive/workbook entries. The local JPEG resource remains generated and ignored.

The full physical-device gate passed on `192.168.1.114:41017`: native-menu audit at 100% HUD, control interactions, placement and early construction, all eight cardinal minimap gestures, Pause/Invert Pan, and unattended Crescent Island match ending at 669 simulated seconds (player 1 winner, local defeat, kills 10/36). 67 clips decoded, 1,813 played, audio device open; 12 frame windows, median 60.4 FPS, minimum 59.6 FPS. Normal and combat background tracks both logged direct streaming; no event-bounds or game failure appeared in the saved game log. Local screenshot contact sheets `generated/generic-pack4-audit/review.jpg`, `generated/generic-pack4/review.jpg` and the final defeat screenshot were inspected. This live gate is a general regression match; individual Pack 4 mechanics are covered by the native fixtures, not independently proven on the phone, and dialogue playback and audible quality were not manually assessed. Inventory-only checker passed (2,306 tracked workbook identities; 77 checked, 2,619 unchecked, zero invalid evidence); the strict coverage contract remains incomplete.

### Engine Pack 5 — independent declarative mission runtime (2026-11-30)

Baseline `5625ccff092ec50e4ba9fdec373e622a12ccd79b`. The active Campaign menu now selects independently authored scripted operations instead of the former subtitle-only skirmish wrapper. Original mission definitions live in `app/src/main/assets/missions/operations.mission`; they reference player-supplied terrain and catalog entries at runtime. There is no original game script/level extraction, reconstructed commercial VM, or original artwork bundled. `docs/PARITY_MATRIX.md` records the remaining compatibility gaps.

The fixed-tick trigger engine executes timer/interval, area entry/exit, alive/dead entity counts, resource thresholds and flag/counter conditions in declaration order. Its actions spawn actual groups and buildings, issue movement/patrol/attack-move commands, transfer eligible units, update primary/secondary/bonus objectives, override fog within zones, send music/dialogue and camera cues, and resolve scripted outcomes. The Android HUD shows terrain zone markers, collapsible live objectives, skippable subtitle banners and result counts. Pause saves to private app storage; the mission menu offers Resume and prerequisite-based unlocks. The seed, commands, runtime fingerprint and tick state are checked on load; historical presentation cues are intentionally not replayed.

Nine initial failing-first behavioral assertions exposed missing group spawns, trigger dependencies, real fog, cues, area transitions, repeat waves, objectives and scripted outcomes. `generic_pack5_behavior_checked` now passes, including saved-state hash verification, continued active trigger state, corrupted hash rejection, flag/counter ordering, faction transfer and atomic file/progress round trips. Both packaged original operations pass native end-to-end simulation (`mission_assets_ok scenarios=2`). All required host gates passed: `check_models` (1,002 lifecycle samples, zero failures, **0 model warnings**, separate optional icon/gear notices), `check_rules`, `check_sound`, `check_match scenario`, `check_match melee`, `check_match crash 12` (12/12 victories, zero seeded coordinate repairs), `check_features`, and Python discovery (22/22, 4.872 s).

The final signed APK built using `python tools/build_android.py --icon-file "D:\Downloads\download.jpg"`: 4,637,659 bytes, SHA-256 `713d4e9111d1a02e78de82586936fec63dfb00bc77781d0f859620f091d16a81`. APK Signature Scheme v2 verified, native ABI exactly arm64-v8a, with only the original independent text mission definitions under APK assets. The local JPEG-derived icon resources remain ignored.

The focused physical-phone mission gate (`python tools/check_android_mission.py -s 192.168.1.114:41017`) passed on the final APK: real mission selection, banner skip, objective collapse/expand, pause/save, return, resume and victory. The final save at tick 393 with one command restored world hash `4301556295736672346` exactly; victory occurred at 40 simulated seconds with one kill, zero losses, primary and bonus complete and optional secondary failed. The output device was open (12 clips decoded, 62 played). The first run showed the locked second mission, then verified the completion record; a fresh run confirmed the unlocked state and final result. The seven final captures and contact sheet were inspected in ignored `generated/generic-pack5-mission-final/`, including the objective panel, save and terminal overlay. Geometry checks passed within 2400×1080 and insets 93,0,0,0. The gate intentionally created a save and unlocked Supply Route in the app's private mission progress. Native fixtures verify scripted defeat and both packaged operations; the live gate did not separately play Supply Route or a spoken archive-linked dialogue cue.

The full physical-device gate (`python tools/check_android_game.py -s 192.168.1.114:41017 --speed 12 --out generated/generic-pack5 --audit generated/generic-pack5-audit`) also passed on the final APK. Native menu audit at 100% HUD, training/queue, collapse/ruins, selection, orders, groups, valid/invalid placement, early construction at progress 0.00000, all eight cardinal minimap taps/drags, Pause/Invert Pan and the unattended match passed. Crescent Island resolved at 775 simulated seconds (winner player 1, local defeat, kills/losses 11/31), 76 clips decoded, 3,027 played, output device open; 14 frame windows, median 60.4 FPS, minimum 58.8 FPS. Both normal/combat music streamed directly, including scripted music switching and restored combat mode in the focused mission. No game failure or event-bounds diagnostic appeared in either saved log. Audible quality was not independently assessed. The menu and touch contact sheets and final defeat capture were inspected in `generated/generic-pack5-audit/` and `generated/generic-pack5/`. Inventory-only parity audit passed (2,306 tracked identities, 77 checked, 2,619 unchecked, zero invalid evidence); the strict original-game coverage checklist remains incomplete. No original game data, APK, generated icon or IDA artifacts are staged.

### Prior foundation gate

All six phases have a passing automated gate on an API 27 ARM64 emulator at 960 × 540. The signed `arm64-v8a` debug APK runs a complete 1v1 Skirmish on the device using the touch HUD, live simulation, Fog of War and audio decoded from the player's own Sound archives. These items are still open:
* A physical-handset performance run.
* An audible audio check: the emulator ran with `-no-audio`, so SDL opened a silent output device.
* The provisional rules listed in docs/SIMULATION.md.
* Campaign missions.

## Resumption audit, 2026-11-26

Phase 1 already had read-only H2O, SAM/BRE, TTS, WBR, LMS, LSK, LWT, UI, WAV, AI profile, script export and XLSX inspection code. The installation inventory contains 121 loose files and 39,145 H2O members. The workbook export contains 201 sheets. IDA Pro 9.5 completed x86 autoanalysis of both desktop executables. Databases and assembly listings remain local in docs/re. The app and engine directories were empty.

The cached NDK r28c Windows archive measures 748,118,221 bytes and has SHA-1 086bba43ff2f5eb0e387b15c8278bb4e0d89ba1d. The extracted compiler is available. Android SDK 35 and Build Tools 35.0.0 are installed. ADB listed zero devices at this audit.

Skirmish takes priority. The current gate checks multiplayer terrain, character meshes, skeletons, skin weights, all AI profiles, one or more resources in each other folder and the balance workbook. Campaign mission execution is deferred. No gameplay or FPS gate has been signed off.

## Phase 1 verification

On 2026-11-26 the full unittest discovery run passed 18 tests (47.153 s). It covers each of the nine folders, all 97 multiplayer map terrain sections, the active tile references on Crescent Island, three Dragon mesh/skin/idle/walk joins, two building meshes, AI profile parameters, script export metadata, UI, sound and deterministic workbook conversion. CMake/Ninja and NDK r28c linked libbr_dcl.so at API 24; llvm-readelf confirmed ELF64 AArch64. The asset-discovery verification gate passed. Open field semantics are listed in the individual format notes.

Phase 2 uses Option B, C++20, SDL2, Android NDK and OpenGL ES 3. The first viewer will open a multiplayer map through a SAF tree and resolve its terrain and character resources on-device.

## Phase 2 build and host verification

The Gradle debug APK is at app/build/outputs/apk/debug/BattleRealms-debug.apk. The build completed with r28c and SDL 2.32.10. Build Tools 35 apksigner verified its v2 signature. aapt reported minimum SDK 24, target SDK 35 and GLES 3.0. Both libmain.so and libSDL2.so are ELF64 machine 183, and the APK has no imported game data.

The launcher lists maps from a user-selected SAF tree. The C++ loader checked Crescent Island at 65 by 65, resolved its terrain texture layers, and decoded five textured model assets. The host check inspected 512 Peasant triangles, 455 Archer triangles, 554 Chemist triangles, 391 Dojo triangles and 332 Peasant Hut triangles. Idle and walk sampling produced finite, changing vertex positions for all three units. The three units and two buildings are viewer examples placed on dry ground; original map object spawning is pending.

Device gate remains open. On this AMD Windows host an API 25 ARM64 guest reached ADB, then Android runtime services restarted before it could run the viewer. The initial API 27 emulator configuration failed during virtual audio device initialization. Evidence for device rendering, touch and sustained frame rate is still required before Phase 3.

## Phase 2 device verification, 2026-11-27

The 18 Phase 1 tests passed again in 81.501 seconds. The rebuilt host reader checked all 435 team starts in 97 maps against their interpolated elevations. The viewer now opens at an authored start. Crescent Island's native load resolved 109 texture layers and all five models with three working idle/walk rigs.

The NDK zip matched the recorded SHA-1 on a fresh read. The debug APK at this checkpoint has SHA-256 `23619d029c1114f1ee17aff226f13cba174e806aaed56d3e91e35ba38400f27f` and passed APK Signature Scheme v2 verification. An API 27 ARM64 test device accepted an earlier debug build. Emulator 34.2.16 with the virt machine and host GPU now reports an ARM64 guest and OpenGL ES version 196609. The device test launches from the saved SAF grant, selects a Peasant, injects two-finger gestures and captures the resulting frames. The run and frame-time check are pending.

### Passed on ARM64

The debug APK with SHA-256 `1cfff6190fbc39f510421763542407e36e9962a675ca52ddd3e9c26d6f863fe0` displayed Crescent Island from the external SAF tree on the API 27 ARM64 emulator. The 65 × 65 map used 109 terrain layers and five real models. The test selected the Dragon Peasant, detected animated units with a stationary camera, panned to world (42.650, 98.924) and pinched from a camera extent of 10.000 to 6.061. The four complete five-second windows after the gestures measured 50.5, 51.1, 51.1 and 50.6 FPS, with 95th-percentile frame times of 31.9, 33.1, 33.2 and 32.4 ms. The renderer reported GLES 3.1 on the host Radeon RX 580 through Android Emulator's GLES translator. Run ID `71923b1050f047b0b71974cd50f23dfc` and the four screenshots are in the local ignored `generated/device-gpu/` directory.

The first device run exposed a texture-array mipmap error in the emulator driver. The reader now builds and uploads separate mip levels. Visual inspection also revealed that each terrain texture covers four heightmap cells. The renderer uses that footprint, a ground-conforming selection ring, normalized clip key times and GPU skinning. The C++ checks cover every multiplayer map's UV footprints and both halves of idle animation.


## Phases 3 and 4: Skirmish simulation, 2026-11-28

`engine/sim.cpp`, `nav.cpp`, `catalog.cpp` and `ai.cpp` implement a fixed 20 Hz deterministic simulation driven by Battle Realms.xlsx. Walk and run speeds come from the root motion in the LSK skeletons, unit radii and building footprints from the meshes, and terrain composition from the TTS tilesets. docs/SIMULATION.md lists each source and the provisional rules.

`check_match <game> scenario` passed in 1.8 s. It covers peasant spawning, rice and water deposits, Dojo and Target Range construction, a Spearman (tier 1) and a Dragon Warrior (tier 2), stamina drain and recovery, ×1.25 / ×0.75 high-ground multipliers, Fire Arrows bought and fired, Otomo summoned, and victory. `check_match <game> match` passed headless AI-vs-AI 1v1s with no softlock, bounded entities and a winner in every case:
* ten clan and seed combinations on Crescent Island;
* seven other two-player maps, the longest being Ambush at 24 minutes.

Bugs fixed during the sweep:
* unit and building type IDs colliding in AI candidate searches;
* a travel livelock on unreachable rice;
* separation crowding at shorelines;
* string pulling that grazed blocked corners (replaced with an exact cell traversal).

## Phases 5 and 6: native game, touch HUD and audio, 2026-11-28

`app/src/main/cpp/game.cpp` runs the match live. The simulation steps at 20 Hz with interpolated rendering at the display rate. Units are skinned on the GPU with idle, walk, run, attack, harvest, build and death clips. The view also shows team rings, health and stamina bars, projectiles, the GPU Fog-of-War texture, rice plants, a placement ghost, corpses and startled birds. The HUD is drawn natively with a glyph atlas rasterized by Android's own font engine.

The HUD implements every control in AGENTS.md Section 5, documented in docs/CONTROLS.md. The setup screen (LibraryActivity) chooses the map, both clans, the opponent AI profile, HUD scale, left-handed layout and twist rotation. Pause, restart and the victory/defeat overlay are native. Audio uses SDL's Android backend and SDL's Microsoft ADPCM WAV decoder. `engine/sound.cpp` resolves music from Data_Music, unit voice replies from Data_UnitSpeechFXEvents, weapon impacts from Data_WeaponSFX and clan effects and speech from Data_ClanSFX. `check_sound` confirmed voices for 57 of 58 clan units and 74 archive members.

### Device gate

`python tools/check_android_game.py --serial emulator-5554` passed. Emulator 34.2.16 used AVD br-virt27 with `-gpu host -feature GLESDynamicVersion -qemu -machine virt -port 5554`. Without the feature flag the guest is capped at GLES 2. The renderer reported OpenGL ES 3.1 through the emulator translator on a Radeon RX 580.

* The APK has SHA-256 `78e8b69909c84ba9c968ff681c3b7a3675de5090c066104f7c12a6602dec8bd9`. It passes APK Signature Scheme v2 with minimum SDK 24, target 35 and native code `arm64-v8a`. `libmain.so` is ELF64 AArch64. It was installed with `adb install --no-streaming -r` after `sys.boot_completed=1`.
* The match loaded from the saved SAF grant in 8.4–9.4 s with 69 models.
* **Touch phase (human side idle):**
  * the All Army finder and the Box toggle;
  * marquee selection of five peasants, then a smart context tap that issued a Move;
  * Stop, Run, Guard, then Attack-Move with a ground tap;
  * control group 1 assigned by long-press and then tapped;
  * the Build tray opening a placement ghost;
  * a minimap jump, the Idle Peasant finder, and Pause/Resume.
* Each touch check matched the native `hud_tap`, `selection` or `command` log line produced after the injected input.
* **Match phase (AI on both sides, 6× simulation speed):** Dragon (Kenji) beat Serpent (Shinja) at 14.4 simulated minutes, 46 kills to 8.
* **Audio:** 60 clips were decoded and 1,798 voices played on SDL's silent device.
* **Frame rate:** 31 five-second windows had a median of 43.8 FPS, a minimum of 24.4 (during 6× simulation) and a maximum of 52.0.
* The screenshots and the native log are in the ignored `generated/final-skirmish/` directory.

Host checks rerun on this build:
* 18 Phase 1 Python tests;
* `check_skirmish` and its 97-map verification;
* `check_rules`;
* `check_sound`;
* the `check_match` scenario and match.

Next steps:
* A physical-handset run for the 60 FPS target and an audible audio check.
* Trace the rice plant yield field (`+0x90`) and the other provisional rules.
* Lotus and Wolf gear acquired through non-building rules, and magic objects.
* Watchtowers, horses and stables.

## HUD v2: original Battle Realms art, natural touch and asset fixes, 2026-11-28

The HUD now draws from the player's own `Interface/Interface.H2O` at run time. `app/src/main/cpp/skin.cpp` resolves the game's UVA records by name, and `engine/interface.cpp` parses them. Nothing is bundled. Each clan gets its own console art: resource slots from the left console backing, the minimap inside the right backing's map frame, the selected-unit card on the middle backing under its roof, original order and building buttons, painted unit portraits, the clan crest, digit tiles for the control groups, and the in-game menu button plates for the pause and victory overlays. docs/CONTROLS.md lists every record used.

Touch changes:
* a one-finger drag on the world is always a marquee; the Box toggle and the 150 ms hold are gone;
* two fingers pan, pinch and twist;
* the bottom-right grid changes with the selection;
* stances, Force-Move and the hold-to-add pill moved to a collapsible Orders drawer;
* the card's portrait grid focuses one unit on tap, or keeps one type on double-tap;
* every order shows expanding green or red ground rings, a dropping console arrow and a minimap flash.

Asset fixes:
* The five Serpent buildings now load. Their descriptors nest a `*_Building.lmd` naming differently spelled meshes, and two materials name renamed textures.
* Rice uses the game's own crop sprite, `Textures/World/Rice.UVA`, on crossed alpha-tested quads instead of flat discs.
* Rice-field buildings, which have no mesh in the game, no longer warn.

docs/MODELS.md has the evidence for each fix.

### Checks

* New `check_models`:
  * no Dragon, Lotus or Serpent model warnings;
  * the five Serpent buildings are textured;
  * the 512 × 512 rice sprite builds;
  * 58 portraits, 100 building icons and 131 gear buttons resolve.
* Reran after the changes: `check_skirmish --verify-multiplayer` (97 maps), `check_rules`, `check_sound`, the `check_match` scenario, 20 headless Dragon-vs-Serpent seeds, and the 18 Python tests.
* `tools/check_android_game.py` on emulator-5554 (API 27 ARM64, virt machine, host GPU) wrote to the ignored `generated/hud-v2/`:
  * Every touch check passed: Army finder, one-finger marquee, portrait-grid focus, smart context tap, Stop, Run, Orders drawer and Guard, Attack-Move, control group long-press and tap, Idle finder, Build tray, minimap jump, and pause/resume.
  * The unattended match ended with Serpent beating Dragon after 25.8 simulated minutes; 68 clips were decoded and 3,031 played.
  * Median frame rate was 32.9 FPS, minimum 13.0, during the 6× simulation.
* The placement-ghost step was skipped because the tray's buttons weren't in the logged layout when it ran.
* The order-ripple screenshot didn't catch the ripple.

### Open: intermittent native crash in unattended matches

Two of four unattended emulator matches stopped at about 6 simulated minutes with `game_failed reason=vector`, an uncaught libc++ `std::vector` exception. Both happened just after the first Yin/Yang points were awarded. The other two ran to victory (12.0 and 25.8 minutes). Twenty headless seeds with the same setup never crash, so the fault is probably on the app side, not in the simulation.

`Map::at` now throws a descriptive range error, and each frame stage (ai, sim_step, events, layout, draw_world, draw_hud) prefixes any exception with its name. The next failure will say where it happened. Whether the crash predates this HUD work is unknown.

Next steps:
* Reproduce the crash with the stage tags and fix it.
* Assemble the multi-piece Wolf buildings.
* Make the placement-ghost and ripple screenshots deterministic.
* Run on a physical handset.

## Graphics, Wolf buildings, native menus and a physical-phone gate, 2026-11-28

### Bugs fixed
* **`game_failed reason=vector`.** Before f33d719, `Map::at` was `tiles.at(...)`. libc++'s `vector::at` throws `out_of_range("vector")`, the exact crash text, for any negative or past-the-end cell. In C++, converting a NaN or infinite coordinate to `int` is undefined. The app also consumes the world RNG on visible deaths (the death-voice roll), so its matches follow trajectories the headless seeds never reach, and the first kill is also the moment the first Yin/Yang points are awarded. The fix has three parts:
  * Every world-to-cell lookup goes through NaN-safe `tileOf` / `Grid::cellOf`, and `Map::floor` ignores non-finite input.
  * `World::sanitize` runs each tick. It clamps units pushed off the map by separation and repairs non-finite positions onto the nearest open cell, counting each repair in `World::repairs()`.
  * Regression test `check_match <game> crash 12`:
    * NaN, infinite, negative and past-edge probes against every lookup;
    * a forced NaN and an off-map unit, both repaired on the next tick;
    * 12 AI-vs-AI seeds across all four clans that replay the app's RNG consumption. Every seed passed its first Yin/Yang award (196–445 s); 11 reached victory, with 0 repairs needed.

  The original crash was never reproduced. Two new emulator matches and the 12 seeds ran clean, so this is hardening against the most likely cause, proven by the regression test rather than a captured repro.
* **Dojo card crash.** `drawCard` looked up the trainee's entity id (`Entity::training`) as a unit type. Selecting a dojo mid-training threw `map::at` or named the wrong unit. The new Dojo panel resolves the trainee's recipe instead.
* **Wolf buildings** now render their real meshes. docs/MODELS.md describes the assembly; `check_models` requires all of them to assemble.

### 3D fidelity
* Map props (trees, rocks, ruins) are decoded from 56-byte object records: 8,183 placements on 97 maps. They resolve to meshes through `Data_StaticObjects` / `Data_Objects`; all 147 placed kinds resolve. See docs/LEVELS.md.
* Planar directional shadows are drawn under units, buildings and props, using a stencil so overlapping shadows never double-darken.
* Lighting: a warm sun plus hemisphere ambient. A rim light in the player's color comes from the workbook's `Data_TeamColors` (blue for the player, red for the opponent). The workbook proves the colors; texture alpha has no team-color mask, so where the color is applied is a port choice. Distance haze is lighter and model saturation slightly raised.
* Water: scrolling ripples, a sun glint, a depth tint and shoreline foam. Each vertex carries its water depth so the shoreline fades in alpha.
* Filtering:
  * 4× MSAA, with a fallback when the device refuses it;
  * anisotropic filtering where the extension exists;
  * terrain layers box-filtered to 256 px, replacing nearest-sampled 128 px layers.

### HUD and menus
docs/CONTROLS.md covers:
* the native title, skirmish setup, loading, pause, victory/defeat, Dojo and build tray screens, all drawn from Interface.H2O `Uvas/Menu` records;
* half-size control-group chips;
* the minimap frame crop fix and the solid viewport outline.

The launcher reads game files from the app's own external folder, so a device can be prepared with `tools/push_assets.py -s <serial>`, which pushes only missing files and fixes folder permissions.

### Model audit
`tools/model_audit.py` composes labeled contact sheets in the ignored `generated/model-audit/`. The CPU rasterizer is `tests/native_model_audit.cpp`; it uses the in-game camera pitch and the same lighting. Rendered this session:
* `dragon-buildings.png` (14 models), `serpent-buildings.png` (34), `lotus-buildings.png` (13) and `wolf-buildings.png` (13, all assembled);
* `props-and-trees.png` (94).

The unit and Zen Master sheets were not generated in this session. Run them locally with `python tools/model_audit.py --groups dragon-units,serpent-units,lotus-units,wolf-units`.

### Checks
Host, rerun on the final code:
* `check_models`: 0 warnings, Wolf assembly and props required;
* `check_skirmish --verify-multiplayer` (97 maps), `check_rules`, `check_sound`;
* `check_match scenario` and `check_match crash 12`;
* 18 Python tests.

**Physical phone.** Xiaomi M2101K7BG, Android API 36, Mali-G76, OpenGL ES 3.2, 2400 × 1080 at 440 dpi, 4× MSAA plus stencil:
* The APK, rebuilt for arm64-v8a, was installed with `adb install`. 2.4 GB of assets were pushed to the app folder.
* `tools/check_android_game.py -s <phone> --audit-only` walked the normal launcher: title → setup → Begin Battle → HUD. It also covered the Idle-finder close-up with wheel zoom, the build tray, sending a peasant into the Dragon Dojo and selecting the Dojo with its training panel, and pause and resume. It wrote `generated/visual-audit/01`–`07`.
* `tools/check_android_game.py -s <phone> --skip-audit --speed 8` passed every touch check: Army finder, one-finger marquee, portrait focus, smart tap, Stop, Run, the Orders drawer and Guard, Attack-Move, control group long-press and tap, Idle finder, build tray and placement ghost, minimap jump, and pause and resume.
* The unattended match ended with Serpent beating Dragon at 19.7 simulated minutes, kills 19 / 50. Audio decoded 58 clips and played 2,444 on an open output device. Over 30 frame windows the median was 60.4 FPS and the minimum 54.2, with 8× simulation.
* The match loaded in 1.4–2.4 s.
* `08-victory-screen.png` shows the Defeat variant, because the player side lost. The Victory variant (winner star) was not captured.

Next steps:
* Capture the Victory variant.
* Show the Dojo recipe row in tighter cards.
* Use `ShadowShape` / `ShadowLength` for prop shadows.
* Effect emitters (fireflies, butterflies).
* Wolf construction and ruins attachment states.

## Unit heads and weapons, animation timing, melee against buildings, 2026-11-28

### Fixes
* **Missing heads, hands and weapons.** Unit bodies leave out the head, forearms, hands and calves, and every hat, weapon and carried item is a rigid attachment. `ModelLibrary::attach` now decodes the descriptor's attachment records: parent bone, own-skeleton flag, pivot bone, initial-attachment flag. It places each piece with the LSK bind pose and skins it to its parent bone; docs/MODELS.md has the details.
  * Peasants show the bucket only while fetching water and the rice pack only while carrying rice. Their sickle moves to the belt while the rice pack is in hand.
  * `W_Hurler` falls back to its matching `_LP` mesh/weight pair, so it is skinned with head and weapon.
  * `check_models`: 0 warnings.
  * Contact sheets for every unit and Zen Master in all four clans (Dragon 19, Serpent 21, Lotus 21, Wolf 18) are in the ignored `generated/model-audit/`. Each shows its head and its weapons or items.
* **Animation timing.** Clip durations are real seconds (frames at 30 fps, keys normalised 0–1), so per-clip playback was already right. Three fixes:
  * The animation clock now advances with the simulation speed. At 6–8× it ran at 1×, so units glided while barely moving their legs.
  * Walk and run clips are scaled by the terrain speed factor, so feet follow the ground.
  * Long attack clips are fitted into the sim's 0.9 s swing window instead of being cut halfway: the Spearman's swing is 1.93 s.

  `Battle_Realms_F.exe` has a user `GameSpeed` setting (a 0–10 value, also sent to multiplayer games as `sgamespeed`). Its mapping to the tick rate is not decoded, so no faster default is assumed. The `*TimeScaleMultiplier` strings belong to Battle Gear abilities (Data_Abilities), not to a global rate.
* **Unit scale.** The workbook has no model scale, so models stay 1:1, the PC proportion (peasant 2.0–2.3 u, Peasant Hut 5.0 u, Dojo 5.5 u). Phones now start the camera closer: about 4.2 u of half-height per inch of screen height, clamped to 9–15 u.
* **Build tray.** The unit card and portrait grid are hidden while the tray is open, so no building button is covered.
* **Melee units never hit buildings.** Units stopped short of the approach point while range was measured to the footprint edge, so 0.5 u swords never swung. The new rule is in docs/SIMULATION.md. `check_match <game> melee` passes (a Swordsman destroys a 650 hp hut in 165 s), and the same test fails on the old rule.

### Checks
Host, all passing:
* `check_models` and `check_skirmish --verify-multiplayer`;
* `check_rules` and `check_sound`;
* `check_match` scenario, melee, `crash 12`, and a full 1v1 (Dragon won at 21.4 min);
* 18 Python tests.

Phone (`SS7TX4VWVCZ9ZLVW`):
* The arm64-v8a APK built and installed. At first the USB link kept dropping (adb `waiting for device`, truncated `screencap` streams). Once it held, `check_android_game.py --audit-only` passed end to end.
* The match loaded from the native menus in 1.96 s at 60 FPS.
* The run captured fresh `generated/visual-audit/03-ingame-hud.png` (closer default camera, peasants with heads and hats), `04-unit-closeup.png` (hats and sickles in hand) and `05-build-tray.png` (tray unobstructed, unit card hidden).
* It also recaptured 01, 02, 06 and 07.

## Complete port: PC-accurate models/shaders, full HUD & menus, 2–8P Skirmish, Campaigns, LAN & bundled APK, 2026-11-28

### In-APK complete game bundling
* `GameFolder.java`, `LibraryActivity.java`, `MapActivity.java`, and `app/src/main/cpp/platform.hpp` support `BUNDLED` assets under `assets/game/` via `AssetManager.openFd` + `funopen64`/`pread64` zero-copy sub-file streaming (`fileFromRange`), with no folder picker or disk extraction required on launch.
* `app/build.gradle` (`noCompress` for `.h2o/.H2O/.xlsx/.tts/.ini/.wbr/.dll`, `-PbundleGameFiles=true`), `app/gradle.properties` (`-Xmx4096m`), and `tools/build_android.py --bundle` stage all 123 Battle Realms game files (`2,500.35 MiB`) uncompressed into the gitignored `build/bundled-assets/game/` directory and package them into `BattleRealms-debug.apk`.

### PC-accurate 3D models, attachments & team-color mask rendering
Verified against `Battle_Realms_F.exe` (`game.asm`):
* `engine/models.cpp`:
  * Fixed attachment placement to use `rig.bind[rec->parent]` (fixes Master Warlock, Hurler, Garrin, Powder Keg Cannoneer, Monk).
  * Decoded the LMD `bs1` LOD visibility bitset after `f[0..10]` and filtered attachments by active LOD bit (`1u` for `_HP`, `2u` for base), removing duplicate heads/limbs on `_HP` units (Chemist, Geisha, Longtooth, Necromancer, etc.).
  * Removed the heuristic `bindSpace` centroid override (fixes Longtooth spike and Serpent Cannoneer back banner).
  * Parented secondary root bones (`parent < 0 && i > 0`) to bone `0` (matching `sub_644333`) and hid idle-disabled combat attachments (`_rocket_hand`, `s_raider_torch`, `w_ballistaman_bolt`).
  * Added full-path `byPath_` lookup before basename fallback, mounted/special animation clips (`MntIdle`, `MntWalk`, `MntRun`, `MntMelee`, `MntMissile`, `Special`), team-color mask loading (`loadMask`), and `*_Damaged.tga` building textures.
* `engine/catalog.cpp` & `engine/renderer.cpp`:
  * Loaded `Models.H2O/TEXTURE/MASK_TEXTURES/*.tga` (`MaskTextureName_HighLOD`/`MaskTextureName`, `TeamTextureMaskNormal`/`TeamTextureMaskDamaged`) and implemented the PC multitexture mask modulation (`sub_679605`) on texture unit 3 instead of a uniform rim-light wash.
  * Fixed the inverted `view` vector sign (`-basis.zw * 0.76837491`), upgraded to 3-point lighting, and enabled damaged building texture/mask swapping at ≤50% HP.

### Complete gameplay mechanics (2–8P Skirmish, Horses, Towers, Battle Gear, Techniques & Magic)
* `engine/landscape.cpp` & `engine/scene.hpp`: Added `Map::maxPlayers`, `Map::Waypoint`, and `Map::findSpawns` parsing 40-byte `STATIC_OBJECT_SPAWNPOINT` records (recovers 13 spawns / 6 wild horses on Crescent Island and 316 horse herds across 97 maps).
* `engine/rules.cpp`, `engine/catalog.cpp`, `engine/sim.cpp`, `engine/ai.cpp`:
  * Full 2–8 player `MatchSetup::slots` with team alliances, 8 `Data_TeamColors`, Fog of War toggle, team victory detection, multi-player/ally-aware AI, and deterministic `World::stateHash()`.
  * Fixed all 10 Serpent Metal Shop battle gears (`SERPENT_METAL_WORKS` → `BUILDING_S_METALSHOP`), Lotus Brothers/Eat Peasant (`BUILDING_L_BROTHERSCRYPT`), Lotus ThirdTrain (`BUILDING_L_TRAININGYARD`), Wolf Druidess Blessing (`BUILDING_W_CAIRN`), and all 21 Keep Zen Masters' `DefaultBattleGear` + multi-ability `Entity::gearAbilities` + `SelectAbility`.
  * Loaded 72 `Data_Techniques` (`AssociatedBuilding`, `Cost`, `Time`, `Portrait`) with `BuyTechnique`.
  * Implemented wild horse spawning/fleeing, `TameHorse`, `MountHorse`, `Dismount`, Stables `storedHorses`, Watchtower `Garrison`/`Ungarrison`/`TowerPower` (+5 elevation/range, `FallDamage` on destruction), Town Square WotW `UpgradeBuilding`, building docking (Dragon Monument, Warlock Tower → Master Warlock, Necromancer Throne → Necromancer), `Demolish`, auto-healing Healers, timed `StatusEffect`s (`CreateMagicAtTarget`), and persistent `MagicZone`s (`MagicObject`).

### Campaigns & LAN Multiplayer
* `engine/campaign.hpp/.cpp`: Loads `Levels/Levels_Single.H2O`, `.lte` objectives/subtitles, and spoken dialogue cues (`Sound/Dialogue/*.H2O` via `Audio::dialogue()`) for **Kenji's Journey (Dragon — 12 chapters)**, **Kenji's Journey (Serpent — 8 chapters)** with Ch. 1A alignment choice, **Winter of the Wolf (11 chapters)**, and **Tutorials (4 chapters)**.
* `engine/net.hpp/.cpp`: Local-network multiplayer with UDP broadcast discovery (port `27960`), direct IP join, TCP 2–8 player lobby sync (port `27961`), and deterministic lockstep simulation (`kLockstepInterval = 3` turns + `stateHash` desync detection). Added `INTERNET`, `ACCESS_NETWORK_STATE`, `ACCESS_WIFI_STATE`, and `CHANGE_WIFI_MULTICAST_STATE` to `AndroidManifest.xml`.

### HUD, icon & menu overhaul
* `app/src/main/cpp/menu.cpp`, `chrome.cpp`, `game.cpp`:
  * Complete native Main Menu: **Campaign**, **Skirmish** (2–8P slots, Clan/Team/Town/Fog), **LAN Multiplayer** (discovery + direct IP keypad + Lobby), **Options**, **Quit**.
  * Fixed `buildable()` (restored all 4 WotW buildings; filtered out Rice Fields and 10 Serpent Reserved dummy entries), replaced transparent `Console_Progress_Bar_Empty` with `Console_Meter_Large`/`Console_Meter_Full` + `Console_Progress_Bar_Cover`, matched clan Silver icons for Lotus/Wolf, replaced Run's Haste icon with `Serpent_Button_Hobnailed_Boots`, fixed Yin/Yang socket alignment and square crest bezel, framed the bottom-right command cluster in clan console art, fixed Dojo recipe overflow, and added Build tray names/prereq messages plus Dismount, Ungarrison, TowerPower, Upgrade, Techniques, Demolish, Campaign objectives/dialogue/alignment UI, mounted horse rendering, building fire/smoke FX, and magic zone visuals.

### Verification
* Host checks (all passing):
  * `check_models`: 0 warnings, 8,183 props / 147 kinds, 58 portraits, 100 building icons, 131 gear buttons, all Wolf buildings assembled.
  * `check_rules` (155 units, 111 buildings, 58 training paths, 34 production slots, 132 battle gear entries) & `check_sound` (57/58 clan units voiced, 74 sound members).
  * `check_match scenario`, `check_match melee`, `check_match crash 12` (12/12 seeds to victory, 0 repairs).
  * `check_skirmish --verify-multiplayer` (97 maps, 435 authored starts, 15,736 rice placements).
  * `check_features`: `serpent_metalshop=10`, `heroes_with_gear=21`, `techniques=72`, 4P multiplayer (`wild_horses=6`, `spawns=13`), determinism, campaigns (`4` campaigns, `51` `.lte` goals), and TCP LAN loopback lockstep (`slot=1 synced=1`).
  * `model_audit.py --groups dragon-units,lotus-units,serpent-units,wolf-units`: all 79 units rendered cleanly and visually inspected in `generated/model-audit/`.
  * 18 Phase 1 Python unit tests (`Ran 18 tests in 6.026s — OK`).
* Android ARM64 bundled APK (`app/build/outputs/apk/debug/BattleRealms-debug.apk`):
  * Built cleanly with NDK r28c (`arm64-v8a`), size `2,505.77 MiB`.
  * `apksigner verify --verbose`: passed APK Signature Scheme v2.
  * Verified `123` `assets/game/*` entries (`2,500.35 MiB`), `0` compressed (`ZIP_STORED`), and ELF64 AArch64 (`machine=183`) for both `libmain.so` and `libSDL2.so`.
  * No physical Android device was connected via ADB at build completion (`adb devices` empty); ready to install directly onto an ARM64 Android phone/tablet with `adb install BattleRealms-debug.apk`.
