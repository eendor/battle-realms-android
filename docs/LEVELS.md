# Multiplayer level format

The map viewer reads Levels/Levels_Multi.H2O. Its 97 SAM and BRE members use the same terrain section layout in tools/landscape.py. All pass CRC, dimension and texture-index checks. A counted string here consists of a zero tag byte, a little-endian u32 count, and count UTF-16LE code units including the terminator when present.

A binary32 version (0.68 or 0.70) precedes two counted strings for name and description, six u32 fields and a u16. The player count is the third u32. Installed maps have a 128 by 128 two-byte preview. A version-1 texture directory follows, with a byte count and an H2O string table of terrain-relative paths. Then come a version-1 tileset name, version-2 lighting record (nine binary32 and three u32 fields), an optional water table (presence flag, count, u32 ID and f32 elevation per entry), and 40 bytes of environment settings (44 for 0.70). The grid begins with three u32 values, including width and height, then a CRC-checked DCL block.

Each row-major terrain sample occupies exactly 21 bytes, without alignment padding. Offsets 0, 4, 8, 9, 10, 14, 18, 19 and 20 hold f32 elevation, u32, u8, u8, i32 texture index, u32 water ID, u8, u8 and u8 respectively. Texture index -1 is a sentinel. Upper flag bits and tile orientation need further verification. After the grid, the parser consumes the object-name directory and fixed 72-byte player records.

The player start section contains a little-endian u32 version of 1, a u32 count equal to the header player count and one 20-byte record per player. At offsets 0, 4 and 8 are f32 world X, Y and Z. Offsets 12 and 16 are a u32 object-name index and a u32 slot. The indexed name must equal `Team_Start_Point_<slot>`. Slot numbers can have gaps. Until the intervening object sections are decoded, both parsers locate this section by scanning the bounded remaining member for a unique sequence that validates every record.

The C++ and Python checks recover 435 authored starts across all 97 multiplayer maps. For each start, dividing X and Y by 2 gives grid coordinates. With fractional coordinates u and v, the terrain triangle changes at u + v = 1. Linear interpolation gives the marker's Z minus 0.5 world units within 0.0001. The renderer uses this same scale and diagonal. Resource placements and mission triggers still require further analysis.

The native reader also recovers 15,736 rice placements across all 97 maps. A version-1 section starts with u32 version and count. Each 60-byte entry holds four floats at 0, world XYZ at 16, a u32 at 28, object-name indices at 32 and 36, a u32 at 40, an adjacent XYZ at 44 and a u32 terrain cell at 56. The object type is `OBJECT_STATIC_RICEWILD`. The cell matches floor(X/2) + (width - 1) × floor(Y/2) for every record. Checking this relation disambiguates the section on Arborlake Ruins. Crescent Island has 32 rice placements. The purpose of the adjacent position is still under investigation.

Crescent Island has a 65 by 65 grid, 109 tile names and two water elevations. Its referenced tiles resolve case-insensitively to Grasslands_Medium.H2O. WorldMaster's file-enumeration xrefs are documented in re/IDA.md.

## Map preview

The `128*128*2` bytes after the header are a 128 × 128 preview in RGB565, rows top to bottom. Decoded as 565, Crescent Island shows its earth-toned crescent on blue water. Decoded as X1R5G5B5, it is wrong (oversaturated green). `parseMap` keeps it in `Map::preview`, and the native setup screen shows it.

## Placed static objects (trees, rocks, ruins, effects)

After the player records, static objects are stored in version-1 sections: u32 version 1, u32 count, then count 56-byte records:

| Offset | Type | Meaning |
| --- | --- | --- |
| 0 | 4 × f32 | rotation quaternion (w, x, y, z) |
| 16 | 3 × f32 | world X, Y, Z |
| 28 | u32 | unknown |
| 32 | u32 | kind: object-name index, for example `STATIC_OBJECT_FLORA_TREE1` |
| 36 | u32 | label: object-name index, for example `Tree 1` |
| 40 | u32 | unknown |
| 44 | 3 × f32 | X, Y, Z scale |

`findProps` accepts a section only when every record passes all of these checks:
* a unit quaternion;
* an on-map position;
* in-range name indices;
* a scale between 0.05 and 20.

Results across the 97 maps:
* 8,183 records.
* Only quaternion components 0 and 3 are ever nonzero. Component 3 is exactly zero on 3,955 records (identity), and component 0 never is. The records are therefore pure yaw rotations about the vertical axis, yaw = 2·atan2(z, w).
* Crescent Island has three sections: 22 ruins and stones, 32 trees and rocks, and 11 effect emitters.

### Kind to model

The model for a kind name comes from the workbook:
1. `Enum_StaticObjectType` (or `Enum_ObjectType`) code →
2. `Data_StaticObjects` (or `Data_Objects`) `ModelType` →
3. `Data_Models` `FileName`.

For example:
* `STATIC_OBJECT_FLORA_TREE1` → code 30 → model 239 → `Tree01.lmd`;
* `OBJECT_STONE_HEAD` → code 31 → model 305 → `RUINS_STONE_HEAD.lmd`.

Kinds without a model are effect emitters (`EFFECT_FIREFLY`, `EFFECT_BUTTERFLY`) and creature spawns. The app skips them with no warning. `check_models` resolves all 147 placed kinds. `Data_StaticObjects` also carries `ShadowShape`, `ShadowLength` and `IsTree`, which are not used yet.

