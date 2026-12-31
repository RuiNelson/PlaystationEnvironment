# Remote access protocol

While `boot()` runs, `PlaystationEnvironment` has a TCP server through which other
programs can watch and drive the console: tests, tools and automatic players. The
client in [`../python/`](../python/) wraps all of this.

It listens on port `6970`, on **all network interfaces, without asking who connects**.
Whoever can reach the port can read and change everything in the console, though
nothing else on the host. `setRemotePort()` before `boot()` chooses another port, and
`setRemotePort(0)` turns the server off.

There is one client at a time; others wait until it leaves. The server only ever sends
answers.

The format is that of
[`MegaDriveEnvironment`](https://github.com/RuiNelson/MegaDriveEnvironment), as are the
commands that do not depend on the console. Those for pads and hardware differ.

## Frames

All integers in requests and answers are unsigned, with the highest byte first, unless
said otherwise. Memory, VRAM and sound RAM come as the bytes they are, which the PS1
reads with the *lowest* byte first.

| Offset | Size | Request |
|---:|---:|---|
| 0 | 1 | `01` |
| 1 | 1 | protocol version, `01` |
| 2 | 1 | command |
| 3 | 1 | `00` |
| 4 | 4 | request ID, any number |
| 8 | 4 | length of the payload, at most 16 MiB |
| 12 | N | payload |
| 12+N | 1 | `03` |

An answer looks the same, with the command and the ID of the request, and begins with
`06` when it was carried out or `15` when it was refused. A refusal's payload is an error
code (u16) and an explanation in UTF-8.

| Code | Meaning |
|---:|---|
| 1 | malformed payload |
| 2 | unknown command |
| 3 | timeout |
| 4 | invalid argument |
| 5 | unavailable |
| 6 | too large |
| 7 | internal error |

The connection is closed after a request that does not have this format.

## Commands

Reserved bytes must be zero. Timeouts are in milliseconds of the host's time, and not
zero. A client that leaves ends whatever it was waiting for.

| Command | Name | Request | Answer |
|---:|---|---|---|
| `00` | `PING` | | |
| `01` | `RESTART_GAME` | timeout:u32 | once `run()` has begun again |
| `02` | `GET_GAME_UPTIME` | | milliseconds since the last start:u64 |
| `03` | `GET_EXECUTION_DATA` | | bytes |
| `04` | `SET_EXECUTION_DATA` | bytes | |
| `05` | `GET_GAME_UPTIME_FRAMES` | | VBlanks since the last start:u64 |
| `06` | `TRIGGER_OPTION_HOTKEY` | printable ASCII character:u8 | once the game has handled it |
| `07` | `GET_FLAGS` | | 128 bytes |
| `08` | `GET_GAME_DATA` | | bytes |
| `10` | `PRESS_BUTTONS` | pad 1, pad 2, frames:u32, timeout:u32 | when they are let go |
| `11` | `RELEASE_BUTTONS` | | |
| `12` | `SET_LOCKSTEP` | on:u8, reserved:3, timeout:u32 | once the console has stopped |
| `13` | `STEP_INPUT` | pad 1, pad 2, held frames:u32, total frames:u32, address:u32, length:u32, timeout:u32 | frame:u64, then the memory asked for |
| `14` | `HOLD_BUTTONS` | pad 1, pad 2 | |
| `15` | `QUEUE_PRESS_BUTTONS` | player:u8, reserved:1, pad, frames:u32 | the frame at which they are let go:u64 |
| `16` | `PRESS_ANALOG` | player:u8 | |
| `20` | `READ_MEMORY` | address:u32, length:u32 | bytes |
| `21` | `WRITE_MEMORY` | address:u32, bytes | |
| `22` | `WAIT_MEMORY_CHANGED` | address:u32, width:u8, reserved:3, timeout:u32 | value:u32 |
| `23` | `WAIT_MEMORY_EQUALS` | address:u32, width:u8, reserved:3, expected:u32, mask:u32, timeout:u32 | value:u32 |
| `30` | `READ_FRAMEBUFFER` | | [picture](#picture) |
| `31` | `READ_GPU_STATE` | | [GPU state](#gpu-state) |
| `32` | `READ_VRAM` | x:u16, y:u16, width:u16, height:u16 | pixels of 16 bits, row by row |
| `33` | `READ_GTE` | timeout:u32 | 32 data registers, then 32 control registers:u32 |
| `34` | `READ_SPU_STATE` | | [SPU state](#spu-state) |
| `35` | `READ_SOUND_RAM` | address:u32, length:u32 | bytes |
| `40` | `WAIT_VSYNC_COUNT` | count:u32, timeout:u32 | |
| `41` | `WAIT_HSYNC_COUNT` | count:u32, timeout:u32 | |
| `42` | `WAIT_HSYNC_REACH_LINE` | line:u16, reserved:2, timeout:u32 | |

### The game

`RESTART_GAME` turns the console off and on, as Ctrl+R does. The process, the window,
the connection, the disc and the memory cards stay. Lockstep ends and everything held is
let go.

The execution data is written by the client, and by the game if it likes; the game data
and the 1024 flags only by the game, through `remoteAccess()`. What they mean is the
game's business. Flag *n* is bit *n* mod 8 of byte *n* / 8. They stay across restarts and
connections, and the data can have up to 16 MiB.

`TRIGGER_OPTION_HOTKEY` does what the key does together with Alt/Option, which is
nothing with `setDebugUtilities(false)`. Letters are taken as lower case.

### Pads

A pad takes six bytes: buttons:u16, then left stick X, left stick Y, right stick X and
right stick Y as u8, from `00` for left or up through `80` for the middle to `FF`.

| Bit | Button | Bit | Button | Bit | Button | Bit | Button |
|---:|---|---:|---|---:|---|---:|---|
| 0 | Select | 4 | Up | 8 | L2 | 12 | Triangle |
| 1 | L3 | 5 | Right | 9 | R2 | 13 | Circle |
| 2 | R3 | 6 | Down | 10 | L1 | 14 | Cross |
| 3 | Start | 7 | Left | 11 | R1 | 15 | Square |

This is added to what the players do themselves. Sticks away from the middle take the
place of theirs. A game only gets to see sticks, L3 and R3 from a DualShock in analog
mode, which `PRESS_ANALOG` turns on and off like the button on the pad, unless the game
has locked it.

- `HOLD_BUTTONS` holds both pads like this until something else is held, pressed or
  released.
- `PRESS_BUTTONS` lets go of everything, presses both pads from the next VBlank on, for
  exactly this many frames, and answers when that is over.
- `QUEUE_PRESS_BUTTONS` does the same for one player (1 or 2) without waiting. Meanwhile
  it takes the place of what `HOLD_BUTTONS` holds. If a press of the same player is under
  way it begins one frame after that; if one only waits it takes its place.
- `RELEASE_BUTTONS`, lockstep, a restart and the end of the connection let go of
  everything.

### Lockstep

After `SET_LOCKSTEP` with 1 the console stops at the next VBlank, and at every one from
then on. `STEP_INPUT` lets it go on for the given number of frames, with the pads held
for the first ones of them, and answers with the memory as it then is; the length may be
0. It takes as long as the frames do, so `setTurboMultiplier()` makes it faster.

The answer comes when the program has handled the VBlank and waits for the next
interrupt. A program that waits in a loop of its own cannot be told from one that is
still working: it gets 10 ms, and may not be done with what it does for the frame if that
takes longer.

While the console is stopped, waiting for VBlanks or for pads to be let go times out.

### Memory

Addresses are those a program uses, in any segment. A range has to lie in RAM with its
mirrors, in the expansion region and the scratchpad, in the registers, or in the BIOS
ROM. Registers are read and written with the widest access that the address and the
length allow, with all it does to them: four bytes from a multiple of four are one
access of 32 bits. RAM can change while it is read, except in lockstep.

The wait commands look at a value of 1, 2 or 4 bytes about every millisecond, so a value
that is there for less time can be missed. `WAIT_MEMORY_EQUALS` waits until
`value & mask == expected & mask`.

### Hardware

`READ_FRAMEBUFFER` waits for the next picture, for up to 100 ms, so that it is a finished
one. In lockstep it gives the one of the VBlank that the console has stopped at.

The GTE is part of the CPU: `READ_GTE` waits until the program calls `pace()` or waits
for an interrupt. Everything else can be read while it stands still, as at a breakpoint.

The HBlank commands follow the console's clock, but the answer can be some milliseconds
late, which is many lines. `WAIT_HSYNC_REACH_LINE` waits for the HBlank before that line.

## Records

### Picture

Width:u16, height:u16, bytes in a row:u16, format:u8, reserved:u8. Format `01` has three
bytes a pixel: red, green, blue. The picture has the dots of the display mode, with the
television's border around the display area where that is smaller.

### GPU state

| Field | Type |
|---|---|
| GPUSTAT | u32 |
| display area in VRAM: x, y, width in dots, height | 4 × u16 |
| line the beam is at, lines of the frame | 2 × u16 |
| flags: bit 0 display on, 1 24-bit colour, 2 interlaced, 3 second field, 4 PAL, 5 in VBlank | u8 |
| reserved | u8 |
| drawing area: left, top, right, bottom, all inclusive | 4 × u16 |
| drawing offset: x, y | 2 × i16 |
| parameters of GP0(E1h) to GP0(E6h) | 6 × u32 |
| parameters of GP1(05h) to GP1(08h) | 4 × u32 |

### SPU state

The 320 registers from 1F801C00h to 1F801E7Fh:u16, as they read, without what reading
them does. Then for each of the 24 voices: the address in sound RAM, in bytes, that it
reads next:u32, the phase of its envelope:u8 (0 attack, 1 decay, 2 sustain, 3 release)
and three reserved bytes.
