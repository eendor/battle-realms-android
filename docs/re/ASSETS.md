# Asset inventory and archive index

Run python tools/build_codec.py and python tools/inventory.py from android_port. The latter opens each input read-only, expands every H2O member and records path, extension, size, checksum field and first 16 bytes under generated/inventory.json. The generated file contains installation-specific metadata. The only zero-length entry is a debug text inside Interface.H2O. Every nonempty member passed CRC-32 validation.

| Folder | Loose files | Observed containers or loose types |
| --- | ---: | --- |
| Models | 1 | Models.H2O, meshes, model descriptors, skeletons, weights, textures |
| Textures | 1 | Textures.H2O, TGA and UVA |
| Terrain | 8 | Four TTS definitions and four H2O terrain tile archives |
| Levels | 4 | Two WBR brush sets, 97 multiplayer and 59 campaign archive members |
| Effects | 1 | Effects.H2O, LFX and atlas/texture resources |
| Interface | 2 | UI and localized text archives |
| Sound | 14 | Music, SFX, speech and localized dialogue archives |
| Scripts | 67 | i386 PE32 DLLs with Event, Abort, Setup and Skip exports |
| AIProfiles | 23 | INI files each containing AIPlayerSettings, Name and 11 integer parameters |

The 25 archives have 39,145 members spanning 42 extensions. The workbook is inventoried separately in WORKBOOK.md. TGA files contain image type, dimensions, depth and descriptor in an 18-byte header. WAV readers locate the RIFF WAVE fmt and data chunks. Music and unit speech samples use MS ADPCM. Profile keys include Aggressiveness, Attention_Span and Horse_Usage. The files do not contain build orders. The map viewer can import the data independently of mission DLLs. LFX emitters, desktop interface layout commands, LMD event commands, and the map object/trigger tail still require semantic analysis.

## H2O v7 disk layout

All offsets are bytes. All fields are little-endian. Exact disk readers are in tools/h2o.py.

1. The 481-byte ASCII banner ends in 0x1A. A 32-byte header follows with four u32 fields and two u64 lengths. The first two u32s are version and file count.
2. Two copies of the array of 40-byte file records follow. Byte offsets are 0 storage flag (u32), 4 directory index (i32, -1 for root), 8 name index (u32), 12 raw length, 16 stored length, 20 unknown u32, 24 absolute file offset (u64), 32 CRC-32 and 36 unknown u32.
3. Four blocks contain two copies each of directories and leaf names. Each block starts with u32 stored bytes, u32 raw bytes and u32 CRC of the decoded bytes. Unequal lengths identify PKWARE DCL compression. The decoded table starts with u32 string count and u32 total table bytes, then NUL-terminated UTF-16LE strings. Two directory counts and eight bytes per directory precede file data.
4. A member with flag 0 consists of raw bytes. With flag 1 its offset points at a 12-byte block header followed by stored bytes. The empty POSEDEBUG.TXT entry occupies only a header with stale compressed length and checksum fields.

The decoder uses Mark Adler's blast implementation from zlib 1.3.1. The original source and license are in tools/vendor/blast.
