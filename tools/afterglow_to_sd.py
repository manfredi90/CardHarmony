#!/usr/bin/env python3
"""Turn an Afterglow project into a CardHarmony SD folder.

    python afterglow_to_sd.py

asks for the project and writes the CardHarmony folder next to this script, ready for the
SD card. The questions can be skipped:

    python afterglow_to_sd.py <project.afterglow | project.json>
    python afterglow_to_sd.py <project> <SD root>       write <SD root>/CardHarmony
    ... --force                                         go on even if the format is new

It writes setup.json and one Flipper .ir file per device in ir/. The database folder (db/)
and any other file are left alone. Nothing is written before the whole project has been
converted, and everything that could not be converted is listed at the end.

Every command is written as raw timings, with what the Harmony itself keeps for it: what a
press sends (as many copies as the device needs), what a held key repeats, what follows its
release, and the second version of the codes that change at every press. Those last ones are
CardHarmony's own additions to the .ir format, see docs/setup.md; other programs skip them.
"""
import json
import os
import re
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
POSITIONS = ("UL", "UR", "LL", "LR")
VOLUME_KEYS = ("VolumeUp", "VolumeDown", "VolumeMute")
YES = ("y", "yes")
MARKER = "from Afterglow"  # in the header of every .ir file written here
OLD_MARKER = "da Afterglow"  # the same, before 0.8

# The formats this script was written for (Afterglow 0.3.0).
BUNDLE, DEVICE = "afterglow-project-bundle/1", "afterglow-project-device/1"
SIGNAL, PROTOCOL = "afterglow-ir-signal/1", "afterglow-ir-protocol/1"

# Afterglow's name for a key -> CardHarmony's, where they differ.
KEY_NAMES = {"NumberEnter": "Enter"}
# The remote keys CardHarmony's default keymap has on the Cardputer's keyboard.
CARD_KEYS = frozenset(["Number%d" % n for n in range(10)] + """Enter DirectionUp DirectionDown
DirectionLeft DirectionRight Select Exit Menu Guide Info VolumeUp VolumeDown VolumeMute
ChannelUp ChannelDown PrevChannel Red Green Yellow Blue Play Pause Stop Rewind FastForward
SkipBack SkipForward Record""".split())
# Logitech's pages, and Afterglow's, show these even when a key sends them.
ON_PAGE_ANYWAY = ("Return", "Home")


# The fields a device and an activity have in the known format. Others are listed when the
# format is a new one, as a hint of what changed.
DEVICE_FIELDS = frozenset("""schema id label manufacturer mfr maker model names type source signals commands
screen_buttons icons native portable_protocol_definitions power_cmd power_on_cmd power_off_cmd power_off_steps
power_delay press_interkey press_minimum inter_device_delay input_delay app_power_delay always_on inputs
online_inputs input_cycle control_states states numeric properties free_keys_filled inputs_edited""".split())
ACTIVITY_FIELDS = frozenset("""schema id label type activity_button display volume control roles input enter leave
power_on_devices power_off_devices power_leave_devices power_off_all bound_keys hard_macros soft_buttons
screen_groups image_buttons channels channel_confirm channels_via_numeric layouts properties
properties_complete""".split())


class Problem(Exception):
    """Something to tell the user in one line."""


def merge(pulses):
    """Signed durations with neighbours of the same kind joined."""
    out = []
    for x in pulses:
        if out and (out[-1] > 0) == (x > 0):
            out[-1] += x
        elif x:
            out.append(x)
    return out


# ------------------------------------------------------------------ protocol signals
# A device added from Afterglow's database holds no timings: each command is a protocol's
# name and its values, and the project carries the protocols' definitions. A definition is
# a set of bursts, alphabets that spell bits with them, frames made of fields, and which
# frames a press and a hold send.

def number(v):
    """A value inside a protocol's definition: a number, or text such as "0x1F" or "7A"."""
    if isinstance(v, str):
        try:
            return int(v, 0)
        except ValueError:
            return int(v, 16)
    if isinstance(v, bool) or not isinstance(v, int):
        raise ValueError("value %r is not a number" % (v,))
    return v


def render_frame(spec, item, values, toggles):
    frame = spec["frames"][item["frame"]]
    known = dict(values)
    widths = {n: p["bits"] for n, p in (spec.get("parameters") or {}).items()}
    for name, p in (frame.get("parameters") or {}).items():
        widths[name] = p["bits"]
        if name in (item.get("bind") or {}):
            known[name] = values[item["bind"][name]]
        else:
            known[name] = number(item["arguments"][name])
    out = []
    for seg in frame["segments"]:
        if "burst" in seg:
            out += spec["bursts"][seg["burst"]]
            continue
        if "field" in seg:
            width, offset = widths[seg["field"]], seg.get("offset", 0)
            value = known[seg["field"]]
            if not 0 <= value < 1 << width:
                raise ValueError("%s = %s does not fit in %d bits" % (seg["field"], value, width))
            bits = seg.get("bits", width - offset)
            value = value >> offset & (1 << bits) - 1
        elif "state" in seg:
            value, bits = toggles[seg["state"]], 1
        else:
            value, bits = number(seg["constant"]), seg["bits"]
        if seg.get("transform", "identity") == "invert":
            value ^= (1 << bits) - 1
        text = format(value, "0%db" % bits)
        if seg.get("order", "lsb") == "lsb":
            text = text[::-1]
        alphabet = spec["alphabets"][seg.get("alphabet", "bits")]
        n = alphabet["bits_per_symbol"]
        if bits % n:
            raise ValueError("a field of %d bits with symbols of %d" % (bits, n))
        for i in range(0, bits, n):
            out += spec["bursts"][alphabet["symbols"][text[i:i + n]]]
    out = merge(out)
    missing = (frame.get("minimum_period_us") or 0) - sum(map(abs, out))
    return merge(out + [-missing]) if missing > 0 else out


def protocol_parts(signal, definitions, minimum):
    """(carrier, versions): a version is (press, held, release), and there are two when the
    protocol has a bit that changes at every press."""
    name = signal.get("protocol")
    if name not in definitions:
        raise ValueError("protocol %s has no definition" % name)
    spec = definitions[name]
    if spec.get("modulation", {}).get("kind") != "carrier":
        raise ValueError("protocol %s has no carrier" % name)
    # a command's own values, when they are text, are hexadecimal as the editor shows them
    values = {k: int(v, 16) if isinstance(v, str) else number(v) for k, v in signal["parameters"].items()}
    sequence = signal.get("transmission") or spec.get("transmission")
    if sequence is None:
        frames = spec["frames"]
        sequence = {"press": [{"frame": "press"}],
                    "hold": [{"frame": "repeat" if "repeat" in frames else "press"}]}

    def spread(items):
        return [{k: v for k, v in it.items() if k != "count"}
                for it in items or [] for _ in range(it.get("count", 1))]
    press, hold, release = (spread(sequence.get(k)) for k in ("press", "hold", "release"))
    # the fewest frames this device needs in a press: only for a press that is its hold
    # frame repeated, and for Samsung's, as Afterglow builds them
    if isinstance(minimum, int) and minimum > 1:
        if name == "samsung32" and len(press) == 1:
            press = press * minimum
        elif hold and press == hold * (len(press) // len(hold)) and len(press) // len(hold) < minimum:
            press = hold * minimum
    press = press + hold * int(sequence.get("hold_minimum") or 0)

    states = spec.get("state") or {}
    if any(d.get("kind", "toggle") != "toggle" or d.get("advance", "press") != "press" for d in states.values()):
        raise ValueError("protocol %s changes in a way this script does not know" % name)
    versions = []
    for flip in (1, 0) if states else (0,):
        toggles = {n: d.get("initial", 0) ^ flip for n, d in states.items()}
        versions.append(tuple(sum((render_frame(spec, item, values, toggles) for item in part), [])
                              for part in (press, hold, release)))
    return spec["modulation"]["carrier_hz"], versions


def waveform_parts(signal):
    """The same of a signal kept as timings, as those read from a remote are."""
    versions = []
    for rec in [signal] + ([signal["alternate"]] if signal.get("alternate") else []):
        pulses, cut = rec["pulses_us"], rec.get("sections")
        if cut:
            a = cut["intro_pulses"]
            b = a + cut["repeat_pulses"]
            # without a press of its own, a press sends the repeating part
            versions.append((pulses[:a] or pulses[a:b], pulses[a:b], pulses[b:]))
        else:
            versions.append((pulses, [], []))
    return signal.get("carrier_hz") or 38000, versions


def tidy(press, held, tail):
    """Parts that start with a mark and end with their silence, as the firmware plays them."""
    press, held, tail = merge(press), merge(held), merge(tail)
    while press and press[0] < 0:
        press.pop(0)
    if not press:
        raise ValueError("a code with no data")
    if held and held[0] < 0:  # its opening silence comes before every repeat: after the press, and after each
        lead = held.pop(0)
        press, held = merge(press + [lead]), merge(held + [lead]) if held else []
    if tail and tail[0] < 0:
        press = merge(press + [tail.pop(0)])
    if press[-1] > 0:
        press.append(-40000)
    if held and held[-1] > 0:
        held.append(-40000)
    return press, held, tail


def ir_parts(signal, definitions, minimum):
    """(carrier, versions) of a signal, ready to be written."""
    kind = signal.get("kind")
    if kind == "protocol":
        carrier, versions = protocol_parts(signal, definitions, minimum)
    elif kind == "waveform":
        carrier, versions = waveform_parts(signal)
    else:
        raise ValueError("a code of type %s" % kind)
    return round(carrier), [tidy(*v) for v in versions]


def ir_text(carrier, versions):
    out = ["type: raw", "frequency: %d" % carrier, "duty_cycle: 0.330000"]
    for suffix, (press, held, tail) in zip(("", "_alt"), versions):
        for key, part in (("data", press), ("repeat", held), ("tail", tail)):
            if part or key != "tail":  # an empty "repeat" says that a held key sends nothing more
                out.append((key + suffix + ": " + " ".join(str(abs(x)) for x in part)).rstrip())
    return "\n".join(out) + "\n"


# ------------------------------------------------------------------ project

def load_project(path):
    """The project and the list of formats in it that this script does not know."""
    found = []
    try:
        if zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                project = json.loads(z.read("project.json"))
                found.append(("project", json.loads(z.read("manifest.json")).get("schema"), BUNDLE))
        else:
            with open(path, encoding="utf-8") as f:
                project = json.load(f)
        devices = project["devices"]
        project["activities"]
    except OSError as e:
        raise Problem("cannot open the project (%s)" % e)
    except (KeyError, TypeError, ValueError, zipfile.BadZipFile):
        raise Problem("this file is not an Afterglow project: " + path)
    for d in devices:
        found.append(("devices", d.get("schema"), DEVICE))
        found += [("codes", s.get("schema"), SIGNAL) for s in (d.get("signals") or {}).values()]
        found += [("protocols", p.get("schema"), PROTOCOL)
                  for p in (d.get("portable_protocol_definitions") or {}).values()]
    return project, sorted({(what, str(got), want) for what, got, want in found if got != want})


def safe_file_name(name):
    return re.sub(r'[^\w .-]', "_", name).strip(" .") or "device"


def typed(value, kind, what, rows=None):
    """value when it is a kind (or missing), with every item one of rows; an unexpected
    shape must stop the conversion, not pass for an empty one."""
    if value is None:
        return kind()
    if not isinstance(value, kind) or (rows and any(x is not None and not isinstance(x, rows) for x in value)):
        raise ValueError(what)
    return value


def slots_of(row):
    s = row[4] if len(row) > 4 else None
    s = s if isinstance(s, list) else [s] if s else []
    return [KEY_NAMES.get(k, k) for k in s]


PRESS = re.compile(r"^(.*) \((press|\d+)\)$")


class Converter:
    def __init__(self, project, taken=()):
        self.project = project
        self.taken = {t.lower() for t in taken}  # .ir names on the card that are not ours
        self.lost, self.notes = [], []           # what is missing, what to know
        self.files = {}
        self.by_id = {}
        self.total = self.done = 0
        self.setup = {"format": "cardharmony-setup-1", "source": "afterglow", "devices": [], "activities": []}
        names = set()
        for d in typed(project.get("devices"), list, "devices", dict):
            self.device(d, names)
        for a in typed(project.get("activities"), list, "activities", dict):
            self.activity(a)

    # --- devices

    def device(self, device, names):
        # "/" separates device and command in setup.json, and devices are told by name
        label = wanted = str(device.get("label") or device.get("id")).replace("/", "-").strip()
        n = 2
        while label.lower() in names:
            label, n = "%s %d" % (wanted, n), n + 1
        names.add(label.lower())
        if label != wanted:
            self.notes.append("%s: name used twice, on the Cardputer it is called %s" % (wanted, label))

        signals = typed(device.get("signals"), dict, "signals")
        if not signals:
            self.lost.append("%s: the device has no codes" % label)
        definitions = device.get("portable_protocol_definitions") or {}
        bodies = {}
        for name, signal in signals.items():
            self.total += 1
            try:
                bodies[name] = ir_parts(signal, definitions, device.get("press_minimum"))
                self.done += 1
            except (ValueError, KeyError, TypeError, IndexError) as e:
                self.lost.append("%s: command %s has no code (%s)" % (label, name, e))

        # "Menu (press)" and its kin are only the press of a command, which Afterglow keeps
        # for sequences. CardHarmony never repeats in a sequence, so when the press is the
        # plain command's one entry does for both.
        def press_only(parts):
            return parts[0], [v[0] for v in parts[1]]

        rename = {}
        for name in bodies:
            m = PRESS.match(name)
            if not m:
                continue
            base = m.group(1)
            if base in bodies:
                if press_only(bodies[base]) == press_only(bodies[name]):
                    rename[name] = base
            elif base not in rename.values():
                rename[name] = base

        # The firmware reads names without spaces at the ends: two that only differ there
        # must not become one.
        final, text, written = {}, [], {}
        for name, body in bodies.items():
            body = bodies.get(rename.get(name), body)  # the plain command's, not its press-only twin's
            base = " ".join(rename.get(name, name).split()) or "command"
            short, n = base, 2
            while short in written and press_only(written[short]) != press_only(body):
                short, n = "%s (%d)" % (base, n), n + 1
            if short not in written:
                written[short] = body
                text.append("name: %s\n%s" % (short, ir_text(*body)))
            final[name] = short
        name_of = final.get  # a command's name in the .ir file, None when it has no code there
        stem = base = safe_file_name(label)
        n = 2
        while stem.lower() + ".ir" in self.taken or stem + ".ir" in self.files:
            stem, n = "%s %d" % (base, n), n + 1
        self.files[stem + ".ir"] = ("Filetype: IR signals file\nVersion: 1\n#\n# %s - %s\n#\n"
                                    % (label, MARKER)) + "#\n".join(text)

        rows = [r for r in typed(device.get("commands"), list, "commands", list) if r]
        keys = {}  # a key two commands name sends the first
        for r in rows:
            for k in slots_of(r):
                if k not in keys and name_of(r[0]):
                    keys[k] = name_of(r[0])
        self.by_id[str(device.get("id"))] = {"label": label, "name_of": name_of, "keys": keys, "spec": device}

        if device.get("screen_buttons") is not None:
            shown = [(b[1] or b[0], b[0]) for b in
                     typed(device["screen_buttons"], list, "screen_buttons", list) if b]
        else:
            # as on the remote: what a key sends is not on the screen too
            sender = {}
            for r in rows:
                for k in slots_of(r):
                    sender.setdefault(k, r[0])
            shown = [(r[1], r[0]) for r in rows if len(r) > 1 and r[1] and
                     (r[0] in ON_PAGE_ANYWAY or not any(c == r[0] and k in CARD_KEYS for k, c in sender.items()))]
        buttons = [(lab, ["%s/%s" % (label, name_of(c))]) for lab, c in shown if name_of(c)]

        on, off, toggle = (device.get(k) for k in ("power_on_cmd", "power_off_cmd", "power_cmd"))
        power = {"type": "none"}
        if (on or toggle) and (off or toggle):
            on, off = name_of(on or toggle), name_of(off or toggle)
            if not on or not off:
                self.lost.append("%s: power on or off, the command has no code" % label)
            elif on == off:
                power = {"type": "toggle", "toggle": on}
            else:
                power = {"type": "discrete", "on": on, "off": off}
            if len(device.get("power_off_steps") or []) > 1:
                self.lost.append("%s: power off in several commands, only %s is sent" % (label, off))
        out = {"name": label, "ir": "ir/%s.ir" % stem, "power": power, "keys": keys, "pages": self.pages(buttons),
               # Between two commands of a sequence a Harmony waits a tenth of a second after
               # the first one's closing silence. The project's own "pause between commands"
               # (press_interkey) is only for its Help and its favourite channels.
               "key_delay_ms": 100}
        if device.get("power_delay") is not None:
            out["power_on_delay_ms"] = int(device["power_delay"])
        self.setup["devices"].append(out)

    @staticmethod
    def pages(buttons):
        return [[{"pos": POSITIONS[j], "label": lab, "seq": seq} for j, (lab, seq) in enumerate(buttons[i:i + 4])]
                for i in range(0, len(buttons), 4)]

    # --- steps

    def command(self, did, name, where):
        dev = self.by_id.get(str(did))
        final = dev and dev["name_of"](name)
        if not final:
            self.lost.append("%s: command %s%s" % (where, dev["label"] + "/" if dev else "", name))
            return []
        return ["%s/%s" % (dev["label"], final)]

    def input(self, did, value, where):
        dev = self.by_id.get(str(did))
        what = "%s: input %s%s" % (where, dev["label"] + " " if dev else "", value)
        entry = next((e for e in (dev["spec"].get("inputs") if dev else None) or []
                      if isinstance(e, list) and e[0] == value), None)
        if entry is None or len(entry) < 2 or not entry[1]:
            cycle = dev and value in ((dev["spec"].get("input_cycle") or {}).get("values") or [])
            self.lost.append(what + (" (reached only by stepping through the inputs)" if cycle else ""))
            return []
        out = []
        for s in entry[1] if isinstance(entry[1], list) else [entry[1]]:
            if isinstance(s, str):
                out += self.command(did, s, what)
            elif "delay_ms" in s:
                out.append({"wait_ms": int(s["delay_ms"])})
            elif "command" in s:
                out += self.command(did, s["command"], what)
            else:
                self.lost.append("%s: a step (%s)" % (what, json.dumps(s, ensure_ascii=False)))
        settle = int(dev["spec"].get("input_delay") or 0)
        return out + ([{"wait_ms": settle}] if settle and out else [])

    def number(self, did, value, where):
        dev = self.by_id.get(str(did))
        out = []
        for digit in str(value):
            rows = [r for r in (dev["spec"].get("commands") if dev else None) or [] if r]
            key = "Number" + digit
            name = next((r[0] for r in rows if key in slots_of(r)), None) or \
                next((n for n in (key, digit) if any(r[0] == n for r in rows)), None)
            if name is None:
                self.lost.append("%s: number %s, there is no key %s" % (where, value, digit))
                return []  # half a number is worse than none
            out += self.command(did, name, where)
        return out

    def steps(self, macro, where):
        out = []
        for s in typed(macro, list, "sequence", list):
            kind = s[0] if s else None
            if kind == "command":
                out += self.command(s[1], s[2], where)
                if len(s) > 4 and s[4]:
                    self.lost.append("%s: %s should be held for %s ms, it is sent once" % (where, s[2], s[4]))
            elif kind == "delay":
                out.append({"wait_ms": int(s[2])})
            elif kind == "input":
                out += self.input(s[1], s[2], where)
            elif kind == "number":
                out += self.number(s[1], s[2], where)
            elif kind:
                self.lost.append("%s: a step of type %s" % (where, kind))
        # waits alone do nothing
        return out if any(isinstance(x, str) for x in out) else []

    # --- activities

    def activity(self, a):
        label = str(a.get("label") or a.get("id"))
        known = lambda ids: [str(i) for i in ids or [] if str(i) in self.by_id]
        display, control = a.get("display"), a.get("control")
        volume = a.get("volume", display)

        # Without a list of its own an activity switches on the devices it uses; every
        # device it neither switches on nor leaves alone is switched off.
        roles = [display, volume, control] + list((a.get("roles") or {}).values())
        plan = a.get("power_on_devices")
        steady = {i for i, d in self.by_id.items() if d["spec"].get("always_on")}
        left = set(known(a.get("power_leave_devices")))
        on = [i for i in dict.fromkeys(known(roles if plan is None else plan)) if i not in steady | left]
        off = [i for i in self.by_id if i not in steady | left and i not in on]
        names = lambda ids: [self.by_id[i]["label"] for i in ids]

        start = list(typed(a.get("enter"), list, "enter", list))
        if a.get("input"):
            start.append(["input"] + list(a["input"]))
        start = [s for s in start if s and s[0] == "input"] + [s for s in start if s and s[0] != "input"]
        inputs = self.steps(start, "%s, start" % label)
        for field, what in (("leave", "commands at the end"), ("channels", "favourite channels"),
                            ("image_buttons", "favourite buttons with a logo")):
            if a.get(field):
                self.lost.append("%s: %d %s" % (label, len(a[field]), what))

        keys = {}
        own = lambda did: self.by_id[str(did)]["keys"] if str(did) in self.by_id else {}
        routed = {k: (volume, c) for k, c in own(volume).items() if k in VOLUME_KEYS}
        mine = own(control)
        for k, c in mine.items():
            routed.setdefault(k, (control, c))
        # the keys Logitech fills in from the control device
        for k, pad in (("UpArrow", "DirectionUp"), ("DownArrow", "DirectionDown")):
            if k not in mine and pad in mine:
                routed.setdefault(k, (control, mine[pad]))
        if "ChannelUp" in mine and mine["ChannelUp"] == mine.get("DirectionUp"):
            for k, skip in (("ChannelUp", "SkipForward"), ("ChannelDown", "SkipBack")):
                if skip in mine:
                    routed[k] = (control, mine[skip])
        if "Exit" not in routed and str(control) in self.by_id:
            name = self.by_id[str(control)]["name_of"]("Exit")
            rows = self.by_id[str(control)]["spec"].get("commands") or []
            if name and any(r and r[0] == "Exit" and not slots_of(r) for r in rows):
                routed["Exit"] = (control, name)
        bound = a.get("bound_keys")
        bound = None if bound is None else [KEY_NAMES.get(k, k) for k in bound]
        macros = {KEY_NAMES.get(k, k): m for k, m in typed(a.get("hard_macros"), dict, "hard_macros").items()}
        for k in list(routed) + [m for m in macros if m not in routed]:
            if k in macros:
                seq = self.steps(macros[k], "%s, key %s" % (label, k))
            elif bound is None or k in bound:
                seq = ["%s/%s" % (self.by_id[str(routed[k][0])]["label"], routed[k][1])]
            else:
                continue
            if seq:
                keys[k] = seq[0] if len(seq) == 1 else seq

        entries = [b for _, group in a["screen_groups"] for b in group] if a.get("screen_groups") \
            else typed(a.get("soft_buttons"), list, "soft_buttons", (dict, list))
        buttons = []
        for b in entries:
            if b is None:
                continue  # a gap: the pages close up
            if isinstance(b, dict):
                lab, macro = b.get("label") or "", b.get("macro") or [["command", b.get("device"), b.get("command")]]
            else:
                lab, macro = b[0], [["command", b[1], b[2]]]
            seq = self.steps(macro, "%s, button %s" % (label, lab))
            if seq:
                buttons.append((lab, seq))
            else:
                self.lost.append("%s: the whole button %s" % (label, lab))
        self.setup["activities"].append({"name": label, "on": names(on), "off": names(off), "inputs": inputs,
                                         "keys": keys, "pages": self.pages(buttons)})

    def unknown_fields(self):
        """Fields this script has never seen, for a project of a newer format."""
        for kind, items, fields in (("in devices", "devices", DEVICE_FIELDS),
                                    ("in activities", "activities", ACTIVITY_FIELDS)):
            new = sorted({k for x in self.project.get(items) or [] for k in x} - fields)
            if new:
                self.lost.append("new fields %s that this script cannot read: %s" % (kind, ", ".join(new)))

    def summary(self):
        out = []
        for d in self.setup["devices"]:
            out.append("  %s: %d keys, %d screen buttons" % (d["name"], len(d["keys"]), sum(map(len, d["pages"]))))
        for a in self.setup["activities"]:
            out.append("  activity %s: %d keys, %d screen buttons, turns on %d, turns off %d, %d commands at the start"
                       % (a["name"], len(a["keys"]), sum(map(len, a["pages"])), len(a["on"]), len(a["off"]),
                          sum(isinstance(s, str) for s in a["inputs"])))
        out.append("Codes: %d of %d" % (self.done, self.total))
        if self.notes:
            out += ["Good to know:"] + ["  - " + n for n in self.notes]
        if self.lost:
            out += ["WARNING, not converted (%d):" % len(self.lost)] + ["  - " + n for n in self.lost]
        else:
            out.append("Everything was converted.")
        return "\n".join(out)


# ------------------------------------------------------------------ the card's folder

def ours(path):
    """Whether an .ir file was written by an earlier conversion."""
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return any(l.startswith("# ") and l.rstrip().endswith(("- " + MARKER, "- " + OLD_MARKER)) for l, _ in zip(f, range(8)))
    except OSError:
        return False


def write(conv, root):
    """Write everything beside the old files first, then put it in their place."""
    ir = os.path.join(root, "ir")
    os.makedirs(ir, exist_ok=True)
    todo = [(os.path.join(ir, n), t) for n, t in conv.files.items()]
    todo.append((os.path.join(root, "setup.json"), json.dumps(conv.setup, ensure_ascii=False, indent=1)))
    try:
        for path, text in todo:
            with open(path + ".tmp", "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
        for path, _ in todo:
            os.replace(path + ".tmp", path)
    except OSError as e:
        raise Problem("could not write (%s)" % e)
    finally:
        for path, _ in todo:
            if os.path.exists(path + ".tmp"):
                os.remove(path + ".tmp")


def ask_project():
    found = sorted((n for n in os.listdir(HERE) if n.lower().endswith(".afterglow")),
                   key=lambda n: -os.path.getmtime(os.path.join(HERE, n)))
    if found:
        print("Found: " + found[0])
    while True:
        p = input("Afterglow project" + (" (Enter to use this one)" if found else "") + ": ").strip().strip('"')
        if p or found:
            return p or os.path.join(HERE, found[0])


def main(args):
    force = "--force" in args
    args = [a for a in args if a != "--force"]
    if len(args) > 2 or any(a.startswith("-") for a in args):
        sys.exit(__doc__)
    project, unknown = load_project(args[0] if args else ask_project())
    if unknown:
        print("This project's format is not the one this script knows:")
        for what, got, want in unknown:
            print("  %s: %s (expected %s)" % (what, got, want))
        print("It may work all the same: if you go on, check the summary.")
        if not force and input("Go on? [y/N]: ").strip().lower() not in YES:
            raise Problem("conversion cancelled, nothing was written")
    root = os.path.join(args[1] if len(args) > 1 else HERE, "CardHarmony")
    ir = os.path.join(root, "ir")
    present = [n for n in os.listdir(ir) if n.lower().endswith(".ir")] if os.path.isdir(ir) else []
    made = {n for n in present if ours(os.path.join(ir, n))}
    try:
        conv = Converter(project, [n for n in present if n not in made])
    except (AttributeError, KeyError, TypeError, ValueError, IndexError) as e:
        raise Problem("the project has a structure this script does not understand (%s), nothing was written" % e)
    if conv.total and not conv.done:
        raise Problem("none of this project's codes can be read, nothing was written")
    if unknown:
        conv.unknown_fields()
    print(conv.summary())
    if unknown and conv.lost and not force:
        if input("Write it all the same? [y/N]: ").strip().lower() not in YES:
            raise Problem("conversion cancelled, nothing was written")
    write(conv, root)
    print("Written to: " + root)
    old = sorted(n for n in made if n.lower() not in {f.lower() for f in conv.files})
    if old:
        print("The ir folder has files from an earlier conversion, which the Cardputer shows as")
        print("separate devices. If you do not need them, delete them: " + ", ".join(old))


if __name__ == "__main__":
    code = 0
    try:
        main(sys.argv[1:])
    except Problem as e:
        print("Error: %s" % e)
        code = 1
    except (KeyboardInterrupt, EOFError):
        print("\nStopped, nothing was written.")
        code = 1
    if len(sys.argv) == 1 and sys.stdin.isatty():
        input("Press Enter to close.")  # started with a double click, the window would vanish
    sys.exit(code)
