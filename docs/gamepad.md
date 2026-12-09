# Gamepad support (PlayStation & Xbox) and key rebinding

Input stays local; nothing about a pad goes on the co-op wire (co-op guests steer their character using the same wire steering protocol as keyboard play).

## Supported controllers

Any SDL3-supported gamepad works with hot-plug over USB or Bluetooth, including:

- **PlayStation**: DualShock 3, DualShock 4, DualSense, DualSense Edge (including Touchpad click and dual-motor vibration)
- **Xbox**: Xbox 360, Xbox One, Xbox Series X|S (including dual-motor vibration)

The engine automatically detects the connected controller family via SDL3 (`graphics::gamepadFamilyForSDLId`) and adapts displayed button labels in the Controls and Controller options screens (`Cross / Circle / Square / Triangle / L1 / R1 / L2 / R2 / Options / Share / Touchpad` for PlayStation; `A / B / X / Y / LB / RB / LT / RT / Menu / View` for Xbox). You can also force a prompt style (`Auto`, `Xbox`, or `PlayStation`) in **Options -> Gameplay -> Controller**.

## Layers

1. **SDL3 to engine events** (`graphics/gamepadevents.h`): buttons (south face button = `A` / `Cross`, PlayStation touchpad click = `Touchpad`), axes scaled to `-1..1` (triggers `0..1`), hardware family detection (`Xbox`, `PlayStation`, `Nintendo`), and hot-plug become `input::Event`s. The engine opens each pad on arrival, closes it on disconnect or exit, and drives dual-motor vibration via `SDL_RumbleGamepad`.
2. **Actions** (`game/keymap.h`, `game/padinput.h`): in-world actions share the keymap's `KeyAction`s. `Keymap` (keys) and `PadBindings` (pad buttons) both map to the same actions, so a pad button performs the action regardless of keyboard rebinding.
3. **`PadInput`** routes pad events and continuous analog sticks according to the active `PadMode` (`Game::padMode`):

   | mode | when | what the pad does |
   |---|---|---|
   | World | third-person gameplay | left stick moves in full 360° analog (light tilt walks, full tilt runs); right stick smoothly orbits and tilts the camera (scaled by `pad.sensitivity` and `pad.invertY`); buttons run bound `KeyAction`s; Start/Options opens the game menu; PS Touchpad defaults to Map unless rebound |
   | FirstPerson | first-person free-look camera | right stick pans and pitches the view; B/Circle, R3/RS, or Start/Options exits free-look |
   | Menu | any menu, conversation, Galaxy Map, Pazaak, or modal popup (`topShownPopup`) | D-pad and left stick move focus (with hold repeat after 0.4 s every 0.12 s); A/Cross activates; B/Circle and Start/Options back out (and skip conversation lines); LB/RB (L1/R1) switch in-game menu tabs; LT/RT (L2/R2) switch the viewed party member; X/Square & Y/Triangle act as End Turn & Stand in Pazaak |
   | Minigame | swoop race, turret | analog sticks and D-pad steer/aim; A/Cross or RT/R2 fire/boost; LT/L2 brakes/jumps; Start/Options pauses |
   | None | cutscenes, movies, credits | B/Circle and Start/Options skip / back out |

   Thumbsticks use a radial deadzone (`pad.deadzone`, default `0.25`) with smooth remapping from `0..1`. Triggers act as buttons pressing at half pull (`0.5`) and releasing below `0.3`. Mode changes, focus loss, and disconnects release all held inputs and stop vibration cleanly.
4. **Menu focus & lists** (`gui/navigation.h`, `GUI::handleNavigate`, `ListBox`): `Navigate` moves focus to the nearest selectable, visible, enabled control in that direction. Lists step rows (updating item/save/feat previews live) and activate the row on Accept (`A` / `Cross`). Sliders step by 10% per press.
5. **Rumble / haptics** (`PadRumble` in `game/padinput.h`): loads KotOR's `rumble.2da` (with tuned built-in fallbacks) and drives `SDL_RumbleGamepad` from `PlayRumblePattern` / `StopRumblePattern` scripts, visual effects with `rumblepattern` / `rumblecutoff` (distance-attenuated), and camera-shake effects.

## Default layout

| Action | Xbox | PlayStation |
|---|---|---|
| Move (analog walk/run) | Left Stick | Left Stick |
| Orbit / tilt camera | Right Stick | Right Stick |
| Default action / Confirm | A | Cross |
| Cancel combat / Back / Skip line | B | Circle |
| Pause | X | Square |
| Map | Y | Triangle (or Touchpad) |
| Previous / Next target (Menu tabs) | LB / RB | L1 / R1 |
| Switch leader (Menu party member) | LT / RT | L2 / R2 |
| Quick slots 1–3 / Personal power | D-Pad Left / Up / Right / Down | D-Pad Left / Up / Right / Down |
| Journal | View (Back) | Share |
| Stealth / Flourish | LS / RS | L3 / R3 |
| Game Menu (reserved) | Menu (Start) | Options |

## Pads & hot-plug

Hot-plug works at any time. With several controllers connected, the first one plugged in drives the local player and the others wait until it disconnects, when the next takes over. Unplugging or losing window focus releases all held buttons/sticks and stops vibration.

## Rebinding & controller settings

- **Rebinding** (**Options -> Gameplay -> Key Mapping**): shows each action's keyboard binding and, in brackets, its PlayStation or Xbox button label. Selecting an action with `A`/`Cross` (or double-clicking) opens the bind popup: press any button or pull `LT`/`RT` (`L2`/`R2`) to bind it (swapping on conflict; `Start`/`Options` cancels).
- **Controller settings** (**Options -> Gameplay -> Controller**):
  - Controller Vibration (`pad.rumble`, default on)
  - Invert Camera Y-Axis (`pad.invertY`, default off)
  - Button Prompts (`pad.prompts`: `Auto`, `Xbox`, or `PlayStation`)
  - Stick Deadzone (`pad.deadzone`: 15%–35%, default 25%)
  - Camera Sensitivity (`pad.sensitivity`: 50%–200%, default 100%)
  - Test Vibration button
- Settings are stored in `reone_settings.ini` next to `reone.cfg` using canonical button names (`pad.<Action>=<Button>`), so bindings remain portable when switching between Xbox and PlayStation controllers.
