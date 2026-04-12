# UMvC3 FrameStepper
A frame advance mod for Ultimate Marvel vs. Capcom 3. Pause the game and step through gameplay one frame at a time. Heads up, this is kinda buggy and breaks effect rendering, shouldn't affect gameplay though.


Drop `umvc3_framestep.asi` and `Framestepper.ini` into your UMVC3 game directory.

## Usage
| Key | Action |
|-----|--------|
| F1  | Toggle pause |
| F2  | Advance one frame |

## Configuration
Keybinds can be changed via `FrameStepper.ini` using [virtual key codes](https://learn.microsoft.com/en-us/windows/win32/inputdev/virtual-key-codes) (decimal):
```ini
[Keybinds]
PauseKey=112
AdvanceKey=113
```

## Credits
Thanks to EternalYoshi for the pointers <3
