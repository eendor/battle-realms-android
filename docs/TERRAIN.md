# Terrain resources

A version-4 TTS starts with u32 version and u32 tileset index followed by the counted wide tileset name. A u32 material count precedes each material's counted display label, one ASCII symbol, counted composition name, u32 kind and u32 color. A u32 group count and counted group names end the file. All byte counts are checked in tools/landscape.py. The corresponding NAME_Medium.H2O contains named TGA images referenced by SAM/BRE tile indices. Normalize Windows separators and case on lookup.

WBR editor brushes start with a u32 count. Each brush uses u32 index, width and height, f32 parameter, u32 toggle, two more f32 parameters, u32 parameter and one counted wide label. The remaining parameter meanings are unresolved. WBR data are editor settings. Map geometry comes from the level grid.
