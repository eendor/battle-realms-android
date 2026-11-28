# Models and animation

The read-only reference parsers are in tools/models.py. Model coordinates in the Dragon assets have Z as the vertical axis. Numeric fields are little-endian. A tagged string either has tag 1 for an empty field or tag 0 followed by a u32 UTF-16LE count including the terminator.

* LMS v1 starts with a u32 version, two tagged strings for source mesh and material, and eleven u32s. Header words 1 through 6 (zero-based) give triangle count, draw vertices, positions, normals, colors and UVs. Arrays contain 3*f32 positions, 3*f32 normals, 4*f32 plus u32 per color, and 2*f32 per UV. Each triangle is three u16 draw indices. Four u32 index arrays of draw-vertex length map to the position, normal, color and UV pools. Subsequent LMS animation/auxiliary data remain outside the draw-geometry parser.
* LWT v1 contains u32 position, influence and bone counts after its u32 version. Each position indexes a span (u32 first, count) into a pool of (u32 bone index, f32 weight) records. Each bone has a 3*f32 bind offset. The three tested Dragon units' span counts equal their LMS position counts, and weights sum to one.
* LSK v101 contains four u32 header fields after the version (bone, child, clip counts and an additional word). The child-index array precedes per-bone arrays of 3*f32 rest offsets, 3*f32 world offsets and 4*f32 orientations. Each bone has a tagged name, u32 flags, i32 parent and two u32 child range fields. Each clip has a tagged name and f32 duration, followed by one track per bone. A track starts with u32 key count, translation-present and rotation-present. Arrays follow in time, translation, rotation order. Key times are f32, translations are triples and quaternions four floats.
* LMD descriptors contain resource paths for mesh LODs, weights, skeletons and textures, and separately enumerate state and attachment commands. The viewer's resource set must be checked against actual named references. Full LMD command execution remains open.

Installed Peasant, Archer and Spearman files have distinct Idle and Walk tracks. The two static building meshes read by the Skirmish fixture are D_Dojo_Building and D_PeasantHut_Building. Native rendering and on-device animation are separate Phase 2 checks.

For the three viewer units, key times run from 0 to 1. The clip duration is measured in seconds. For example, Dragon Peasant Idle lasts 2.033333 seconds and Dragon Chemist Walk lasts 0.833333 seconds. The engine divides elapsed clip time by duration before sampling. The Peasant, Archer and Chemist high-detail rigs have 19, 19 and 27 bones respectively, with up to three nonzero influences per position. The device renderer sends the sampled bone transforms to the vertex shader. The CPU path accepts larger influence counts.

## Nested building descriptors, renamed textures and the rice crop

`ModelLibrary::load` (engine/models.cpp) now follows a nested `*_Building.lmd` named inside a building descriptor. Several Serpent meshes don't share their descriptor's stem:

| Descriptor | Nested descriptor | Mesh it names |
| --- | --- | --- |
| `S_AssassinsDen.lmd` | `S_AssassinsDen_Building.lmd` | `S_Assassin_Den_Building.lms` |
| `S_MetalShop.lmd` | `S_MetalShop_Building.lmd` | `S_MetalShop_Buildling.lms` (sic) |
| `S_SharpShooterGuild.lmd` | `S_SharpShooter_Building.lmd` | `S_SharpShooter_Building.lms` |

When a mesh material names a texture that isn't in the archive (`S_BathHouse_new.mat`, `S_Necromancer.mat`), the loader uses the first non-`_Damaged` texture the descriptor lists, here `S_BathHouse.tga` and `S_NecromancerThrone.tga`.

The game has no rice-plant mesh. `Battle_Realms_F.exe` loads `\Textures\Rice.uva` and `\Textures\Snow_Rice.uva` into `RiceMaterial` and `SnowyRiceMaterial` (strings at 0x3a3ce0–0x3a3d1c, next to "Rice Model Initialization Failed"). `Textures.H2O/World/Rice.UVA` describes `Rice.tga`, a 512 × 512 sprite sheet with three growth frames in two columns; each frame covers 0.4375 × 0.4766 of the sheet. `riceModel` (engine/interface.cpp) builds the crop from frame 0 as three crossed, alpha-tested quads, about one tile wide. Workbook rice-field buildings (`*_RICEFIELD`) have no descriptor, so `Catalog::measure` skips them. The game draws them as a tilled patch under the crop sprites.

`check_models <game>` loads every unit and building for Dragon, Lotus, Serpent and Wolf and requires the five Serpent buildings to be textured. It also builds the rice sprite and resolves every portrait, building icon and gear button the HUD uses. Current result:
* 58 unit portraits, 100 building icons and 131 gear buttons resolved;
* no model warnings for any of the four clans;
* all Wolf buildings assembled;
* all map prop kinds resolved.

### Wolf building assemblies

A Wolf building descriptor such as `W_Keep.lmd` names no mesh of its own. It lists a building skeleton (`W_Keep.lsk`), animation-state names (`BLDGANIMSTATE_CONSTRUCTION`, `_DESTRUCTION`, `_RUINS`) and attachment records. Each attachment record is a `0x67` tag, a counted UTF-16 path to a nested descriptor and fixed fields. Two kinds of nested descriptor appear:
* Pieces in the building's own folder, for example `MODEL\Wolf_Buildings\W_Keep_Building01.lmd` … `04.lmd`. Each names one mesh (`W_Keep_Building0N.lms`) and one texture sheet (`w_texturesheet_0N.tga`).
* `MODEL\Wolf_Buildings\GENERIC\W_Const_*` and `W_Ruins_*`. These are construction scaffolding and ruins attachments that the state script toggles with `EnableAttachment(n)` / `DisableAttachment(n)`.

Proven on all 14 Wolf buildings:
* Every non-GENERIC piece's mesh is authored in the building's shared model space. For example, the four keep pieces all lie within x −6.1…6.1, y −7.5…5.1, and the roof piece sits at z 6.2–7.2.
* Placing the pieces at identity reproduces the building.

`ModelLibrary::assemble` merges the non-GENERIC pieces into one vertex and index buffer, and records a `Model::Part` (index range plus texture) for each piece. The renderer binds each part's sheet. A piece whose material is a `_damaged` sheet (`W_Shalery_Building_04`) uses the clean sheet. `W_Forest_Temple` has a single `_Building` piece and loads through the nested-descriptor path.

Not used yet: the attachment records' bone indices and the construction and ruins states.

`check_models` now requires every Wolf building to assemble with textured pieces. The Keep has 4 pieces and 754 vertices, the Quarry 5 pieces, and the Town Square 2. The contact sheet `generated/model-audit/wolf-buildings.png` shows the assembled meshes.

### Map props

World-object descriptors often name a mesh that does not match their stem (`Tree01.lmd` → `Mesh\WorldObjects\Flora\Flora_Tree1.lms`). The loader also tries every mesh a descriptor lists. The map record format and the kind → model chain are in docs/LEVELS.md. All 147 object kinds placed on the 97 multiplayer maps resolve: 97 to meshes, and 50 to effect emitters or creature spawns with no static mesh.

Known gaps:
* `W_HURLER` has an incompatible LSK.
* Three workbook button records are absent from Interface.H2O: `Lotus_Button_Cultivated_Rice_Field`, `Wolf_Button_Cultivated_Rice_Field` and `Lotus_Button_Absorption`.
