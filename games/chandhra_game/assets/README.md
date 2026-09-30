# Vampire Survivors assets

Sprite sheets from the CSC481 sprite selector
(https://issdev.delta.ncsu.edu/courses/csc481-sprite-selector/):

| File | Used for | Frames |
|---|---|---|
| `darkworld_enemy_nyx_idle.png` | the survivor (every player) | 8 (128x128 each, one row) |
| `darkworld_enemy_bigfella_idle.png` | the two bats | 3 (128x128 each, one row) |

The frame counts and animation speeds are set at the top of
`VampireEntities.hpp`. Empty space around the characters is trimmed
automatically when the sheets are loaded.

The build copies this folder next to `chandhra_game.exe`. When sending the
game to another machine, send the `assets` folder along with it.
