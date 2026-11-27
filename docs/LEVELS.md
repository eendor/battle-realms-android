# Multiplayer level format

The map viewer reads Levels/Levels_Multi.H2O. Its 97 SAM and BRE members use the same terrain section layout in tools/landscape.py. All pass CRC, dimension and texture-index checks. A counted string here consists of a zero tag byte, a little-endian u32 count, and count UTF-16LE code units including the terminator when present.

A binary32 version (0.68 or 0.70) precedes two counted strings for name and description, six u32 fields and a u16. The player count is the third u32. Installed maps have a 128 by 128 two-byte preview. A version-1 texture directory follows, with a byte count and an H2O string table of terrain-relative paths. Then come a version-1 tileset name, version-2 lighting record (nine binary32 and three u32 fields), an optional water table (presence flag, count, u32 ID and f32 elevation per entry), and 40 bytes of environment settings (44 for 0.70). The grid begins with three u32 values, including width and height, then a CRC-checked DCL block.

Each row-major terrain sample occupies exactly 21 bytes, without alignment padding. Offsets 0, 4, 8, 9, 10, 14, 18, 19 and 20 hold f32 elevation, u32, u8, u8, i32 texture index, u32 water ID, u8, u8 and u8 respectively. Texture index -1 is a sentinel. Upper flag bits and tile orientation need further verification. After the grid, the parser consumes the object-name directory and fixed 72-byte player records.

The player start section contains a little-endian u32 version of 1, a u32 count equal to the header player count and one 20-byte record per player. At offsets 0, 4 and 8 are f32 world X, Y and Z. Offsets 12 and 16 are a u32 object-name index and a u32 slot. The indexed name must equal `Team_Start_Point_<slot>`. Slot numbers can have gaps. Until the intervening object sections are decoded, both parsers locate this section by scanning the bounded remaining member for a unique sequence that validates every record.

The C++ and Python checks recover 435 authored starts across all 97 multiplayer maps. For each start, dividing X and Y by 2 gives grid coordinates. With fractional coordinates u and v, the terrain triangle changes at u + v = 1. Linear interpolation gives the marker's Z minus 0.5 world units within 0.0001. The renderer uses this same scale and diagonal. Resource placements and mission triggers still require further analysis.

Crescent Island has a 65 by 65 grid, 109 tile names and two water elevations. Its referenced tiles resolve case-insensitively to Grasslands_Medium.H2O. WorldMaster's file-enumeration xrefs are documented in re/IDA.md.
