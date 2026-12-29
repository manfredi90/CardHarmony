# setup.json and keymap.txt

## setup.json

`CardHarmony/setup.json` describes devices and activities. Every field but `name` is optional.

```json
{
  "format": "cardharmony-setup-1",
  "devices": [
    {
      "name": "TV",
      "ir": "ir/TV.ir",
      "key_delay_ms": 300,
      "power_on_delay_ms": 3000,
      "power": { "type": "toggle", "toggle": "Power" },
      "keys": { "VolumeUp": "VolumeUp", "VolumeDown": "VolumeDown", "Select": "OK" },
      "pages": [
        [
          { "pos": "UL", "label": "HDMI 1", "seq": ["InputHdmi1"] },
          { "pos": "UR", "label": "Netflix", "seq": ["Home", "Down", "OK"] }
        ]
      ]
    }
  ],
  "activities": [
    {
      "name": "Watch TV",
      "on": ["TV", "Receiver"],
      "off": ["Blu-ray"],
      "inputs": ["TV/InputHdmi1", "Receiver/InputTv"],
      "keys": { "VolumeUp": "Receiver/VolumeUp", "ChannelUp": "TV/ChannelUp", "VolumeMute": ["Receiver/Mute"] },
      "pages": [[ { "pos": "UL", "label": "Night", "seq": ["Receiver/NightMode"] } ]]
    }
  ]
}
```

### Devices

- `name`: what the screen shows; activities refer to devices by it.
- `ir`: the device's Flipper `.ir` file, relative to the `CardHarmony` folder.
- `key_delay_ms`: the wait between two commands of a sequence sent to this device, counted from the end of the first one, its closing silence included (300 when absent; the converter writes 100, what a Harmony uses).
- `power_on_delay_ms`: after switching the device on, how long an activity waits before sending it its inputs (1000 when absent).
- `power`: `{"type": "none"}` (the default: the remote never switches it), `{"type": "toggle", "toggle": "<command>"}` or `{"type": "discrete", "on": "<command>", "off": "<command>"}`.
- `keys`: Logitech key name → command name in the device's `.ir` file. When a device has `keys`, only those keys do something in device mode. Without `keys`, every key looks for a command of the same name (`VolumeUp`, `Mute`, `1`, `OK`...).
- `pages`: screen pages, each a list of up to four buttons: `pos` is `UL`, `UR`, `LL` or `LR` (upper/lower, left/right), `label` what the screen shows, `seq` the commands in order. A command is `"<command>"` for the device itself or `"<device>/<command>"` for another one. Without `pages`, the screen buttons get the commands no key sends.

A sequence (`seq`, and an activity's `inputs` and `keys`) may also hold waits: `{"wait_ms": 3000}` between two commands takes the place of the device's `key_delay_ms`. `esc` stops a running sequence. Firmware before 0.6 skips the waits.

### Codes with a press, a held part and a toggle bit

In a raw signal of an `.ir` file CardHarmony also reads these optional lines, in microseconds like `data`. Other programs ignore them.

- `repeat`: what a held key sends after `data`, again and again. An empty `repeat:` means a held key sends nothing more. Without the line, a held key sends `data` again.
- `tail`: sent once when the key comes up, or at the end of a tap.
- `data_alt`, `repeat_alt`, `tail_alt`: the second version of a code with a toggle bit. The versions alternate at every send to that device.

In a list with an even number of values the last one is the closing silence: the next code waits for it.

### Activities

- `on`, `off`: the devices the activity switches on and off, in order. Only devices with a `power` other than `none` are switched; the remote remembers what is on, so a device already on is left alone.
- `inputs`: commands (and waits) sent after the devices are on, each waiting for its device's `power_on_delay_ms`.
- `keys`: Logitech key name → one command or a list of commands, as `"<device>/<command>"`.
- `pages`: as for a device, with `"<device>/<command>"` commands.

Devices in `ir/` that `setup.json` doesn't mention are added as simple devices.

### Logitech key names

`Number0` ... `Number9`, `DirectionUp`, `DirectionDown`, `DirectionLeft`, `DirectionRight`, `Select`, `Exit`, `Menu`, `VolumeUp`, `VolumeDown`, `VolumeMute`, `ChannelUp`, `ChannelDown`, `PrevChannel`, `Info`, `Guide`, `Enter`, `Red`, `Green`, `Yellow`, `Blue`, `Play`, `Pause`, `Stop`, `Rewind`, `FastForward`, `SkipBack`, `SkipForward`, `Record`.

## keymap.txt

`CardHarmony/keymap.txt` moves Logitech keys to other Cardputer keys, one per line, `<cardputer key>=<Logitech key name>`:

```
# guide on G, green on F
g=Guide
f=Green
```

Cardputer keys are written as they are printed: `a` ... `z`, `0` ... `9`, `-`, `=`, `[`, `]`, `\`, `;`, `'`, `,`, `.`, `/`, `tab`, `enter`, `del`, `space`. The keys of CardHarmony itself (`w` `e` `a` `s`, `tab`, `` ` ``/esc, and the `fn` combinations) keep their meaning in activities and devices.
