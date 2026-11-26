# Balance workbook

From the game directory run `python -B android_port/tools/workbook.py` to produce `android_port/generated/balance.json`. The converter uses the Python standard library. The workbook is opened read-only and the output is replaced atomically. The installation tested has workbook SHA-256 `d2f3ecb1eea5d1713beceda84331064f895e035e1521cd78734c06a18b57545a`.

The `sheets` object maps all 201 worksheet names to records in worksheet order, totaling 31,132 data rows. Each record uses the original column names. The reader joins the sheet relationship ID to its OOXML part, resolves shared string indices, matches sparse cells by column address, and preserves numeric values including negative sentinels. Blank cells are omitted. Three worksheets contain no records. The source uses integer and floating-point cells and shared strings, with zero formula cells.

| Export | Source and keys | Rows |
| --- | --- | ---: |
| `sheets.Data_Clans` | `Type` joins to `Enum_ClanType.Code` | 6 |
| `sheets.Data_Units` | `Type` joins to `Enum_UnitType.Code`. Includes campaign variants and reserved entries. | 155 |
| `sheets.Data_Buildings` | `Type` joins to `Enum_BuildingType.Code` | 111 |
| `sheets.Data_BattleGear` | `Type` joins to `Data_UnitAndBattleGear.BattleGearType`. Ability, acquisition and resource costs are separate columns. | 132 |
| `training_paths` | One record per occupied `UnitInN`, `UnitOutN` pair on a building. IDs refer directly to `Data_Units.Type`. | 58 |
| `building_production` | One record per building slot with `UnitInN = -1` and a valid output unit. Includes peasants, horses and keep summons. | 34 |
| `zen_masters` | Units produced by the four playable clan keeps. The summoning clan comes from the keep, while each unit retains its workbook clan in `Data_Units`. Campaign-only heroes remain available in the unit table. | 21 |
| `tech_costs` | `(sheet, type)` identifies a technique or upgrade. Columns retain the source building, cost, YangNeeded flag and time. | 142 |

Building slots are numbered 1 through 6 in this workbook. For example, the Dragon Dojo's first pair changes unit type 5 into 8, and the Dragon Target Range accepts 8 to produce 2. Training rate and time are retained per slot. Unit and building resource costs remain at their respective source rows until runtime charging rules are verified. The workbook's time and fatigue fields alone do not establish simulation tick units.

Run `python -B -m unittest discover -s android_port/tests -p test_workbook.py -v` from the game directory to validate real unit stats, two linked training steps, keep summons, cost joins, JSON round-trip and identical bytes from two independent imports.
