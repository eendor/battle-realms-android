# Local IDA Pro 9.5 evidence

Both original executables were opened through headless idat.exe. Local game.i64 and worldmaster.i64, logs and full assembly listings are ignored by Git. idalib scripts tools/worldmaster_xrefs.py and tools/interface_xrefs.py open these analysis databases to locate resource-name cross references. Local decompilation output stays in docs/re.

| Binary | EA | Observation |
| --- | --- | --- |
| Battle_Realms_F.exe | 0x4C052B | Initialization calls 0x68ED2D for the named Levels_Multi.H2O archive and stores the return value at 0x7DCC24. Adjacent calls open Models, Effects, Textures and Interface archives. |
| Battle_Realms_F.exe | 0x4ECBCE | Use of console guard UVA in function 0x4EC96E. |
| Battle_Realms_F.exe | 0x4C192F | Particle_System_Material xref in 0x4C18FA. |
| WorldMaster.exe | 0x4FB5CF, 0x4FB5E0 | File enumeration passes SAM/BRE masks to 0x4B80D5. |
| WorldMaster.exe | 0x523FE3 | Terrain set enumeration passes the TTS mask and callback 0x524201. |
| WorldMaster.exe | 0x52E3FF | Save dialog dispatches the chosen SAM path to 0x530B74. |
| WorldMaster.exe | 0x4DBD73 | Builds the `Team_Start_Point_%d` name from the player slot, sets the editor object's slot at +0x150 and adds the marker's vertical offset when placing it. |
| WorldMaster.exe | 0x51993B | Constructor installs the EditorStartPoint vtable in a 0x154-byte editor object. |
| WorldMaster.exe | 0x52CC04 | Restores those objects from 0x14-byte map records. It resolves the index at record offset 12 through the name table, copies the three coordinate words at offset 0 to object +8 and assigns the slot at offset 16 to object +0x150. |

The matching on-disk record follows two u32 fields for section version and record count.

```cpp
struct TeamStart {
    float x, y, z;
    uint32_t name_index;
    uint32_t slot;
};
static_assert(sizeof(TeamStart) == 20);
static_assert(offsetof(TeamStart, name_index) == 12);
static_assert(offsetof(TeamStart, slot) == 16);
```

These addresses identify call paths. The packed field layouts and checks obtained from the installation are documented in ASSETS.md, INTERFACE.md, ../LEVELS.md, ../MODELS.md and ../TERRAIN.md. Unknown words remain labeled by width. Campaign DLL control flow is deferred.
