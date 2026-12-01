# Space Invaders assets

Sprite sheets from the CSC481 sprite selector
(https://issdev.delta.ncsu.edu/courses/csc481-sprite-selector/), the same two
characters as Vampire Survivors (copied, so each game folder stands alone):

| File | Used for | Frames |
|---|---|---|
| `darkworld_enemy_nyx_idle.png` | Nyx the cat: the player (the one shooter) and the spare-life icons | 8 (128x128 each, one row) |
| `darkworld_enemy_bigfella_idle.png` | Bigfella: every alien, tinted per row | 3 (128x128 each, one row) |

Empty space around the characters is trimmed when the sheets are loaded
(`InvadersSprite.hpp`). The build copies this folder next to
`chandhra_invaders.exe`.
