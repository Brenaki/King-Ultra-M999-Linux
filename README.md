# M999

![M999 showing the DPI stages](docs/screenshot.png)

Configure the Redragon M999 mouse on Linux, from a window or from the
terminal. It sets the DPI stages and their colors, the polling rate,
debounce, lift-off distance, ripple control, angle snapping, the sleep
timers, and what each button does.

There is no official Linux software for this mouse. The protocol here was
read from the vendor's Windows driver and checked against a real mouse
(USB `320f:22a4`, 2.4G receiver `320f:226f`). It writes only the settings
record and the button map. It never touches the firmware.

## Permission

Linux lets only root open the mouse's configuration interface. Install the
udev rule once so your user can open it:

```sh
m999 udev | sudo tee /etc/udev/rules.d/70-m999.rules
sudo udevadm control --reload && sudo udevadm trigger
```

Without it, the window says so, and `sudo m999 …` still works.

## The window

`m999 open`, or M999 in the app launcher. Changes stay in the window until
you save them to the mouse.

| Key | Action |
| --- | --- |
| 1 – 4 | Show DPI, buttons, sensor or power |
| Space, Ctrl+S | Save the changes to the mouse |
| Ctrl+Z | Undo the changes not yet saved |
| R | Read the mouse again |
| ? | Show or hide the shortcuts |
| Q | Quit (asks first if there are unsaved changes) |

## The command line

Every setting the window has, with no display needed. Each command writes
right away, reads the mouse back to check it, and keeps the replaced
settings in `~/.local/state/m999/backups`. `--dry-run` shows what would
change, `--json` answers in JSON.

```sh
m999 show
m999 dpi 2 1600            # stage 2 at 1600 DPI
m999 color 2 00ff88
m999 stage 2               # use stage 2 now
m999 disable 7
m999 polling 1000
m999 debounce 8            # 6, 8 or 12 ms
m999 lod 1                 # 1 or 2 mm
m999 ripple off
m999 angle off
m999 sleep wireless 3 10   # light and deep sleep, in minutes
m999 button dpi volume-up
m999 button forward key:ctrl+c
m999 functions             # what a button can do
m999 restore ~/.local/state/m999/backups/record-….bin
```

`M999_DEMO=1 m999 open` opens the window with a simulated mouse.

## Build

Needs CMake, a C++17 compiler and Qt 6 (Base, Declarative, Concurrent, SVG).
On Arch: `sudo pacman -S base-devel cmake qt6-base qt6-declarative qt6-svg`.

```sh
bin/test
cmake --install build --prefix ~/.local
```

## License

MIT, see [LICENSE](LICENSE).

Not affiliated with or endorsed by Redragon. Redragon and M999 are trademarks
of their owners; they are named here only to say which mouse this works with.
Use it at your own risk: every write is backed up and checked, but it is not
the vendor's software.
