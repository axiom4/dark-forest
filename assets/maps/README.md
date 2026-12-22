# DARK FOREST maps

At startup the game reads `01.map`, `02.map`, `03.map`, ... in order and stops
at the first missing number. To add a level, create the file with the next
number (e.g. `05.map`): no rebuild needed. A map with errors is discarded and
the error (file:line) is shown in the terminal.

## Format

`key values` lines (optional; missing ones take the values of level 1), then
the `map` line and the grid. Lines starting with `#` before `map` are comments.

```
name     I - THE PATH OF CROWS       name shown at level start
fog      0.10 0.14 0.17              fog color (R G B, 0..1)
fogend   46                          distance at which fog covers everything (5..200)
zenith   0.01 0.02 0.05              sky color overhead (0..1)
tint     0.80 0.86 0.80              ground tint (0..2)
lantern  1.00 0.55 0.22              lantern color (0..2)
moon     0.50 0.62 0.82              moonlight (0..2)
weather  fog rain storm              weather rotating in the level, the first is the
                                     starting one: clear fog rain storm snow
                                     (without this line: all, at random)
wave     EEEDDV                      a horde, one letter per monster (E K D S R V, at
                                     most 24). Up to 8 lines: when no enemy is left
                                     the next one rises around you
map
```

### Indoors

With `roof` the level is inside a building (see `08.map`): no forest, wind or rain, and every `#` becomes solid stone.
Coordinates are in cells, column then row from 0, halves allowed; heights in meters.

```
roof     4.5                         height of the ceiling where no vault covers it (2.5..40)
vault    12 4.5 13.5 14.5 4.5 8 z 5  rectangle x0 z0 x1 z1, height of the feet and of the tip of the arches,
                                     direction they follow one another in (x or z), how many. One arch is a
                                     barrel vault, more are groin vaults. The last one that covers a spot wins,
                                     at most 24. Walls close the step between ceilings of different height
hole     14.6 8.5 0.65               fallen vault: x z radius; the moon and the rain come in. At most 6
```

The grid is exactly 32 rows of 32 characters. Each cell is 4 m.
The outer border is always impassable forest (it is forced to `#`).
Exactly one start `P` is required; without a portal `x` the level cannot be finished.

## Legend

| Char | Meaning |
|------|---------|
| `#` | thick forest / hills (impassable) |
| `.` | open ground |
| `C` | stone ruin (wall) |
| `d` | iron gate (rises) |
| `~` | shallow water: a row of cells is a stream, wide groups a pond (wadeable, slows you; diagonal neighbors count as joined) |
| `P` | start |
| `x` | portal (opens once all enemies and hordes are dead) |
| `T` | black fir |
| `t` | dead tree |
| `g` | tombstone |
| `O` | boulder |
| `L` | lantern |
| `E` | ghoul with skull |
| `K` | brute |
| `D` | zombie dog |
| `S` | wraith |
| `R` | zombie crow (flies over trees and walls, dives) |
| `V` | vampire bat (low jerky swarms, biting heals it) |
| `h` | vial of blood (health) |
| `a` | ammo |
| `q` | pistol (gives ammo if already owned) |
| `f` | shotgun (gives ammo if already owned) |
| `I` | pillar (indoors; its capital is at 4.5 m and the vault over it gets a rib) |
| `b` | two pews facing the bottom of the map (cover; you can jump on them) |
| `A` | altar with a cross behind it |
| `W` | indoors: wall with a stained-glass window |
| `M` | indoors: wall with the main door, and a rose window if it is high enough |
| `w` | Winchester 1300 Defender (gives ammo if already owned) |
