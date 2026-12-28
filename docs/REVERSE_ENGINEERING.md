# Findings about the original

Examined: `EvilTwin.exe`, 1,495,040 bytes,
SHA-256 `8edfc934bf594ab3a9e2754d9cfb8b6d931b0d5e17a348b9f6608829c4df4f5d`. This is a
modified no-CD version of the patched English release. Addresses apply to this file only.

**Certainty:** *confirmed* = read in the code or emulated; *derived* = likely
interpretation; *external* = from the source of [AlphaYellow's widescreen fix](https://github.com/alphayellow1/AlphaYellowWidescreenFixes) (MIT).

## Structure

- 32-bit, MSVC 6, not packed, image base `0x400000`, no relocations. Ghidra finds 4205 functions. (confirmed)
- The exe holds the game logic. The "Phoenix 3D" engine is in separate DLLs: `fnx_core` is loaded through
  `Fnx_Init_Library` (`0x004D3B50`), plus `fnx_dx7` and `fnx_sound`, `fnx_sound_ds7`,
  `fnx_sound_a3d`. (confirmed) Those DLLs presumably read the models and textures. (derived)
- The camera FOV is in radians at `+0xCC` of the camera object in `fnx_dx7.dll`; `1.134464` (65°)
  occurs there as a fixed value. (external)
- The Z axis points up: horizontal directions are made by setting Z to 0 (`0x0049CE20`).
  (confirmed) Left- or right-handed is still open.

## Important addresses

| Address | Function |
|--|--|
| `0x00401040` | start-up, message loop, logos (`ubisoft.4xm`, `inutero.4xm`) |
| `0x00402D10` | one game frame; fixed update order per object class |
| `0x00405880` | computes deltaTime |
| `0x00411A10` / `0x00411940` | registers the 92 entity types, see `ENTITIES.md` |
| `0x00423060` | movement: speed, sliding (`CMVT`) |
| `0x00420540`, `0x00450610`, `0x004C9580` | place of a node: the user's, then its own, then the parent |
| `0x004B04D0` | a net swings on and throws him up |
| `0x00423A60` | movement: gravity, sliding along walls, integration (`CMVT`) |
| `0x0049CE20` | viewing direction of characters |
| `0x0049C0A0`–`0x004AA230` | characters and hero (derived; jump and ledge code still to be isolated) |
| `0x00406C40` | reads `[Key]=value` text files |
| `0x004CD060` / `0x004CD2E0` | opens / searches a `BFILE` |
| `0x0040D3D0` / `0x0040D2A0` | reads / writes `Config.Sav` (0x400 bytes) |
| `0x00490120`, `0x00490A30` | loads a pick-up, scale by distance |
| `0x004AD420` | adds an item to the inventory, with the maxima |
| `0x0047D100`, `0x0047DD50` | album: titles; per slot island, date, lives and bears |
| `0x00477350` | saves the game; outside the automatic slot that costs a save bonus (`0x004AD960`) |
| `0x004A8530`, `0x004A8EE0` | damage as Cyprien, as SuperCyp |
| `0x004A8F70`, `0x004A8FF0` | energy costs of SuperCyp: fireball 40 x charge, shockwave 50 |
| `0x004213D0` | kind of climbing face from `nco4`: 1 climbing wall, 2 pole (occurs in no level) |
| `0x00422280` | soft floor (`nco4` bit 0x10000): no hard landing (six levels have them) |
| `0x004A9C97`, `0x004A99E7` | state 27 "FallHit": 5 energy lost (`0x004A79C0`) and the stick off; on again when leaving it |
| `0x004A9B10` | moving the hero per state; flap flap hangs still in the air for 0.3 s |
| `0x00423060` | speed: towards the asked one at 3 (or 4) per second of the difference, the last bit at once; immediately in the air |
| `0x00423A60` | falling and knocks: displacement = walking + knock, the knock counting 1.5 times (`0x004DC40C`); measured: jump 1.98 m |
| `0x00432710`, `0x004A9B10` | turning to the stick: 2 to 30 per second towards the angle |
| `0x004AA230` | shockwave of the SuperJump: 9 m in 0.9 s, costs 50 energy, hits with detection 10 |
| `0x004ABC40` | energy always drains, as plain Cyprien too: one point per 50, per 4.16 with the death ray, per 6.25 hundredths of a second when charging; 50 was measured in a recording (about 2 per second) |
| `0x004A8BD0` | face by health: from 6, from 3, lower |
| `0x004A7AF0`, `0x004A7C20`, `0x004A7E50` | dying: on the ground, in water, falling for ever (hero actions 16, 25, 29) |
| `0x004A9080` | waits until the death animation is done; then property 7 "Mort" becomes true |
| `0x004AE880` | recovery after death |
| `0x004136A0` | order of one frame of the game logic |
| `0x004B42F0` / `0x004B5AD0` | property changed: rule queued / rule run |
| `0x00410840` | table of comparisons |
| `0x004B3AF0`–`0x004B3EB0` | BiState: on, off, set, update |
| `0x0048F850`, `0x0048FA40`, `0x0048FA80` | N-State: clips per state, up, down |
| `0x0048DE40`, `0x004CB110` | `Default.sce`: entrances, kept properties |
| `0x00496280` | TrigPhys update |
| `0x00497790`, `0x00498670` | Perso (enemy): read, write |
| `0x004A08A0`, `0x004A0230` | Perso: one step, change of state |
| `0x0049E760`, `0x0049C5E0`, `0x0049C7D0` | Perso: choose direction, speed, turn |
| `0x0049CB10`, `0x0049DD10` | Perso: random target, choice on a route |
| `0x0049FC20`, `0x0049FB80`, `0x0049B5A0` | Perso: hit, dead, coming back |
| `0x0049BA00`, `0x0049B600` | Perso: sleeping when Cyprien is far away |
| `0x0041DD80` | detector: does it see or reach Cyprien |
| `0x0042A5C0`, `0x0042AC00`, `0x0042B000` | face: reading mouth shape, pictures and shapes of an expression |
| `0x0042B660`, `0x0042A330` | face: other expression, other picture |
| `0x0042C1F0`, `0x0042A280` | face: picture of a speech sound |
| `0x0042C220`, `0x0042A2D0`, `0x0042A9E0` | face: shape of a speech sound, one step |
| `0x0042C260`, `0x0042C2B0` | face: every frame, blinking |
| `0x00429370`, `0x00429010`, `0x00429090` | lips: read, start, one step |
| `0x004554A0`, `0x00455390`, `0x00455550`, `0x00455710` | film: head looks at something, no longer, wanted direction, one step |
| `0x00420870`, `0x004208B0`, `0x0041D8C0`, `0x00421DB0` | which faces of the level block |
| `0x0040B080` | resets kept properties: all of them on a new game, otherwise those of a mission |
| `0x00451F80`, `0x00451FC0`, `0x00451FD0` | film: expression, blinking on, off |

Sound (`EvilTwin.exe` unless stated otherwise):

| Address | What |
|---|---|
| `0x00426F00` | reads `CS2`/`CS3` |
| `0x00427700` | volume: kind x group x sound |
| `0x00427830` | music out of `MusPath` |
| `0x00427AE0`, `0x00427FF0` | plays a sound; a source makes one at a time |
| `0x00426600`, `0x00426AC0`, `0x00426A40` | `CMS`: read, play, update |
| `0x00440F70`, `0x004416B0` | logic type `Son`: read, update |
| `0x004409F0`, `0x00440E10`, `0x00440E70` | group volume |
| `0x004BF0E0` | sound table of enemies |
| `0x0041BE20` | listener = camera |
| `fnx_sound_ds7.dll` `0x10001E2E` | strength and direction of 3D sound |

Differences: no Doppler effect (the free camera moves much faster than the old one) and a soft limiter
against distortion. The original's default balance between effects and music is not known.

## Drawing a level

- fnx_dx7.dll sets `D3DRENDERSTATE_CULLMODE` nowhere; the Direct3D 7 default (back faces removed)
  therefore applies. That is why levels have double faces with opposite sides.
- The background colour `$bgc` is read and set to black on loading (EvilTwin.exe 0x0040DF3F–0x0040DFA5).

## Frame rate: not what the project description assumed

The original **already** works with a variable deltaTime (global object `0x004F6E0C`, field `+0x6C`).
Below 20 FPS it computes with 0.05 s and slows the game down. Two things do depend on the frame rate:

1. **Accelerating** uses explicit Euler (`v += k·dt·(target − v)`), so the curve differs per frame rate.
2. **Sliding**: the damping of the ground material (`+0x98`) is applied once per *frame*,
   without deltaTime. At 144 FPS sliding therefore stops 3.6 times as fast as at 40 FPS.

`src/original/movement.h` holds the original behaviour and a variant that is the same at every frame rate.
40 FPS was chosen as the reference, because the game itself starts with 0.025 s (`0x004042B0`).
`tools/verify_against_original.py` compares the port with the emulated x86 code.

## File formats

| File | Contents | State |
|--|--|--|
| `lips_*`, `texts_*` (`BFILE`) | lip sync and subtitle times | reader done, see `src/original/bfile.h` |
| `Config.txt`, `Default.sce`, `Viewer.ini` | `[Key]=value` | reader done |
| `cines\voices_*\*.mp3` | voices | standard MP3 |
| `.4xm` | video | 4X Technologies; FFmpeg can read this format |
| `.4x3`, `.Scn`, `.Sco` | scenes, levels, objects | reader done, see [FORMATS.md](FORMATS.md); game logic too |
| `.csd` | cutscenes | still to be taken apart |

## Next step

The screens for map and items (`AIMA`, `AIIV`). The bosses are in [ENTITIES.md](ENTITIES.md#bosses).

## Cyprien's movement

From the rules in `Objects/Cyprien.Sco` (cm and seconds). Knocks and gravity count 1.5 times in the game.

| | Cyprien | SuperCyprien |
|--|--|--|
| walking, stick 0.2 to 1 | 0–500 | 300–700, charging 500–1250 |
| accelerate, brake | 3 (threshold 50), 4 (200) | 3 (100), 2 (400) |
| jump, gravity | 690, 1800 | 850, 2000 |
| button released after | 0.25 and 0.35 s: −150 each time | 0.20 and 0.25 s |
| hit from front or behind | 250 away, 350 up | 250, 450 |
| jump attack | bounce 500, then 100 | after 0.4 s 1500 forward, 800 down |

On the ground and until 0.1 s after he walks off it gravity is 1000; above 1700 he falls no faster.
Before he jumps he bends his knees for 11 frames of 1/60 s, out of a walk 3. When he turns round, he first slides
on until he stands still. Own choice: that turning always goes in steps of 1/60 s.

Shots (`Objects/Cyprien.Sco`): aimed (`PBLP.Tir`) 20 m/s, no drop, 4 s; unaimed (`PCyp.Tir`) 20 m/s, 2.5 upward, drop 12 m/s²
(does not occur here: there is always aiming); fireball (`SCyp.FB.Lnch`) 20 m/s, 10 s. Radius always 10 cm. Not found, so an own
value: how long he is invulnerable after a hit (1.5 s).

## Light and mirroring

| Address | What |
|--|--|
| `fnx_dx7.dll 0x100050EE` | the world is right-handed: `CULLMODE` 2 |
| `fnx_dx7.dll 0x100011D0` | states of a material |
| `fnx_core.dll 0x10010F90`, `0x1003E240`; `fnx_dx7.dll 0x1000ED5B`, `0x10011E4D` | lamps are converted per body part with the transposed matrix, also when the model is scaled |

## Hard landing

From `Objects/Cyprien.Sco`: if he falls at 1700 cm/s or faster, `- CypCht.Max.Bcl -` plays and the speed does not
increase further. If he comes down like that, `- CypCht.Max.Rcp -` follows once (2.3 s) with sound `PCyp.Tete.Chute`, a cloud of dust
(`PCyp.FX.Hop`) and stars (`PCyp.FX.Sta1`, `PCyp.FX.Sta2`); he loses 5 of his 10 energy and cannot
move. Not on a soft floor. SuperCyp comes down with `- Chute.Rcp -`, unharmed.

Own choice: he stays steerable in the air; the original turns the stick off during that fall too.

## Dying

- The life is taken at once, at the start (`0x004AD960`). SuperCyprien first becomes Cyprien again (`0x004A65A0`), except where he stays super.
- On the ground `- CypDie -`; in water `- CypWat.Die.Imp -` and then `- CypWat.Die.Bcl -`, 20 cm lower; falling `- CypCht.Inf.Bcl -`,
  straight through everything. SuperCyprien has `- Die -` and `- Cht.Inf.Bcl -`.
- When the animation is done (when falling at once), black closes in 2.4 s and opens again in 2.7 s: a plate with a hole in the shape
  of a head ("Tête" in `Objects/Cyprien.Sco`, clips `I_FadeIn` and `I_FadeOut`). The same transition is used between levels.
- Without lives comes mission 8, level 1: `main/gameover.scn`, and then the menu.
- Own choices: the camera does not fall with him, the hole adapts to widescreen, and he is invulnerable until the picture is open again.

## Special shots, the bubble and small things

| Address | What |
|---|---|
| `0x004AAD00`, `0x004AAB50` | Vince's shot lands / its root: 15 s, five at most; reach² is 3 × age in hundredths, up to 300 |
| `0x004AB940`, `0x004AB7D0` | Dave's shot lands / its ball: 10 s, radius 100 cm, tested 40 cm above the feet; `0x004A424E` ignores hits inside |
| `0x004AB250`, `0x004AB590`, `0x004AB390` | Steph's plane: off, flight, end |
| `0x004A4140`, `0x004A41F0` | the wind on the plane, set and taken away |
| `0x004AAEB0`, `0x004AB040` | into Joey's bubble and out of it: 600 cm/s, a hop of 200 |
| `0x0040DEF5` | `main/loading/loading-N.4x3`, one for each island; a scene file with a camera that looks along -Z |

| `0x0048BEC0`, `0x0048B500` | Cyprien's hair: locks of the vertices of the bone `cuir`, a chain of sways per lock; `ahai` gives factor/100, the longest and the shortest sway (squared) |
| `0x004334E0`, `0x00433D60` | ribbons of light ("ATRL", the chunk `ctrl`): 10 kept states of an edge of 1.4 m behind two spikes of the giant, 6 pieces between two of them; how it is mixed with the picture and fades is our choice |
| `0x004AE1D2`, `0x004AE96C`, `0x004A9093` | "Person. changé": set for one step when he changes |

The inventory and the map are the layers `I_Inv_Lay00` and `I_Map_Lay00` of `Cyprien.Sco`; which object lies in which place follows the order of the hero's properties (our choice: the first nine that he has). The logo films are read by `original/fourxm.cpp`.
