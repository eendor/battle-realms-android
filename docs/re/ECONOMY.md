# Skirmish economy evidence

The unpacked balance workbook and both Windows IDA databases remain in the local installation. The addresses below refer to Battle_Realms_F.exe. The engine uses the workbook supplied through the Android folder grant.

| Game routine | Verified behavior |
| --- | --- |
| 0x61F831 | Loads clan fields including PeasantMaxRiceCapacity at record offset 0x0c, PeasantMaxWaterCapacity at 0x10, MinTimeToCreatePeasant at 0x6c, MaxTimeToCreatePeasant at 0x70 and FastUnitPercent at 0x80. |
| 0x580253 | Multiplies the clan's two peasant creation times by 1000. For an uncapped player, the fast threshold is the truncated population cap times FastUnitPercent, minus one. Above that threshold the normalized population term divides by 40 minus the threshold. For each additional hut the cubic weight increases by one tenth of its remaining distance to one. The scheduled delay interpolates from the minimum to maximum using the weighted linear and cubic terms. There is a separate AI-dependent adjustment before this calculation. |
| 0x5E9C62 and 0x5E8D7C | Test carried rice and water respectively against 1000 times the clan's carry capacities. The pack-horse branch reads the separate horse capacities. |
| 0x619684 | Reads unit fields including RiceTrainCost at offset 0x60, FatigueRecovery at 0x84 and StaminaWhenRunning at 0x164. |
| 0x6226FC | Reads building fields including RiceCost at offset 0x50, RiceTrainCost at 0x60, UnitIn1 at 0x68, UnitTrainingTime1 at 0x74 and BuildTime at 0xd8. |

The base game manual's Peasant Huts section describes automatic generation, population-dependent arrival and depositing harvested supplies. Its training section describes sequential training at buildings and a displayed cost for each transition. Data_Clans, Data_Units and Data_Buildings have separate stock, carrying, training and construction columns. The imported rules retain their original values independently.
