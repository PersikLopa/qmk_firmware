# Dark Project KD87A

QMK firmware for the Dark Project KD87A ANSI TKL keyboard.

## Features

- Standard USB keyboard, NKRO, media keys, system controls, and mouse keys
- Per-key RGB Matrix lighting for all 87 keys
- Caps Lock, Scroll Lock, and Win Lock indicators
- Win Lock toggled with `Fn + Left GUI`
- Persistent keymap, lighting, macro, indicator, and debounce settings
- Stable USB serial number unique to each keyboard
- Separate `default` and VIA-enabled builds

The VIA build provides 16 configurable layers, 64 macro slots, RGB controls,
indicator brightness, and configurable debounce behavior. The keyboard
supports global and per-key debounce modes with an interval from 0 to 15 ms.

The manufacturer's desktop RGB software is not supported.

## Default Fn layer

| Key combination                   | Action                        |
| --------------------------------- | ----------------------------- |
| `Fn + Esc`                        | Clear persistent QMK settings |
| `Fn + F1` / `Fn + F2`             | Display brightness down / up  |
| `Fn + F3`                         | Launch media player           |
| `Fn + F4`                         | Open My Computer              |
| `Fn + F5`                         | Launch email client           |
| `Fn + F6`                         | Open web browser home page    |
| `Fn + F7` / `Fn + F9`             | Previous / next track         |
| `Fn + F8`                         | Play or pause                 |
| `Fn + F10`                        | Mute                          |
| `Fn + F11` / `Fn + F12`           | Volume down / up              |
| `Fn + Pause`                      | Toggle RGB lighting           |
| `Fn + Delete` / `Fn + Insert`     | Previous / next RGB effect    |
| `Fn + End` / `Fn + Home`          | RGB hue down / up             |
| `Fn + Page Down` / `Fn + Page Up` | RGB saturation down / up      |
| `Fn + Down` / `Fn + Up`           | RGB brightness down / up      |
| `Fn + Left` / `Fn + Right`        | RGB effect speed down / up    |
| `Fn + Left GUI`                   | Toggle Win Lock               |
| `Fn + Menu`                       | Toggle Fn layer lock          |

## VIA

Build the `via` keymap and load
[`kd87a.json`](kd87a.json) from this directory in VIA's Design tab.
VIA can then configure the keymap, macros, lighting, indicators, and debounce
settings.

## Building

From the QMK repository root:

```sh
make darkproject/kd87a:default
make darkproject/kd87a:via
```

Alternatively, use the QMK CLI:

```sh
qmk compile -kb darkproject/kd87a -km default
qmk compile -kb darkproject/kd87a -km via
```

## Flashing

Use [Belonit/m252-witmod-flasher](https://github.com/Belonit/m252-witmod-flasher)
to validate and flash the resulting firmware image.

The flasher can switch a running compatible firmware into the bootloader. To
enter the bootloader manually, disconnect the keyboard, hold `S + C + G`, and
reconnect it while keeping the keys pressed.
