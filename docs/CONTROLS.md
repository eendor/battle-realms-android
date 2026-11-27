# Touch, mouse and keyboard controls

The native HUD is drawn by `app/src/main/cpp/game.cpp`. All controls are at least 48 dp × 48 dp times the HUD scale. The HUD scale (80–130 %) and Left-Handed Layout are set on the setup screen or in the pause menu and are saved. Layout starts inside the display-cutout and system-gesture insets that `MapActivity.safeInsets()` reports. High-frequency controls sit in the two bottom thumb zones: the minimap and finders on one side, the command cluster on the other. Left-handed mode swaps the sides. The centre of the screen holds only a thin selection summary.

## Camera

| Action | Touch | Mouse / keyboard |
| --- | --- | --- |
| Pan | Two-finger drag, or a quick one-finger drag on empty ground | Middle-drag, arrow keys |
| Zoom | Two-finger pinch | Wheel, `+` / `-` |
| Rotate | Two-finger twist when enabled in settings. The **N** button resets north. | — |
| Jump / pan by minimap | Tap / drag the minimap | Left-click the minimap |
| Centre on selection | Double-tap the selection summary or a control group chip, or press **Look** | Space |

## Selection and orders

| Action | Touch | Mouse / keyboard |
| --- | --- | --- |
| Select unit or building | Tap it (plays its voice reply) | Left-click |
| Select all of a type on screen | Double-tap a friendly unit | — |
| Marquee | Hold empty ground for 150 ms and drag, or toggle **Box** and drag. Combat units take priority; the **Peasants (n)** chip switches to the peasants inside. | Left-drag |
| Add / remove | Hold the **+** pill and tap units | Shift-click |
| Smart context | Tap ground (move), an enemy (attack), rice (harvest), water or a Well (draw water), an unfinished building (build), a damaged building (repair), a burning building (extinguish), or a training building (enter to train) | Right-click |
| Attack-Move | **A-Mv**, then tap ground or the minimap | `A`, then click |
| Force-Move | Toggle **Force**, or double-tap ground | `F` |
| Run / walk | **Run** toggles sprinting. Stamina bars appear above running and selected units. | `R` |
| Stances | **Guard**, **Hold** (stand ground) and **Pasv** (passive) stay on until toggled off. **Stop** cancels orders. | `G`, `H`, `P`, `S` |
| Minimap order | Long-press the minimap with units selected (Move, or Attack-Move in that mode) | Right-click the minimap |

## Economy, alchemy, gear and Zen Masters

| Action | Touch |
| --- | --- |
| Construct | Select peasants, tap **Build**, and pick from the tray (shows cost; dimmed if unaffordable or locked). Drag the ghost with one finger; it turns green or red by validity. Tap **OK** or **X**. Keyboard `B` opens the tray. |
| Train (Unit Alchemy) | Tap the building with units selected, or select the building and press **Call peasant** to pull the nearest idle peasant in. |
| Battle Gear | Buy it at the acquiring building (for example Fire Arrows at the Fireworks Factory). Units then show **Gear** (instant or toggle) or **Aim** (targeted reticle with **Cancel**). |
| Zen Masters | Summon from the Keep (badge shows Yin/Yang cost). Each living Zen Master gets a round badge on the left edge with a health ring. Tap to select, double-tap to centre. |
| Control groups 1–5 | Long-press a chip to assign, tap to select, double-tap to centre. The badge shows the unit count. Keyboard: `Ctrl+1`–`5` assign, `1`–`5` select. |
| Finders | **Idle** cycles idle peasants (badge counts them). **Army** selects every combat unit. Keyboard `.` and `,`. |
| Pause | **II** or Back / Esc. The menu offers Resume, Restart, HUD −/+, Left-handed, Twist rotate and Quit. |

A Bluetooth or USB mouse and keyboard work at the same time as touch. SDL reports hardware pointers separately from fingers, so the mouse never triggers touch gestures.
