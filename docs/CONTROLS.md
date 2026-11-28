# Touch, mouse and keyboard controls

The native HUD is drawn by `app/src/main/cpp/game.cpp`. Its art comes from the player's own `Interface/Interface.H2O` at run time (`skin.cpp`); nothing from the game is bundled in the APK. Every control is at least 48 dp × 48 dp times the HUD scale. The HUD scale (80–130 %) and Left-Handed Layout are set on the setup screen or in the pause menu and are saved. Layout starts inside the display-cutout and system-gesture insets that `MapActivity.safeInsets()` reports.

## HUD layout and art sources

Every image is addressed by the game's own UVA record name, so each clan gets its own console. A missing record logs `hud_art_warning` and the control falls back to a text label.

| Area | Contents | Records |
| --- | --- | --- |
| Top-left | Clan crest and four readout slots: rice, water, Yin-Yang and population | `Console_Chat_<Clan>`; slot strips cropped from `<Clan>_Backing_Left` at y = 328, 373, 419 and 464 (244 × 38 px, identical on all four clans); `Console_Yin` for Serpent and Lotus, `Console_Yang` for Dragon and Wolf |
| Under the readouts | Control groups 1–5 and Zen Master badges | `Console_Group_1`…`5`; hero portraits with a health ring |
| Top-right | Menu (pause) and the north reset when rotated | `Console_Menu`, `Console_Look_Here_X` |
| Bottom-left (right when left-handed) | Minimap inside the clan's map frame, plus Idle Peasant and Army finders | Right 53 % of `<Clan>_Backing_Right`; `Console_Alert_Idle_Peasant`, `Console_Alert_Fight` |
| Bottom-centre | Selected-unit card | `<Clan>_Backing_Middle` and `<Clan>_Backing_Top_Middle`. One unit shows its portrait (`Data_Units.UnitPortrait`) in `Console_Portrait_Ally` or `_Enemy`, plus name, health, stamina (`Console_Progress_Bar_Empty` with `_Full_<Clan>`) and its Battle Gear button. A building shows its `Data_Buildings.BuildingPortrait` icon and its construction or training progress. Several units show a tappable portrait grid. |
| Bottom-right | Three-column command grid that changes with the selection | See below |

Command grid:
* **Units:** Stop (`Console_Button_Stop`), Attack-Move (`Console_Button_Force_Attack`), Run (`Haste`), Look (`Console_Look_Here`) and Orders (`Console_Fight_Here`).
  * Peasants add Build (`Console_Repair`).
  * A unit with acquired Battle Gear adds that gear's `Data_BattleGear.ButtonUVA`.
  * **Orders** opens a drawer above the grid with Guard, Stand Ground, Passive (`Console_Button_Guard`, `_Stand_Ground`, `_Nonaggressive`), Force-Move (`Console_Button_Patrol`) and the hold-to-add **+ Add** pill. The drawer stays closed by default, so the screen stays clear.
* **Buildings:** Call Peasant (`<Clan>_Button_Peasant_Creation_On`), Zen Master summons (hero portraits with their Yin-Yang cost), and Battle Gear purchases (gear buttons with costs).
* **Build tray:** the clan's building buttons, four per row, with rice/water costs. A dimmed button means the building is locked or unaffordable. Close and Cancel use `<Clan>_Button_Cancel`.
* **Placement:** Confirm uses `Console_Tick`; Cancel uses the clan cancel button.

Highlighted toggles get `<Clan>_Button_Highlight` and a pulsing gold glow.

## Camera

| Action | Touch | Mouse / keyboard |
| --- | --- | --- |
| Pan | Two-finger drag | Middle-drag, arrow keys |
| Zoom | Two-finger pinch | Wheel, `+` / `-` |
| Rotate | Two-finger twist when enabled in settings. The compass button resets north. | — |
| Jump / pan by minimap | Tap / drag the minimap | Left-click the minimap |
| Centre on selection | Double-tap the card or a control group chip, or press **Look** | Space |

## Selection and orders

| Action | Touch | Mouse / keyboard |
| --- | --- | --- |
| Select unit or building | Tap it (plays its voice reply) | Left-click |
| Select all of a type on screen | Double-tap a friendly unit | — |
| Marquee | One-finger drag anywhere on the world. No mode or hold is needed. A second finger turns the gesture into a pan. Combat units take priority; the **Peasants (n)** chip switches to the peasants inside. | Left-drag |
| Focus / filter a group | In the card's portrait grid, tap a portrait to keep only that unit, or double-tap to keep every selected unit of its type | — |
| Add / remove | Hold **+ Add** in the Orders drawer and tap units | Shift-click |
| Smart context | Tap ground (move), an enemy (attack), rice (harvest), water or a Well (draw water), an unfinished building (build), a damaged building (repair), a burning building (extinguish), or a training building (enter to train) | Right-click |
| Attack-Move | Attack-Move icon, then tap ground or the minimap | `A`, then click |
| Force-Move | **Force** in the Orders drawer, or double-tap ground | `F` |
| Run / walk | Run icon toggles sprinting. Stamina bars appear above running and selected units. | `R` |
| Stances | Guard, Stand Ground and Passive in the Orders drawer stay on until toggled off. The Orders button lights up while one is active. Stop cancels orders. | `G`, `H`, `P`, `S` |
| Minimap order | Long-press the minimap with units selected (Move, or Attack-Move in that mode) | Right-click the minimap |

Every order leaves feedback on the ground, in the style of the PC console:
* two staggered rings expand and fade, green for movement and work, red for attacks;
* the console's `Console_Arrow_Down` arrow drops onto the point and bounces;
* the minimap flashes the same point.

An attack marker follows its target.

## Economy, alchemy, gear and Zen Masters

| Action | Touch |
| --- | --- |
| Construct | Select peasants, tap **Build**, and pick a building from the tray. Drag the ghost with one finger; it turns green or red to show whether the spot is valid. Confirm with the tick or cancel. Keyboard `B` opens the tray. |
| Train (Unit Alchemy) | Tap the building with units selected, or select the building and press **Call Peasant** to pull the nearest idle peasant in. |
| Battle Gear | Buy it at the building that sells it (for example Fire Arrows at the Fireworks Factory). Units then show that gear's button in the grid and the card. Targeted gear enters reticle mode, with Cancel. |
| Zen Masters | Summon from the Keep (the portrait button shows the Yin-Yang cost). Each living Zen Master gets a portrait badge on the left edge with a health ring. Tap to select, double-tap to centre. |
| Control groups 1–5 | Long-press a chip to assign, tap to select, double-tap to centre. The badge shows the unit count. Keyboard: `Ctrl+1`–`5` assign, `1`–`5` select. |
| Finders | **Idle** cycles idle peasants (its badge counts them). **Army** selects every combat unit. Keyboard `.` and `,`. |
| Pause | Menu button, Back or Esc. The menu offers Resume, Restart, HUD −/+, Left-handed, Twist rotate and Quit. |

A Bluetooth or USB mouse and keyboard work at the same time as touch. SDL reports hardware pointers separately from fingers, so the mouse never triggers touch gestures.

## Menus and overlay screens

When the game files are in `Android/data/org.battlerealms.skirmish/files/` (see `tools/push_assets.py`), or a folder grant is saved, the launcher goes straight to the native menus. `app/src/main/cpp/menu.cpp` and `chrome.cpp` draw them from the `Uvas/Menu` records in Interface.H2O:
* `Dragon_Piece_1`…`12`: the 4 × 3 painted mosaic behind the title;
* `BR_Logo_01` / `BR_Logo_02`: the logo, split across two pages;
* `Dialog_Box_Left` / `_Right` and the `Corner_*` records: panels;
* `Button` / `Button_Pressed`: plates;
* `Arrow_Next` / `Arrow_Previous`, `Check_Box` / `Check_Mark`, `Winner_Star`: selectors, toggles and the victory star.

Screens:
* **Title:** Skirmish, Quit.
* **Skirmish setup:**
  * a scrollable list of all 97 multiplayer maps, tap to choose;
  * the map's own RGB565 preview and its number of start positions;
  * four clan cards with the `Console_Chat_<Clan>` crest for each side;
  * opponent AI profile and HUD scale arrows, left-handed and twist check boxes;
  * Back and Begin Battle.
* **Loading:** the backdrop with a panel naming the map. Quitting a match returns to the setup screen.
* **Pause:** a dialog panel with Resume, Restart, HUD − / +, Left-hand, Twist and Quit to setup plates.
* **Victory / defeat:** a dialog panel with the winner star (victory) or the dimmed crest (defeat). It shows minutes, kills, losses and Yin-Yang points, with Play again and Back to setup.
* **Build tray:** the clan's building buttons in at most three rows inside a titled dialog panel.
* **Dojo:** selecting a training building shows:
  * the trainee's recipe progress (`Entity::training` is the trainee's entity id);
  * the queue waiting for rice and water;
  * the building's unit-alchemy recipes as input → output portraits.

Menu screens log `menu_layout` / `menu_hit` lines and the HUD logs `hud_building` lines, so device tests tap real controls.

HUD proportion changes:
* Control groups are compact chips at about half the old visual size: a lacquer plate, a gold rim and a crisp glyph digit. Each chip keeps a 48 dp hit area.
* The minimap frame is the lower-right quadrant (252,252)–(512,512) of every clan's `<Clan>_Backing_Right`. The old crop also pulled in the roof and icons above it.
* The camera footprint is a solid, clipped outline.
