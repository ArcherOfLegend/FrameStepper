# UMvC3 FrameStepper
A frame advance mod for Ultimate Marvel vs. Capcom 3. Pause the game and step through gameplay one frame at a time. Gameplay freezes the same way the training pause menu does, so UI, sound and input keep running while paused.


Drop `umvc3_framestep.asi` and `umvc3_framestep.ini` as well as the nativePCx64 folder into your UMVC3 game directory.

## Usage
| Key | Controller | Action |
|-----|------------|--------|
| F1  | L3 | Toggle pause |
| F2  | R3 | Advance one frame |

Hold advance to keep stepping.

Whatever you hold while frozen is what your character has on the advanced frame. Hold forward and you walk on that frame, hold heavy and you get heavy. Keyboard and controller both work.

A PAUSED! popup stays on screen for as long as the game is frozen.

## Configuration
Everything is set in `umvc3_framestep.ini`.

Keyboard keys use [virtual key codes](https://learn.microsoft.com/en-us/windows/win32/inputdev/virtual-key-codes) (decimal). Controller buttons use names, and `+` makes a combo.
```ini
[Keybinds]
PauseKey=112
AdvanceKey=113

[Controller]
PauseButton=L3
AdvanceButton=R3
PadSlot=-1

[Advance]
HoldDelay=15
HoldInterval=1
```
Button names are `A B X Y LB RB LT RT L3 R3 START BACK UP DOWN LEFT RIGHT`, or the PlayStation names `CROSS CIRCLE SQUARE TRIANGLE L1 R1 L2 R2 SELECT`. `PadSlot=-1` reads every controller, 0 to 3 reads only that slot. Leave a button empty to turn it off.

`HoldDelay` is how many frames advance has to be held before it repeats (`-1` turns repeat off). `HoldInterval` is the gap between steps while held, `1` steps every frame.

## Credits
Thanks to EternalYoshi for the pointers <3
