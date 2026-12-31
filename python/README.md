# Python client for PlaystationEnvironment

Watches and drives a running `PlaystationEnvironment` over TCP. Python 3.9 or newer, no
dependencies, typed.

```bash
python3 -m pip install ./python
```

Or without installing it, `PYTHONPATH=python/src python3 your_script.py`.

```python
from playstation_remote import Buttons, Pad, PlaystationClient

with PlaystationClient("127.0.0.1", 6970) as console:
    # Three frames of Cross and Right on pad 1; returns when they are over
    console.press_buttons(Buttons.CROSS | Buttons.RIGHT, frames=3)

    # Sticks need a DualShock in analog mode
    console.press_analog()
    console.hold_buttons(Pad(Buttons.R1, left=(0, 128)))

    lives = console.read_value(0x80010000, width=2)
    console.write_value(0x80010000, lives + 1, width=2)
    console.wait_memory_equals(0x80010004, 1, timeout_ms=5_000)

    console.read_framebuffer().save_ppm("picture.ppm")
    print(console.read_gpu_state())
    print(console.read_spu_state().voices[0])

    # Frame by frame: four frames, with Circle held for the first two
    console.set_lockstep(True)
    step = console.step_input(Buttons.CIRCLE, held_frames=2, total_frames=4)
    print(step.frame, len(step.memory))  # all of RAM; address= and length= for less
    console.set_lockstep(False)
```

| For | Methods |
|---|---|
| the game | `ping`, `restart_game`, `get_game_uptime_ms`, `get_game_uptime_frames`, `trigger_option_hotkey` |
| data shared with it | `get_execution_data`, `set_execution_data`, `get_game_data`, `get_flags`, `flag_set` |
| pads | `press_buttons`, `queue_press_buttons`, `hold_buttons`, `release_buttons`, `press_analog` |
| lockstep | `set_lockstep`, `step_input` |
| memory | `read_memory`, `write_memory`, `read_value`, `write_value`, `wait_memory_changed`, `wait_memory_equals` |
| hardware | `read_framebuffer`, `read_gpu_state`, `read_vram`, `read_gte`, `read_spu_state`, `read_sound_ram` |
| time | `wait_vsync`, `wait_hsync_count`, `wait_hsync_reach_line` |

Closing the connection lets go of the pads and ends lockstep. A client can be shared
between threads, but a request waits for the one before it to be answered.

A request that the server refuses raises `ServerError`, or `RemoteTimeoutError`, which is
also a `TimeoutError`, when what it waited for did not come. `ProtocolError` and
`ConnectionClosedError` mean that the connection is lost. Wrong arguments raise
`ValueError` before anything is sent.

[`../docs/remote-access-protocol.md`](../docs/remote-access-protocol.md) describes what
the commands do in detail.

## Tests

`ctest` runs them. By hand, the second line also plays a small game on a real console:

```bash
PYTHONPATH=python/src python3 -m unittest discover -s python/tests
PLAYSTATION_REMOTE_HOST=$PWD/build/playstation_environment_remote_host PYTHONPATH=python/src python3 -m unittest discover -s python/tests
```
