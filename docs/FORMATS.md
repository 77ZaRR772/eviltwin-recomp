# File format of levels and models (.Scn, .Sco, .4X3)

Derived from `fnx_core.dll` and `fnx_dx7.dll` ("Phoenix 3D") and checked against 18 files.
Implementation: `src/original/chunk.*`, `scene.*`, `animation.*`. Unit: centimetre, Z up,
right-handed, row vectors (`world = local * parent.world`).

## Container

RIFF with form `CMN\xC7`: tag (4), size (4), data, padded to even. `RIFF` and `LIST`
hold a type followed by children.

- `zip!`: inner tag (4), unpacked size (4, including that tag), raw deflate data. All
  `zip!` blocks in a file share one continuous deflate stream.
  Orig: fnx_core.dll 0x100055B0, 0x10005020
- `def~` / `def!`: number of an object. A 4-byte child with the tag of an object is a
  reference to such a number; the object may come later in the file.

## SCEN

| Tag | Contents |
|--|--|
| `NODE`, `MESH`, `MESK` | tree of nodes; `\x11xfr` = 4x4 matrix + flags, `\x01vis`, `@nam` (cp1252) |
| `usrm` | second matrix of the node, before `\x11xfr`: world = usrm × xfr × parent; animations change only xfr. Orig: fnx_core.dll 0x1000C360 |
| `pvot` | matrix that moves only the geometry of the node, not its children: visible = pvot × node. Orig: fnx_core.dll 0x10006480 |
| `TEXU` / `IMAG` | `info` (DXT1, DXT5 or RGBA; width, height, mips), `mip_` = (size, position) per level, `bufr` |
| `MATL` | `type` bits: 0x1 use vertex colours, 0x8 alpha test, 0x10 blended without depth buffer, 0xF00 textured; `$dif`, `Aopa` |
| `vrtx`, `PRIM`, `SKIM`, `STGM`, `CXGM` | vertices and faces; `limb` + `bone` tie vertices to bones (one bone per vertex, local position) |
| `CSTC` | collision of the level: triangles as {v0, v1, v2, face}; `pgix` gives the object number (from 1) per face |
| `ncol`, `nco3` in `CMS\xC8` | whether the object collides; material. Faces with `ncol` 0 or material 21000 let everyone through. Orig: EvilTwin.exe 0x00420870, 0x0041D8C0; asked per face in fnx_core.dll 0x10048D7C |
| `nco4` in `CMS\xC8` | low 16 bits 1: climbing wall; bit 0x10000: soft floor. Orig: EvilTwin.exe 0x004213D0, 0x00422280 |
| `CLST` | collision of an object, in the space of its node |
| `BFOG`, `$bgc` | fog and background colour |
| `SONO` | place a sound comes from; under `cust` are the `CES\xC4` that use it |
| `LAMB`, `LOMN`, `LSPO` | lamps: ambient, omni, spot (shines along the negative Z axis) |
| `LSET` | the lamps of an object; under `cust` the set the colours were prebaked with |

The lighting of the levels is prebaked into the vertex colours.
Orig: fnx_dx7.dll 0x100011D0, 0x10001300, 0x100013F0, 0x10009470; fnx_core.dll 0x10022DA0, 0x1003FBF0, 0x1003EAA0

Nodes whose name starts with `X` are start points; row 3 of the matrix is the viewing direction.

Flag 0x1000 in `\x11xfr` occurs only on pick-ups (flat pictures). Assumption: turned to face the camera.
Their texture holds the frames of a short film in a grid. `CMA\xD0` / `cmap` describes it: 4 floats,
seconds per frame, step u, step v, 2 ints, number of frames; `CMS\xC8` refers to one of the items.
`TBGEne` (bear head) is the bonus that shows the way and gives extra lives (`item_Us.txt`, Demis02), `T1up` an extra
life. `B.ombre` is a shadow the original puts on the ground while playing (see Shadows in `ENTITIES.md`).

## Particles (`FXQP`)

1x1 squares that face the camera: `TEXU`, `srcb`, `dstb` (D3DBLEND) and in `cust` a `CGE\xCE` with
`cge4`, 388 bytes. With additive blending (2/2) a particle fades through its colour, not through alpha.

| Position in `cge4` | Meaning |
|--|--|
| 0x00 | flags: 0x100 spread, 0x800 opacity curve, 0x4000 rotate, 0x8000 rotate randomly, 0x800000 size curve |
| 0x08, 0x0C, 0x10, 0x18 | number per second, lifetime (s), maximum, number at a time |
| 0x38 | velocity (cm/s), in the axes of the node |
| 0x58, 0x78, 0x174 | acceleration (cm/s²), rotation speed (rad/s), spread of that |
| 0xF0 | 4 points of 25 bytes: size x, y, z, (repeat), size time, opacity time, opacity (1 byte) |
| 0x158, 0x164, 0x16C | highest speed, shape (2 = all directions), lowest speed of the spread |

Orig: EvilTwin.exe 0x004363A0, 0x0043A6B0, 0x0043B6F0, 0x0043BA10, 0x0043D170, 0x0043D4E0; fnx_core.dll 0x100525C0

The slingshot (`objects/cyprien.sco`) uses `PCyp.Tir` (the shot), `PCyp.Tir.Trail` (trail) and `PCyp.PBLP.Imp`
(impact). `.Vin`, `.Joc` and `.Dav` are the special ammunition. How often the trail emits sparks is an assumption.

## Animation

A `CMN\xC9` list holds `MANI` (motion data) and `CAN\xC9` (named pieces of it).

- `MANI`: references to the moved nodes, then `valv` (vectors) and `valq` (quaternions x, y, z, w),
  16 bytes each, then one `anim` per animation with `posn`, `rotn`, `scal`, `mrph`. Each list has one item
  per node: `cach` = index into `valv`/`valq` (constant), or `keys`:
  `LIN\x04` {time, x, y, z}, `LIND` {time, quaternion}, `TCB\x04`/`TCBD` 60 bytes with the value at the end,
  `BEZ\x04` 52 bytes {time, control point before, control point after, value; 4 numbers each}: a plain cubic Bézier curve (Orig: fnx_core.dll 0x10026A40).
  Time is in frames. A track can also be a reference to another track.
  Quaternion to matrix: Orig: fnx_core.dll 0x10011E20
- `CAN\xC9`: `cnam` = name, `cani` = {animation, loop, first frame, count, frames per second, ...}

Assumption, not confirmed from code: the two vectors before the value in a TCB key are tangents.
`mrph` and `BEZ\x04` are not read.

`Objects/Cyprien.Sco`, a set of 43 nodes, 78 animations, 187 pieces (`src/game/hero_animator.cpp`):

| Name | Meaning |
|--|--|
| `ZzGrdStd`, `ZzGrdWlk`, `ZzGrdTro`, `ZzGrdRun` | stand, walk (1.2 m/s), trot (3.1 m/s), run (5.0 m/s); measured at the foot on the ground |
| `ZzSoStd…`, `ZzSoRunG/D…` | jump from standing or running; `Imp` take-off, `Up` rising, `Bcl` loop, `Rcp` landing |
| `CypCht…` | falling |
| `CypAcc…` | hanging from a ledge and climbing up |
| `CypAtk1…` | slingshot: `Bnd` draw, `Bcl` aim, `Tir` shoot, `Rng` put away |

Movement (`CMV\xD4`, "PCyp.Move"): gravity 1000 cm/s², collision radius 35 cm.

## Game logic

A level holds objects (`KAN`, `KST`, …) and rules: "if these properties are so and Cyprien touches this, then do that".
Reader: `src/original/logic.h`; execution: `src/game/logic.h`; types and names: [ENTITIES.md](ENTITIES.md).

| Chunk | Contents |
|--|--|
| `xnam` | u32 length, zero-terminated text, u32 unique number (valid across the whole game) |
| `aobj` | type of the object; further own chunks per type and references to nodes, clips and zones |
| `XSY\xD3` | template of a rule: `XOB\xCA` parameters, `XPR\xD0`/`xprp` properties (number, comparison, value, type), `XDE\xD4`/`xdet`+`xde2` contact, `XCT\xD8`/`xctx` actions |
| `ASY\xD3`/`asys` | use of a template: number of the template and of the object per parameter |
| `CTR\xC7` in `cust` of a `SECT` | zone; `BSP `→`root`: records of 24 bytes (plane, kind, extra). Kind 0 splits, 1 is inside, 2 is outside |

Comparisons: 1 true/false; 3–8 floating point `> >= < <= == !=`; 10–15 integer, same order.
Phase of a contact (`xde2`): 0 touching, 1 not touching, 2 begins, 3 ends.

| Type | Chunk | Contents |
|--|--|--|
| BiState | `abis` | waiting time, start state, returns by itself, has a transition, which clips; `abi1`: back to the start after death |
| N-State | `anst` | number of states, start, reset, one byte per state: bit 1 downward, 2 at rest, 4 upward |
| TrgScenar | `atgs`, `ats2` | mission and level (−1 = none), entrance |
| Check point | `ack2` | count; per point: active, 0, radius |
| TrigPhys | `atgp` | force x, y, z in cm/s² (the original has a gravity of 1000), temporary, seconds |
| Caméra | `aca2` | ?, temporary, seconds |
| Téléport | `atgt` | waiting time, x, y, z |
| Tapis | `awkw`, `awk3` | speeds of the texture and length; direction |

`Default.sce` lists per mission the levels with their entrances, and which properties (`Scv`) are kept, for good
or until the next mission. `<Aucun>` as a file means: the file is named like the level.

Own choices, not from the original: at an entrance that points straight up or down Cyprien faces away from the
nearest exit; the bosses are in [ENTITIES.md](ENTITIES.md#bosses); "item in hand" is true if he has it;
after 20 seconds without control the player gets it back; an entrance above a hole moves to the nearest floor.

An entrance and a check point are cameras. Cyprien looks against their direction D: atan2(D.x, -D.y).
Orig: 0x004AE880, 0x00424850, 0x00423A60, 0x004840E0, 0x00484340.

Mission 9 is the story: `cines/movies/*.scn`, seventeen scenes that lie between the islands as levels and say
with a `TrgScenar` of their own where to go next. The island map in `main/main.scn` starts the game with 9, 0: the intro.
On every other mission, this one too, the game forgets what belongs to a mission. Orig: 0x0040B080.

Every node has two matrices: its own (`xfr`) and the user's (`usrm`). World = user x own x
parent; films and characters move only the user's. Without `usrm` the own matrix counts as the user's.
Orig: EvilTwin.exe 0x00420540, 0x00450610, 0x004C9580.

### Nets

Mattresses and mushrooms that throw you up (`Toile`, type 9). `anet`: mass, damping, tempo, rest, 1 byte,
decrease per time, force (cm/s), give. `ane3`: which points are fixed. `ane4`: smallest and largest force.
`ane5`: force times the square root of his falling speed. The first time the full force, every next time times the decrease, until
below the smallest. Orig: EvilTwin.exe 0x004AFD10 (reading), 0x004B04D0 (step), 0x004B0D40, 0x004B0F10. Assumption: 30 frames per
second. In the original the net does not throw him up when he stands right next to a fixed point; here it always does.

### Films

A film (`Cinematic`, type 24, chunk `MMN\xC7`) is played by the game engine with the characters of the level.
All 226 films are read this way (`original/film.h`) and played (`game/logic_film.cpp`).

| Chunk | Contents |
|--|--|
| `MOB\xCA` | player; `mob3` {kind, uid} object, `mob2` number of the track that returns when a clip is done |
| `MEV\xD4` | event: `mevt` last, `mev1` on (0: the event is skipped, without waiting and without actions; Orig: 0x0045BE40); refers to conditions and actions |
| `MTA` / `MAC` | condition (`mtag`) / action (`mact`): number, kind of value, value; kind 4: uid in `mta1`/`mac1` |
| `MAN\xC9` | clip (`man1`). Actions 0 play, 1 stop, 2 piece n. Conditions 0 done, 1 frame n, 2 piece n done |
| `MCA\xCD` | camera (`mca1`). 0 on, 1 off, 2 takes over the player's view, 3 field of view {degrees, seconds} |
| `MSN\xC4` | voice; speakers may talk over each other. 0 line n (from 1), 1 stop, 4 current, 5 back, a new line does not cut off the previous one (Orig: 0x00457300), stop hits only the last; 6 lips only, 7 face only (Orig: 0x00457370, 0x004573F0). Conditions 0 time, 1 line n sounding, 2 line n done, 3 percent |
| `MMV\xD4` | movement. 0 look at player or point, 5 start, 6 stop, 7 to point n, 8 on, 10 put at point n, 11 put in direction n, 12 own gravity in cm/s² (Orig: 0x00453BE0), 13 walk the path from point n (Orig: 0x00453A40). Path: `csom` {radius squared, number, x, y, z, 1}, `cmst` speed, directions `cpm1`; `mmvt` turning speed; `mmv0`/`mmv5` what a camera looks at |
| `MMS\xC8` | body (`mms1`, also a part such as a bottle in the hand). 0/1 show/hide, 2/3 collision on/off, 4/5 head looks at / no longer; `mmsh` speed, `mms2` cosine of the largest angle. Orig: 0x004554A0, 0x00455390, 0x00455550, 0x00455710 |
| `MMS\xC3` | gives a value to the rules of the level (property 4) |
| `MTI\xCD`, `MFX\xC7`, `MLU\xCD`, `MPS\xC4` | stopwatch, particles, lamps, sounds |
| `MMX` | face (`mmx0`: uid of the `CMX`). 0 expression n (from 1), 1 blinking on, 2 off |

- A uid is the last word of the name (`xnam`) or the first of `cent`; `LogicData::ids` finds the object for it.
  Cyprien's own parts and clips are in `objects/cyprien.sco`.
- Events run strictly in order. Every condition remembers its last outcome while its track was busy,
  also of events still to come. Orig: 0x00459BA0, 0x00459190, 0x004585D0, 0x004564C0.
- `<CUT>` is only for those who skip the film.
- Cameras look along their -Z, as in 3ds Max; `Afov` is the field of view in radians.
- Voices: `cines/voices_<language>/<key>.mp3`, on the second CD (also found in a copy next to the game folder); the key is the twelve digits of `cnam` in `CCS\xC4`. Texts
  are in `cines/texts_<language>.bf`, with a time per page; how it is divided over pages is proportional here.

Own choice: an event that has waited 45 seconds, or 6 seconds while nothing happens, goes on anyway, so that
nobody gets stuck. Played on their own, 11 of the roughly 4500 events need that.

### Enemies (`Perso`)

The root node of every enemy is at (0, 0, 0) in the file; its place is in the game logic. Sizes in cm.

| Chunk | Contents (number = 32-bit word) |
|--|--|
| `ape5` | 0 flags, 2 acceleration, 3–7 roaming area (size, centre), 8–9 turning speed, 10 life, 11 damage on contact, 12–16 times, 17 back after (s), 18 comes back (0 no, 1 on its route, 2 at its place), 19 roaming (0 circle, 1 square, 2 route), 20 state when it sees Cyprien, 21 state after a hit, 22–24 number of detectors (hit, shoot, see), 25+4s per state: speed, number of clips, clip follows the speed, frames/s, 109–110 moment of the shot, 111 damage of the attack, 112 flees below this life, 113–117 home with radius², 135 gives up after (s), 137 start place, 141 start point of the route |
| `ape6` | 0 attacks in a row, 2 pause after them, 5 flags |
| `ape8`, `ap10` | moment of the blow (frame, length); number of times back, invulnerable after a hit |
| `ap12`, `ap14` | sleeping distance²; last word: distance² at which it stands still |
| `CMV\xD4` | `PRUN` root node, `CNO\xC4` hand; `cmvt` 20 radius and 33–35 place of the blow; `cmv8` start direction |
| `CDE\xD4` | `cdet`: cosine min/max, distance² min/max, 5 sight, 6 angle, 7 distance, 10–11 eye heights; `cde0`/`cde1` height difference |
| `CVL\xC3` | route: `csom` of each point: reach², number, place |
| `CBG\xD0` | mixes two clips, from standing still (0) to walking (100) |

The clips belong in order to the 21 states (`Character::State`). Own choices: enemies do not step off edges,
a shooter fires one shot per second and aims straight at Cyprien; speed (flat), fall, lifetime, radius and picture come from the first generator (`CGE\xCE`) it points to. The blowers (`PVSOufl`) are recognised by their name (force: `ape5` 127), invulnerability counts from the hit, and after Cyprien's death they go back
to their place. Without a place in the file they start on their route.

## Draw commands of the level (`comd`)

20 bytes per command: a sphere (4 floats) and a number. Bits 0-1: 0 material, 1 texture, 2 blending, 3 draw block.
Bits 2-15: number of bytes to skip when the sphere is out of view. Bits 16-31: the number.

## Sky

Large levels have two scenes: `Ciel` (sky) and `Scène`. They share the space, the camera and the depth buffer; `Ciel` is drawn first.
Orig: EvilTwin.exe 0x00404D60, 0x00405730

## Sky and view distance

In other levels (`lessvotli`, `lacoquedegensville`) the sky is an ordinary object (`ciel…`) at 430 to 495 m; the far plane has to lie beyond it.

## Lamps

Colour = sum of `$col` × `Amul` × max(0, N·L) × distance (`Aafs`..`Aafe`, if `lflg` bit 1 is set) × cone (cosine `Ahot`..`Afal`).
The light falls off linearly in the square of the distance; with `lflg` bit 0 it grows the same way from `Aans` to `Aane`.
The computation is done in the space of the object (per body part), with the transposed matrix (`fnx_core.dll` 0x10010F90).
For a model with scale ≠ 1 that does not agree with the world, but that is how the original looks: a spot often does nothing on a smaller model.
What is missing: `$col` 180/255 grey, `Amul` 1, `Aans` 0, `Aane` 40, `Aafs` 80, `Aafe` 200, `Ahot` cos 21.5°, `Afal` cos 22.5° (`fnx_core.dll` 0x10007B20, 0x10007D20, 0x10009670).
Checked against the prebaked colours of `alchimisteint`: a mean difference of 0.4 to 2.6 % on most objects; objects in shadow differ more.

## Sections (`SECT`)

Large levels are divided into sections with portals (`SCLK`) to each other. A section often lies within the portal of another;
the scene then names it only by its number. In 15 levels this concerns 86 sections altogether.

## Faces (`CMX\xD0`)

Cyprien and the main characters (32 in all) have a face; bystanders do not. Read in `original/face.h`, moved in
`game/face.cpp`. The `CMX` refers to the `CMS\xC8` of the model.

| Chunk | Contents |
|--|--|
| `CEO\xC2` | part of the face (mouth, eyes): `ceob` {cell width, height, texture width, height, column, row, step u, step v, follows speech sounds, count + numbers of texture coordinates, count + sounds, bits: which sounds have a shape}; `ceo1` blinks |
| `CEM\xD4` | shape of the mouth: `cemt` count × {number of the point, x, y, z} |
| `CEX\xD0` | expression: per part a `CEO` with `ceoc` {column, row}; shapes with `cexp` frames. With `cmxp`[0] the first is the ordinary one, the rest are numbered |
| `cmxp` | {has an ordinary expression, count × {letter, row}}: the speech sounds |
| `cmx1` | {flags: 1 can blink, 2 does; column, row, waiting time, spread, duration} |

- Mouth: the column is the mood, the row the sound. Blinking goes on outside films too, every 4.05 s ± half the spread.
- `cines/lips_<language>.bf` holds per line 30 letters per second in two tracks: the picture of the mouth (space: same) and the shape
  the points reach at that frame (`_`: still on the way). `CLI\xD0` in the `CCS\xC4` names in `clip` the face that speaks.

## Pick-ups (`ABN\xD3`)

`CMS\xC8` refers to the state object in the `cust` of the visible object (billboard).

| Chunk | Contents |
|--|--|
| `abns` | u32 count, u32 type |
| `abn2` | u32 on, f32 smallest scale (0.33), f32 largest (1.0), f32 distance in cm (200): it grows when you come closer |
| `abn4` | u32 comes back, f32 seconds (60), i32 how often (-1: never) |
| `abn5` | f32 radius squared (cm; 3600 becomes 100²), x, y, z of the centre above his feet: he takes what comes inside. Orig: 0x00491110 |

Types: 1–4 ammunition Vince, Joce, Steph, Dave; 5 life; 6 teddy bear (50 = a life); 7 energy of
SuperCyp (at most 240); 8 and 9 healing (at most 10); 10 save point; 11–0x2B mission items;
0x32–0x36 sight, elastic, lead bullet, grip, rubber. That the last five do what the cheats in
the same order do is derived and not checked in the code.

## Interface

`Scène` in `Cyprien.Sco` and `Main` in `main.Scn` have a camera `<Front>` with a plane in front of it
of 64 x 48 units at a distance of about 50. Fonts are textures of 16 x 8 cells,
bottom row first: a–z, A–Z, 0–9, punctuation, accented letters. Hidden parts
(face, lives, bears) appear in the original only when something changes.

As SuperCyp the weapon and green box disappear; the face stays for a few seconds without
the number of lives (seen in a recording of the original). The transformation uses `PCyp.FX.Trans1`
(beams of 10 x 2000 cm), `Trans5` (fanning out, 10 x 500 cm) and `Trans4` (glow up to 30 m).

## Sound

- `WAVE`: `fmt ` and `data` as in a WAV file; shared through references.
- `VOIC`: a voice. `!sfl` flags (1 loop, 2 at a place, 0x100 from a file, 0x80000000 plays
  from loading), `Aspi` pitch, `Aspa` left (-1) or right (1), `Afas` and `Afae` distances (cm)
  where it gets softer and stops, `Adas` how fast. Strength: `Afas / (Afas + (d - Afas) * Adas)`.
- `CS2\xC4` (equally loud everywhere) and `CS3\xC4` (at a source `CES\xC4`): `cvo2` volume, `cvo4` kind
  (0 effect, 1 voice, 2 music), `cvo6` flags (1 plays by itself, 4 starts over if already sounding).
  A source makes one sound at a time. Music is stored as a file name without folder in `@nam`.
- `CMS\xC4`: a choice among sounds. `cmsd` = {0 one after another, 1 in turn, 2 random; volume}, `cms0` loop.
- `CGS\xC4`: group with a shared volume, operated by logic type 83.
- Logic type 52 (`Son`), `asnd` = {0 once, 1 fixed time, 2 about that time; time; spread; fade in and
  out; starts by itself}. The two times are absent when they do not apply. All in tenths of seconds.
- Logic type 6 (`Animation`), `aan4` = {1, count, frame numbers}: sound at that frame of the animation.
- `CBH\xD3`, `CBHS`: sounds of enemies per state and per clip: {moment, from, width}. Moment is a
  frame number, or for a mix of two clips a percentage; from and width belong to the mix ratio.
- Cyprien: `KLC\xC2` and `KML\xC2`, `cct3` = {1, 1, source, `cent`, event, count, then per target {9, 0, kind,
  `cent`, action}}. Event 0x10002 clip starts, 0x10007 clip ends; action 0x10000 play, 0x10001 stop.
