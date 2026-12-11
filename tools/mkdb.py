#!/usr/bin/env python3
"""Builds the remote database of Pult from Flipper .ir files.

    mkdb.py <infrared dir> <out dir>

<infrared dir> holds Flipper-IRDB/ (git clone https://github.com/Lucaslhm/Flipper-IRDB) and,
optionally, more .ir files in Other-IRDB/<brand>/... The result goes to the SD card as /pult.
Everything slow is done here, so the device only reads:

  cats.tsv     id, name, icon, brands, remotes, one device  one line per device type
  remotes.dat  every remote: "@brand\\tmodel\\tsource" and then "kind\\tlabel\\tsignal" per button,
               an empty line after each remote
  <id>.tsv     the brands of a device type, most remotes first:
               key, name, remotes, codes, scan offset, scan lines, models offset, model lines
               (key "*" = every brand: the scan for "Unknown brand")
  <id>.dat     the sections those offsets point to:
               scan lines   "signal\\tremote offset,remote offset,..." most common code first
               model lines  "model\\tremote offset"

A signal is "P,<protocol>,<address hex>,<command hex>" or "R,<carrier Hz>,<duty %>,<µs>,<µs>,...".
"""
import math
import os
import re
import sys
from collections import Counter, defaultdict

# ---------------------------------------------------------------- device types

# id, name on the screen, icon (name in the firmware's icon font), Flipper-IRDB folders,
# words in a path that put a remote of unknown type here
CATS = [
    ("tv", "TVs and monitors", "TV",
     ["TVs", "Universal_TV_Remotes", "Touchscreen_Displays", "Digital_Signs", "Monitors", "Picture_Frames"],
     ["tv", "lcd", "plasma", "television", "monitor", "lcdtv", "ledtv", "hdtv", "oled", "qled"]),
    ("proj", "Projectors", "PROJ", ["Projectors"], ["projector", "proj", "beamer", "projektor", "pj", "dlp"]),
    ("ac", "Air conditioners", "AC", ["ACs"], ["ac", "aircon", "airconditioner", "conditioner", "klima", "climate", "split"]),
    ("box", "TV boxes and streaming", "BOX",
     ["Streaming_Devices", "Cable_Boxes", "DVB-T", "TV_Tuner", "Consoles"],
     ["sat", "satellite", "stb", "settop", "cable", "dvb", "iptv", "box", "mediaplayer", "media", "pvr", "dvr", "freeview"]),
    ("audio", "Audio and speakers", "AUDIO",
     ["Audio_and_Video_Receivers", "SoundBars", "Speakers", "CD_Players", "MiniDisc", "Car_Multimedia", "Head_Units",
      "Multimedia"],
     ["amp", "amplifier", "receiver", "avr", "audio", "speaker", "speakers", "soundbar", "cd", "hifi", "stereo", "radio",
      "minidisc", "md", "tape", "deck", "preamp", "sound", "subwoofer", "karaoke"]),
    ("video", "DVD and video players", "VIDEO", ["Blu-Ray", "DVD_Players", "VCR", "Laserdisc"],
     ["dvd", "bluray", "blu", "bd", "vcr", "video", "vhs", "laserdisc", "ld"]),
    ("fan", "Fans and heaters", "FAN",
     ["Fans", "Heaters", "Fireplaces", "Air_Purifiers", "Humidifiers", "Dust_Collectors"],
     ["fan", "heater", "purifier", "humidifier", "fireplace", "ventilator"]),
    ("light", "Lights and LED strips", "LIGHT", ["LED_Lighting"], ["light", "lamp", "bulb", "strip", "rgb", "lighting"]),
    ("camera", "Cameras", "CAMERA", ["Cameras", "CCTV"], ["camera", "cam", "camcorder", "cctv"]),
    ("other", "Other", "OTHER",
     ["Miscellaneous", "Computers", "KVM", "KVMs", "Converters", "Clocks", "Bidet", "Toys", "Vacuum_Cleaners",
      "Window_cleaners", "Videoconferencing", "Handicap_Ceiling_Lifts", "SuperSonic", "Whiteboards"],
     []),
]
ALL = ("all", "All devices", "ALL")
# What one device of a type is called: "Epson · projector".
SINGULAR = {"tv": "TV", "proj": "projector", "ac": "air conditioner", "box": "TV box", "audio": "audio device",
            "video": "video player", "fan": "fan", "light": "light", "camera": "camera", "other": "device",
            "all": "device"}
FOLDER_CAT = {d: c[0] for c in CATS for d in c[3]}
KEYWORDS = [(c[0], set(c[4])) for c in CATS if c[4]]


def guess_cat(path):
    """Device type from the words of a path without one, or None."""
    words = [w for w in re.split(r"[^a-z0-9]+", path.lower()) if w]
    # glued words: "lcdtv", "tv32"
    for cat, kws in KEYWORDS:
        for w in words:
            if w in kws or re.sub(r"\d+$", "", w) in kws:
                return cat
    return None


# ---------------------------------------------------------------- buttons

# Button kinds in the order they come on a remote: kind, label, patterns for the lowercased
# name with spaces, dashes and the like as "_".
KINDS = [
    ("power", "Power", r"power|pwr|power_toggle|on_off|onoff|on/off|standby|power_standby|key_power|stand_by|toggle_power"),
    ("on", "On", r"power_on|on|pwr_on|poweron|turn_on|discrete_on"),
    ("off", "Off", r"power_off|off|pwr_off|poweroff|turn_off|discrete_off"),
    ("input", "Input", r"input|source|src|input_select|src_search|source_search|av|tv_av|av_tv|input_source|inputs|key_input|tv/av|input_|sources"),
    ("vol+", "Volume +", r"vol\+|vol_up|volume_up|volup|v\+|volume\+|vol_plus|vol\.\+|volumeup|key_volumeup|vol_\+|vol_inc|volume_plus|vu"),
    ("vol-", "Volume –", r"vol-|vol_dn|vol_down|volume_down|voldown|v-|volume-|vol_minus|voldn|volumedown|key_volumedown|vol_-|vol_dec|volume_minus|vd"),
    ("mute", "Mute", r"mute|key_mute|muting|audio_mute"),
    ("ch+", "Channel +", r"ch\+|ch_up|channel_up|chan_up|ch_next|channel\+|chup|p\+|prog\+|ch_plus|channel_\+|key_channelup|program_up|prog_up|ch\.\+|channelup|ch_\+"),
    ("ch-", "Channel –", r"ch-|ch_dn|ch_down|channel_down|chan_down|ch_prev|channel-|chdown|p-|prog-|ch_minus|channel_-|key_channeldown|program_down|prog_down|ch\.-|channeldown|ch_-"),
    ("up", "Up", r"up|cursor_up|arrow_up|key_up|nav_up|dpad_up|up_arrow|arrow_up|u_arrow|upward|cursor_u"),
    ("ok", "OK", r"ok|enter|select|confirm|key_ok|center|sel|ok/enter|enter/ok"),
    ("down", "Down", r"down|cursor_down|arrow_down|key_down|nav_down|dpad_down|dn|down_arrow|dn_arrow|arrow_dn|cursor_dn|cursor_d"),
    ("left", "Left", r"left|cursor_left|arrow_left|key_left|nav_left|dpad_left|left_arrow|lt|arrow_lt|cursor_l"),
    ("right", "Right", r"right|cursor_right|arrow_right|key_right|nav_right|dpad_right|right_arrow|rt|arrow_rt|cursor_r"),
    ("menu", "Menu", r"menu|key_menu|main_menu|setup_menu|osd|menu_|top_menu|root_menu|title_menu"),
    ("back", "Back", r"back|return|ret|key_back|previous_menu|esc|escape"),
    ("exit", "Exit", r"exit|key_exit|quit|close"),
    ("home", "Home", r"home|key_home|smart_hub|smarthub|hub"),
    ("info", "Info", r"info|information|display|disp|key_info|status"),
    ("settings", "Settings", r"settings|setup|tools|options|option|config|setting|key_setup"),
    ("play", "Play", r"play|key_play"),
    ("pause", "Pause", r"pause|key_pause"),
    ("playpause", "Play / Pause", r"play_pause|play/pause|playpause|pause_play|play_/_pause"),
    ("stop", "Stop", r"stop|key_stop"),
    ("rew", "Rewind", r"rew|rewind|fast_rewind|rw|fr|frew|r_srch|r_search|rev_search|search_-|key_rewind|<<|reverse|scan_-|scan_back"),
    ("fwd", "Fast forward", r"fwd|ff|ffwd|fastforward|fast_forward|forward|fast_fwd|f_srch|f_search|fwd_search|search_\+|key_fastforward|>>|scan_\+|scan_fwd"),
    ("prev", "Previous", r"prev|previous|skip_back|skip_-|skip_prev|prev_track|r_trk|r_track|key_previous|\|<<|skip_rev|track_-"),
    ("next", "Next", r"next|skip|skip_fwd|skip_\+|skip_next|next_track|f_trk|f_track|key_next|>>\||track_\+"),
    ("rec", "Record", r"rec|record|key_record"),
    ("eject", "Eject", r"eject|open_close|open/close|openclose|open"),
    # projectors
    ("blank", "Blank screen", r"blank|av_mute|avmute|a/v_mute|hide|pic_mute|picture_mute|video_mute|no_show|shutter|black"),
    ("freeze", "Freeze", r"freeze|still"),
    ("keystone+", "Keystone +", r"keystone\+|keystone_up|key_stone\+|keystone_\+|ks\+"),
    ("keystone-", "Keystone –", r"keystone-|keystone_down|key_stone-|keystone_-|ks-"),
    ("keystone", "Keystone", r"keystone|key_stone|ks"),
    ("focus", "Focus", r"focus"),
    ("zoom+", "Zoom in", r"zoom\+|zoom_in|zoom_up|zoomin|zoom_plus|d_zoom\+|digital_zoom\+"),
    ("zoom-", "Zoom out", r"zoom-|zoom_out|zoom_down|zoomout|zoom_minus|d_zoom-|digital_zoom-"),
    ("zoom", "Zoom", r"zoom|d_zoom|digital_zoom"),
    ("aspect", "Aspect", r"aspect|ratio|wide|size|p\.size|picture_size|format|screen_size|16:9|zoom_mode"),
    ("picture", "Picture mode", r"picture|pic|picture_mode|p\.mode|image|color_mode|mode_picture|video_mode|pmode"),
    ("bright+", "Brighter", r"brightness\+|bright\+|brightness_up|bright_up|brighter|dim\+|light\+"),
    ("bright-", "Dimmer", r"brightness-|bright-|brightness_down|bright_down|darker|dim-|dim|light-|dimmer_-"),
    ("bright", "Brightness", r"brightness|bright|dimmer"),
    ("auto", "Auto adjust", r"auto|auto_adjust|autoadjust|auto_sync|autosync|auto_set|auto_pc|auto_image"),
    ("sleep", "Sleep timer", r"sleep|timer|sleep_timer|off_timer|timer_off"),
    ("subtitle", "Subtitles", r"subtitle|subtitles|sub|subt|cc|caption"),
    ("audio", "Audio track", r"audio|lang|language|sound|mts|i/ii|sap|stereo|dual"),
    ("guide", "Guide", r"guide|epg|tv_guide"),
    ("list", "List", r"list|ch_list|channel_list|playlist|chlist|tv_list"),
    ("last", "Last channel", r"last|recall|pre_ch|prech|prev_ch|flashback|q\.view|qview|jump|swap|alternate"),
    ("netflix", "Netflix", r"netflix"),
    ("youtube", "YouTube", r"youtube"),
    # air conditioners, fans, heaters
    ("temp+", "Temp +", r"temp\+|temp_up|temperature_up|temp_plus|t\+|tempup|temperature\+|temp_\+|warmer|heat\+"),
    ("temp-", "Temp –", r"temp-|temp_down|temperature_down|temp_minus|t-|tempdown|temperature-|temp_-|cooler|heat-"),
    ("mode", "Mode", r"mode|function|func|modes|mode_\+|operation"),
    ("cool", "Cool", r"cool|cooling|cool_hi|cool_lo|cold|cool_mode|cool_high|cool_low"),
    ("heat", "Heat", r"heat|heating|heat_hi|heat_lo|warm|heat_mode|heat_high|heat_low"),
    ("dry", "Dry", r"dry|dh|dehumidify|dehum|dry_mode"),
    ("fanmode", "Fan only", r"fan_only|fan_mode|fanonly|wind|vent"),
    ("speed", "Fan speed", r"speed|fan|fan_speed|fanspeed|wind_speed|speed_\+|speed_up|fan_\+|fan_up|speed\+|fan\+|fan_speed\+|level"),
    ("speed-", "Fan slower", r"speed-|speed_down|fan-|fan_down|fan_speed-|speed_-"),
    ("swing", "Swing", r"swing|oscillate|oscillation|osc|rotate|rotation|louver|swing_v|swing_h|turbo_swing"),
    ("turbo", "Turbo", r"turbo|powerful|jet|boost|quiet|silent|eco|econo|economy|night"),
    # lights
    ("red", "Red", r"red|key_red"),
    ("green", "Green", r"green|key_green"),
    ("blue", "Blue", r"blue|key_blue"),
    ("yellow", "Yellow", r"yellow|key_yellow"),
    ("white", "White", r"white"),
    ("flash", "Flash", r"flash|strobe"),
    ("fade", "Fade", r"fade|smooth|gradient"),
]
KIND_RE = [(k, lab, re.compile(r"(?:" + pat + r")")) for k, lab, pat in KINDS]
KIND_ORDER = {k: i for i, (k, _, _) in enumerate(KINDS)}
DIGIT_RE = re.compile(r"(?:key_?|num_?|digit_?|number_?|btn_?|n)?(\d)")
# Buttons without a kind of their own: a nicer name than the file's.
OTHER_LABELS = {
    "clear": "Clear", "repeat": "Repeat", "again": "Repeat", "tuner": "Tuner", "angle": "Angle", "video": "Video",
    "program": "Program", "prog": "Program", "random": "Random", "shuffle": "Shuffle", "text": "Teletext",
    "teletext": "Teletext", "txt": "Teletext", "title": "Title", "cancel": "Cancel", "search": "Search", "time": "Time",
    "slow": "Slow", "pip": "PiP", "fav": "Favorites", "favorite": "Favorites", "favorites": "Favorites",
    "reset": "Reset", "memory": "Memory", "mem": "Memory", "tape": "Tape", "help": "Help", "index": "Index",
    "band": "Band", "surround": "Surround", "tune_+": "Tune +", "tune_-": "Tune –", "tune+": "Tune +",
    "tune-": "Tune –", "computer": "Computer", "pc": "PC", "usb": "USB", "lan": "Network", "network": "Network",
    "user": "User mode", "pointer": "Pointer", "pg_up": "Page up", "page_up": "Page up", "pg_down": "Page down",
    "page_down": "Page down", "pg_dn": "Page down", "light": "Light", "color": "Color", "colour": "Color",
    "contrast": "Contrast", "sharpness": "Sharpness", "bass": "Bass", "treble": "Treble", "balance": "Balance",
    "equalizer": "Equalizer", "eq": "Equalizer", "loudness": "Loudness", "dimmer": "Brightness", "app": "Apps",
    "apps": "Apps", "smart": "Smart", "browser": "Browser", "lock": "Lock", "child_lock": "Child lock",
    "frame": "Frame", "step": "Step", "a_b": "Repeat A-B", "slide": "Slideshow", "photo": "Photo", "music": "Music",
    "movie": "Movie", "radio": "Radio", "scan": "Scan", "swing_off": "Swing off", "swing_on": "Swing on",
    "temp": "Temperature", "r": "Red", "g": "Green", "y": "Yellow", "b": "Blue", "light_+": "Brighter",
    "light_-": "Dimmer", "night": "Night mode", "clock": "Clock",
}
# Names that say nothing.
JUNK = {"unknown", "", "unk", "button", "key", "btn", "test"}
# Buttons the scan sends to find the device, the best first.
POWER_ORDER = ["power", "on", "off"]


def uncamel(name):
    """"SrcSearch" -> "Src_Search", "PgUp" -> "Pg_Up"."""
    return re.sub(r"(?<=[a-z])(?=[A-Z])", "_", name)


def norm_name(name):
    n = uncamel(name.strip()).lower()
    n = re.sub(r"[\s\-_.]+", "_", n).strip("_")
    return n


def classify(name):
    """kind and label (shown on the remote) of a button name."""
    raw = name.strip()
    n = norm_name(raw)
    plain = raw.lower().strip()
    m = DIGIT_RE.fullmatch(n)
    if m:
        return "d" + m.group(1), m.group(1)
    for cand in (plain, n, plain.replace(" ", "_")):
        for k, lab, rx in KIND_RE:
            if rx.fullmatch(cand):
                return k, lab
    # "Vol_up_2", "Power2": the same button with a number after it
    m = re.fullmatch(r"(.*?)_?\d+", n)
    if m and m.group(1):
        for k, lab, rx in KIND_RE:
            if rx.fullmatch(m.group(1)):
                return k, lab
    m = re.fullmatch(r"(?:temp_?)?(\d\d)_?(?:c|celsius|celcius|deg|degrees|°c)?(?:_(cool|heat|auto|dry|fan))?", n)
    if m and 16 <= int(m.group(1)) <= 32:
        mode = {"cool": " cool", "heat": " heat", "auto": " auto", "dry": " dry", "fan": " fan"}.get(m.group(2) or "", "")
        return "x", f"{m.group(1)}°{mode}"
    pretty = OTHER_LABELS.get(n) or re.sub(r"[_]+", " ", uncamel(raw)).strip()
    if pretty[:1].islower():
        pretty = pretty[0].upper() + pretty[1:]
    if len(pretty) > 22:
        pretty = pretty[:21] + "…"
    return "x", pretty


# ---------------------------------------------------------------- signals

def le_hex(field):
    """Flipper writes 4 bytes, little endian: "02 00 00 00" -> 0x2."""
    b = [int(x, 16) for x in field.split()]
    return sum(v << (8 * i) for i, v in enumerate(b))


PROTOCOLS = {"NEC", "NECext", "NEC42", "NEC42ext", "Samsung32", "RC5", "RC5X", "RC6", "SIRC", "SIRC15", "SIRC20",
             "Kaseikyo", "RCA", "Pioneer"}


def parse_ir(path):
    """List of (name, signal string, dedupe key)."""
    try:
        text = open(path, "r", encoding="utf-8", errors="replace").read()
    except OSError:
        return []
    out = []
    cur = {}

    def flush():
        if "name" not in cur:
            return
        name = cur.get("name", "")
        t = cur.get("type", "")
        try:
            if t == "parsed":
                proto = cur.get("protocol", "")
                if proto not in PROTOCOLS or proto == "Pioneer":
                    return
                a, c = le_hex(cur["address"]), le_hex(cur["command"])
                sig = f"P,{proto},{a:X},{c:X}"
                out.append((name, sig, ("P", proto, a, c)))
            elif t == "raw":
                freq = int(float(cur.get("frequency", "38000")))
                duty = int(round(float(cur.get("duty_cycle", "0.33")) * 100))
                data = [abs(int(x)) for x in cur.get("data", "").split()]
                data = [d for d in data if d > 0]
                if len(data) < 6 or len(data) > 1500 or max(data) > 2000000:
                    return
                if not (10000 <= freq <= 120000):
                    return
                duty = min(max(duty, 10), 60)
                if len(data) % 2 == 0:
                    data = data[:-1]  # ends with a mark
                sig = "R,%d,%d," % (freq, duty) + ",".join(str(d) for d in data)
                key = ("R", round(freq / 2000), tuple(round(math.log(d) / math.log(1.15)) for d in data[:120]))
                out.append((name, sig, key))
        except (KeyError, ValueError):
            pass

    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            if line.startswith("#"):
                flush()
                cur = {}
            continue
        if ":" not in line:
            continue
        k, v = line.split(":", 1)
        k, v = k.strip(), v.strip()
        if k == "name" and "name" in cur:
            flush()
            cur = {}
        if k == "data" and "data" in cur:
            cur["data"] += " " + v
        else:
            cur[k] = v
    flush()
    return out


# ---------------------------------------------------------------- remotes

def brand_key(b):
    return re.sub(r"[^a-z0-9]+", "", b.lower())


UNKNOWN_BRANDS = {"brandunknown", "unknown", "generic", "noname", "unbranded", "misc", "various", "other", "universal"}


class Remote:
    __slots__ = ("brand", "model", "src", "cat", "typed", "buttons", "power", "offset")


def find_remotes(root):
    """(path relative to root, brand, model, device type or None, type known from the folder)"""
    for dirpath, dirs, files in os.walk(root, followlinks=True):
        dirs.sort()
        for f in sorted(files):
            if not f.lower().endswith(".ir"):
                continue
            full = os.path.join(dirpath, f)
            rel = os.path.relpath(full, root)
            parts = rel.split(os.sep)
            stem = os.path.splitext(f)[0]
            if parts[0] == "Flipper-IRDB":
                if parts[1] == "_Converted_":
                    kind = parts[2] if len(parts) > 2 else ""
                    if kind in ("CSV", "Pronto", "IR_Plus") and len(parts) >= 6:
                        brand = parts[4]
                        rest = parts[5:-1]
                        if kind == "CSV":
                            dev = rest[0] if rest else ""
                            model = (dev.replace("_", " ") + " " + stem).strip()
                            cat = guess_cat(dev) or guess_cat(stem)
                        else:
                            model = " ".join(rest + [stem]).replace("_", " ")
                            cat = guess_cat(model)
                        yield rel, brand, model, cat, False
                    continue
                if len(parts) < 4:
                    continue
                folder, brand = parts[1], parts[2]
                model = " ".join(parts[3:-1] + [stem]).replace("_", " ")
                cat = FOLDER_CAT.get(folder)
                yield rel, brand, model, cat or "other", cat is not None
            elif parts[0] == "Other-IRDB" and len(parts) >= 3:
                brand = parts[1]
                model = " ".join(parts[2:-1] + [stem]).replace("_", " ")
                yield rel, brand, model, guess_cat(model), False


def pretty_brand(names):
    """The spelling of a brand to show: the one used most, preferring mixed case."""
    c = Counter(names)
    best = sorted(c.items(), key=lambda kv: (-(kv[0] != kv[0].upper() and kv[0] != kv[0].lower()), -kv[1], kv[0]))
    return best[0][0].replace("_", " ")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    root, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)

    remotes = []
    seen_files = set()
    spellings = defaultdict(list)
    for rel, brand, model, cat, typed in find_remotes(root):
        sigs = parse_ir(os.path.join(root, rel))
        if not sigs:
            continue
        # identical files (the converted sets repeat each other)
        fp = tuple(sorted(s[2] for s in sigs))
        if fp in seen_files:
            continue
        seen_files.add(fp)
        bk = brand_key(brand)
        if not bk or bk in UNKNOWN_BRANDS:
            bk, brand = "nobrand", "No brand"
        spellings[bk].append(brand)
        buttons = []
        used = set()
        for name, sig, key in sigs:
            if norm_name(name) in JUNK or key in used:
                continue
            used.add(key)
            kind, label = classify(name)
            buttons.append((kind, label, sig, key))
        if not buttons:
            continue
        # Known buttons in the usual order, digits after them, the rest as in the file.
        def order(b):
            k = b[0]
            if k in KIND_ORDER:
                return (0, KIND_ORDER[k])
            if k.startswith("d"):
                return (1, (int(k[1]) + 9) % 10)
            return (2, 0)
        buttons.sort(key=order)
        # The same label twice: number them.
        labels = Counter(b[1] for b in buttons)
        n = Counter()
        for i, b in enumerate(buttons):
            if labels[b[1]] > 1:
                n[b[1]] += 1
                if n[b[1]] > 1:
                    buttons[i] = (b[0], f"{b[1]} {n[b[1]]}", b[2], b[3])
        r = Remote()
        r.brand, r.model, r.src, r.cat, r.typed, r.buttons = bk, model, rel, cat, typed, buttons
        r.power = None
        for want in POWER_ORDER:
            for b in buttons:
                if b[0] == want:
                    r.power = b
                    break
            if r.power:
                break
        r.offset = 0
        remotes.append(r)

    brand_names = {bk: pretty_brand(v) for bk, v in spellings.items()}

    # remotes.dat
    with open(os.path.join(out, "remotes.dat"), "wb") as f:
        for r in remotes:
            r.offset = f.tell()
            lines = [f"@{brand_names[r.brand]}\t{r.model}\t{r.src}"]
            for kind, label, sig, _ in r.buttons:
                lines.append(f"{kind}\t{label}\t{sig}")
            f.write(("\n".join(lines) + "\n\n").encode("utf-8"))

    def remote_rank(r):
        return (not r.typed, -len(r.buttons))

    def scan_lines(rs):
        """Power codes of these remotes, the code most brands use first."""
        by_key = defaultdict(list)
        for r in rs:
            if r.power:
                by_key[r.power[3]].append(r)
        cands = []
        for key, group in by_key.items():
            group.sort(key=remote_rank)
            brands = len({r.brand for r in group})
            typed = any(r.typed for r in group)
            cands.append((not typed, -brands, -len(group), group[0].offset, group[0].power[2], group))
        cands.sort(key=lambda c: c[:4])
        return [c[4] + "\t" + ",".join(str(r.offset) for r in c[5][:8]) for c in cands]

    def model_lines(rs):
        rs = sorted(rs, key=lambda r: (not r.typed, r.model.lower()))
        return [f"{r.model}\t{r.offset}" for r in rs]

    cat_rows = []
    for cid, cname, icon in [c[:3] for c in CATS] + [ALL]:
        if cid == "all":
            members = remotes
        else:
            members = [r for r in remotes if r.cat == cid]
        by_brand = defaultdict(list)
        for r in members:
            by_brand[r.brand].append(r)
        if cid != "all":
            # A brand known in this type also brings its remotes of unknown type: the scan tries
            # them after the typed ones (they are often the same device).
            for r in remotes:
                if r.cat is None and r.brand in by_brand:
                    by_brand[r.brand].append(r)
        rows = []
        with open(os.path.join(out, cid + ".dat"), "wb") as dat:
            def section(lines):
                off = dat.tell()
                if lines:
                    dat.write(("\n".join(lines) + "\n").encode("utf-8"))
                return off, len(lines)
            typed_members = [r for r in members if r.cat == cid] if cid != "all" else members
            so, sn = section(scan_lines(typed_members))
            rows.append(("*", "Unknown brand", len(typed_members), sn, so, sn, 0, 0))
            brands = sorted(by_brand.items(), key=lambda kv: (kv[0] == "nobrand", -sum(1 for r in kv[1] if r.cat == cid or cid == "all"), brand_names[kv[0]].lower()))
            for bk, rs in brands:
                own = [r for r in rs if r.cat == cid or cid == "all"]
                if not own and cid != "all":
                    continue
                scan = scan_lines([r for r in rs if r.cat == cid or cid == "all"])
                extra = [l for l in scan_lines([r for r in rs if r.cat is None]) if l.split("\t")[0] not in {s.split("\t")[0] for s in scan}] if cid != "all" else []
                so, sn = section(scan + extra[:40])
                mo, mn = section(model_lines(rs))
                rows.append((bk, brand_names[bk], len(own), len(scan), so, sn, mo, mn))
        with open(os.path.join(out, cid + ".tsv"), "w", encoding="utf-8") as f:
            for row in rows:
                f.write("\t".join(str(x) for x in row) + "\n")
        cat_rows.append((cid, cname, icon, len(rows) - 1, len(members), SINGULAR[cid]))
    with open(os.path.join(out, "cats.tsv"), "w", encoding="utf-8") as f:
        for row in cat_rows:
            f.write("\t".join(str(x) for x in row) + "\n")

    # Report
    unk = Counter()
    for r in remotes:
        for kind, label, _, _ in r.buttons:
            if kind == "x":
                unk[label.lower()] += 1
    print(f"{len(remotes)} remotes, {sum(1 for r in remotes if r.power)} with a power button")
    for row in cat_rows:
        print("  %-7s %-28s %5d brands %6d remotes" % (row[0], row[1], row[3], row[4]))
    print("buttons without a known kind, most common:", ", ".join(f"{k} {v}" for k, v in unk.most_common(60)))


if __name__ == "__main__":
    main()
