# Interface resource layouts

All integers and floats below are little-endian. The tools consume every byte of each supported member and verify the H2O CRC before interpreting it. Counts refer to the installed Effects, Interface and Interface_Text archives. Read the resources with `tools/interface_assets.py`.

**Counted strings.** Every string read by these parsers has a zero tag byte followed by a 32-bit count of UTF-16 code units. With a positive count the stored data ends in a 16-bit zero and the count includes that terminator. An empty field may use zero length. Subsequent fields begin immediately, even on odd offsets.

**UVA atlas descriptors.** The 52-byte common prefix has a u32 version at 0, two u32 values at 4 and 8 consistent with frame count and atlas columns, 16 bytes of settings at 12, a float interval at 28, four floats at 32 for the initial UV rectangle (origin and size), and a u32 mode at 48. Version 1 ends there. Version 2 appends one counted texture filename. Version 3 appends that filename and another u32. The intended meanings of individual settings flags and the version-3 tail are under investigation. All 1,145 members consumed exactly, including 28 version-1 files.

**LCR cursor descriptors.** A u32 version of 1, four floats, then a counted UVA filename exactly account for each of the 157 cursor files. The floats are preserved in disk order pending confirmation of hotspot and size semantics.

**Localization tables.** All 324 LT language files use a u32 version of 1 followed by a u32 record count. Each record consists of a u32 text ID and a counted string. The 52,166 records include Latin, Cyrillic and Thai text and other scripts. Keys are unique within each file. The language-specific extensions found are LTC, LTE, LTF, LTG, LTI, LTL, LTP, LTB, LTR, LTS, LTT and LTV.

**LFR font.** The prefix consists of u32 version 1, two f32 metrics and a u32 size count. Each size descriptor starts with u32 size, f32 atlas-space height, u32 page count, one counted texture filename per page and u32 glyph count. Each 20-byte glyph contains u16 page index, u16 character code and four f32 values consistent with pixel width, atlas-space width, U and V. All 13 sizes have 452 glyphs. Every page index is in bounds and every named page exists in the same archive.

**KEY bindings.** The one KEY member consists of a u32 count followed by 158 12-byte records of three u32s. Hardware key and command mapping require corroboration before using these values in the touch HUD.
