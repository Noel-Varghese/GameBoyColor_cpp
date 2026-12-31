#!/usr/bin/env python3
import argparse
import concurrent.futures as futures
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CLOCK = 4194304
FRAME = 70224
WIDTH, HEIGHT = 160, 144
WHITE = (255, 255, 255)
CORE_DIRS = ["APU", "CORE", "CPU", "Cartridge", "CheatEngine", "JOYPAD", "LINK", "Log",
             "MODEL", "Memory", "PPU", "SAVES", "STATE", "TIMER"]

GLYPHS = {
    "0": "007F41414141417F", "1": "0008080808080808", "2": "007F01017F40407F",
    "3": "007F01013F01017F", "4": "004141417F010101", "5": "007F40407E01017E",
    "6": "007F40407F41417F", "7": "007F010204081010", "8": "003E41413E41413E",
    "9": "007F41417F01017F", "A": "000822417F414141", "B": "007E41417E41417E",
    "C": "003E41404040413E", "D": "007E41414141417E", "E": "007F40407F40407F",
    "F": "007F40407F404040",
}

SHAPES = {bytes.fromhex(v): k for k, v in GLYPHS.items()}
PASS_REGS = (3, 5, 8, 13, 21, 34)


class Test:
    def __init__(self, suite, rom, model, check, **options):
        self.suite = suite
        self.rom = rom
        self.model = model
        self.check = check
        self.options = options

    def name(self, roms):
        if "title" in self.options:
            return self.options["title"]
        rel = os.path.relpath(self.rom, roms)
        extra = self.options.get("label", "")
        return "%s [%s%s]" % (rel, self.model, " " + extra if extra else "")


def read_png(path):
    with open(path, "rb") as handle:
        data = handle.read()
    pos = 8
    idat = b""
    palette = None
    width = height = depth = kind = 0
    while pos < len(data):
        size, tag = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + size]
        pos += 12 + size
        if tag == b"IHDR":
            width, height, depth, kind, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if interlace:
                raise ValueError("interlaced PNG: " + path)
        elif tag == b"PLTE":
            palette = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif tag == b"IDAT":
            idat += body
    raw = zlib.decompress(idat)
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[kind]
    stride = (width * channels * depth + 7) // 8
    step = max(1, channels * depth // 8)
    previous = bytearray(stride)
    pixels = []
    offset = 0
    for _ in range(height):
        mode = raw[offset]
        line = bytearray(raw[offset + 1:offset + 1 + stride])
        offset += 1 + stride
        for i in range(stride):
            left = line[i - step] if i >= step else 0
            up = previous[i]
            corner = previous[i - step] if i >= step else 0
            if mode == 1:
                line[i] = (line[i] + left) & 255
            elif mode == 2:
                line[i] = (line[i] + up) & 255
            elif mode == 3:
                line[i] = (line[i] + (left + up) // 2) & 255
            elif mode == 4:
                guess = left + up - corner
                pa, pb, pc = abs(guess - left), abs(guess - up), abs(guess - corner)
                pick = left if pa <= pb and pa <= pc else up if pb <= pc else corner
                line[i] = (line[i] + pick) & 255
        previous = line
        for x in range(width):
            if depth == 8:
                sample = line[x * channels:x * channels + channels]
            elif depth == 16:
                sample = line[x * channels * 2:x * channels * 2 + channels * 2:2]
            else:
                bit = x * depth
                value = (line[bit // 8] >> (8 - depth - bit % 8)) & ((1 << depth) - 1)
                sample = [value]
            if kind == 3:
                pixels.append(palette[sample[0]])
            elif kind in (0, 4):
                grey = sample[0] * 255 // ((1 << min(depth, 8)) - 1)
                pixels.append((grey, grey, grey))
            else:
                pixels.append(tuple(sample[:3]))
    return pixels


def gambatte_colour(rgb):
    r, g, b = (v >> 3 for v in rgb)
    return ((r * 13 + g * 2 + b) >> 1, (g * 3 + b) << 1, (r * 3 + g * 2 + b * 11) >> 1)


def find(root, suffixes=(".gb", ".gbc")):
    found = []
    for folder, _, files in os.walk(root):
        for name in files:
            if name.endswith(suffixes):
                found.append(os.path.join(folder, name))
    return sorted(found)


def stem(path):
    return os.path.splitext(path)[0]


def mooneye_models(rom, rel):
    name = stem(os.path.basename(rom))
    if rel.startswith("emulator-only"):
        return ["dmg", "cgb"]
    if rel.startswith("madness"):
        return ["mgb"]
    if rel.startswith("manual-only"):
        return ["dmg", "cgb"]
    table = [
        ("-dmgABCmgb", ["dmg", "mgb"]), ("-dmg0", ["dmg0"]), ("-dmgABC", ["dmg"]),
        ("-mgb", ["mgb"]), ("-sgb2", ["sgb2"]), ("-sgb", ["sgb"]), ("-cgbABCDE", ["cgb"]),
        ("-cgb0", ["cgb0"]), ("-GS", ["dmg0", "dmg", "mgb", "sgb", "sgb2"]),
        ("-S", ["sgb", "sgb2"]), ("-C", ["cgb0", "cgb"]), ("-cgb", ["cgb0", "cgb"]), ("-dmg", ["dmg"]),
        ("-G", ["dmg", "mgb"]), ("-A", []),
    ]
    for suffix, models in table:
        if name.endswith(suffix):
            return models
    return ["dmg0", "dmg", "mgb", "sgb", "sgb2", "cgb0", "cgb"]


def mooneye(roms, folder, suite, stop):
    tests = []
    base = os.path.join(roms, folder)
    for rom in find(base):
        rel = os.path.relpath(rom, base)
        if rel.startswith(("utils", "logic-analysis")):
            continue
        for model in mooneye_models(rom, rel):
            if rel.startswith("manual-only"):
                picture = stem(rom) + ("-cgb.png" if model == "cgb" else "-dmg.png")
                tests.append(Test(suite, rom, model, "picture", png=picture, stop=stop, seconds=5))
            else:
                tests.append(Test(suite, rom, model, "registers", stop=stop, seconds=120))
    return tests


def mealybug(roms):
    tests = []
    base = os.path.join(roms, "mealybug-tearoom-tests")
    pictures = [("dmg", "_dmg_blob.png"), ("cgb", "_cgb_c.png"), ("cgbd", "_cgb_d.png")]
    for rom in find(base):
        found = False
        for model, suffix in pictures:
            png = stem(rom) + suffix
            if os.path.exists(png):
                tests.append(Test("mealybug", rom, model, "picture", png=png, seconds=20))
                found = True
        if not found and os.sep + "ppu" + os.sep not in rom:
            tests.append(Test("mealybug", rom, "cgb", "registers", seconds=30))
    return tests


def age_models(tag):
    models = []
    if "dmgC" in tag:
        models.append("dmg")
    for part in re.findall(r"(?:cgb|ncm)([BCE]+)", tag):
        if "B" in part or "C" in part:
            models.append("cgb")
        if "E" in part:
            models.append("cgbe")
    return models


def age(roms):
    tests = []
    base = os.path.join(roms, "age-test-roms")
    for rom in find(base):
        folder = os.path.dirname(rom)
        name = stem(os.path.basename(rom))
        pictures = []
        pattern = re.compile(re.escape(name) + r"-((?:dmgC|cgb[BCE]+|ncm[BCE]+))\.png$")
        for entry in sorted(os.listdir(folder)):
            match = pattern.match(entry)
            if match:
                pictures.append((match.group(1), os.path.join(folder, entry)))
        if pictures:
            for tag, png in pictures:
                model = age_models(tag)[0]
                tests.append(Test("age", rom, model, "picture", png=png, seconds=20, label=tag))
            continue
        tag = name[re.search(r"-(dmgC|cgb|ncm)", name).start():] if re.search(r"-(dmgC|cgb|ncm)", name) else ""
        for model in age_models(tag):
            tests.append(Test("age", rom, model, "registers", seconds=60))
    return tests


def samesuite_model(name):
    if re.search(r"-(cgb0B?C?|cgbB)$", name):
        return "cgb0" if name.endswith(("-cgb0", "-cgb0B")) else "cgb"
    return "cgbe"


def samesuite(roms):
    tests = []
    base = os.path.join(roms, "same-suite")
    for rom in find(base):
        rel = os.path.relpath(rom, base)
        name = stem(os.path.basename(rom))
        if rel.startswith("sgb"):
            model = "sgb"
        elif rel.startswith("apu"):
            model = samesuite_model(name)
        else:
            model = "cgb"
        tests.append(Test("samesuite", rom, model, "registers", seconds=30))
    return tests


def blargg(roms):
    base = os.path.join(roms, "blargg")
    table = [
        ("cgb_sound/cgb_sound.gb", "cgb", "cgb_sound-cgb.png", 37),
        ("cpu_instrs/cpu_instrs.gb", "dmg", "cpu_instrs-dmg-cgb.png", 56),
        ("cpu_instrs/cpu_instrs.gb", "cgb", "cpu_instrs-dmg-cgb.png", 32),
        ("dmg_sound/dmg_sound.gb", "dmg", "dmg_sound-dmg.png", 37),
        ("halt_bug.gb", "dmg", "halt_bug-dmg-cgb.png", 3),
        ("halt_bug.gb", "cgb", "halt_bug-dmg-cgb.png", 3),
        ("instr_timing/instr_timing.gb", "dmg", "instr_timing-dmg-cgb.png", 2),
        ("instr_timing/instr_timing.gb", "cgb", "instr_timing-dmg-cgb.png", 2),
        ("interrupt_time/interrupt_time.gb", "dmg", "interrupt_time-dmg.png", 3),
        ("interrupt_time/interrupt_time.gb", "cgb", "interrupt_time-cgb.png", 3),
        ("mem_timing/mem_timing.gb", "dmg", "mem_timing-dmg-cgb.png", 4),
        ("mem_timing/mem_timing.gb", "cgb", "mem_timing-dmg-cgb.png", 4),
        ("mem_timing-2/mem_timing.gb", "dmg", "mem_timing-dmg-cgb.png", 5),
        ("mem_timing-2/mem_timing.gb", "cgb", "mem_timing-dmg-cgb.png", 5),
        ("oam_bug/oam_bug.gb", "dmg", "oam_bug-dmg.png", 22),
        ("oam_bug/oam_bug.gb", "cgb", "oam_bug-cgb.png", 22),
    ]
    tests = []
    for rom, model, png, seconds in table:
        path = os.path.join(base, rom)
        if os.path.exists(path):
            picture = os.path.join(os.path.dirname(path), png)
            tests.append(Test("blargg", path, model, "picture", png=picture, seconds=seconds, stop="none", five_bit=True))
    return tests


def gbmicrotest(roms):
    tests = []
    for rom in find(os.path.join(roms, "gbmicrotest")):
        seconds = 0.4 if rom.endswith("is_if_set_during_ime0.gb") else 2 * FRAME / CLOCK
        tests.append(Test("gbmicrotest", rom, "dmg", "microtest", seconds=seconds, stop="none"))
    return tests


def gambatte(roms):
    tests = []
    seconds = 15 * FRAME / CLOCK
    for rom in find(os.path.join(roms, "gambatte")):
        name = stem(os.path.basename(rom))
        for tag, model in (("dmg08", "dmg"), ("cgb04c", "cgb")):
            combined = re.search(r"dmg08_cgb04c_(out(?:audio)?)([0-9A-F]+)", name)
            own = combined or re.search(tag + r"_(out(?:audio)?)([0-9A-F]+)", name)
            if own:
                kind = "sound" if own.group(1) == "outaudio" else "digits"
                tests.append(Test("gambatte", rom, model, kind, value=own.group(2), seconds=seconds, stop="none"))
                continue
            for suffix in ("_%s.png" % tag, "_dmg08_cgb04c.png"):
                png = stem(rom) + suffix
                if os.path.exists(png):
                    tests.append(Test("gambatte", rom, model, "picture", png=png, seconds=seconds, stop="none", gambatte=model == "cgb"))
                    break
    return tests


def misc(roms):
    tests = []

    def picture(suite, rom, model, png, seconds, **options):
        path = os.path.join(roms, rom)
        image = os.path.join(roms, png)
        if os.path.exists(path) and os.path.exists(image):
            tests.append(Test(suite, path, model, "picture", png=image, seconds=seconds, **options))

    for model in ("dmg", "cgb"):
        picture("acid2", "dmg-acid2/dmg-acid2.gb", model, "dmg-acid2/dmg-acid2-%s.png" % model, 5)
        picture("misc", "bully/bully.gb", model, "bully/bully.png", 1, stop="none")
        picture("misc", "little-things-gb/firstwhite.gb", model, "little-things-gb/firstwhite-dmg-cgb.png", 1, stop="none")
        presses = []
        for index, mask in enumerate((1, 2, 4, 8, 16, 32, 64, 128)):
            start = 1.0 + index * 0.4137
            presses.append("%.4f:%d,%.4f:0" % (start, mask, start + 0.1713))
        picture("misc", "little-things-gb/tellinglys.gb", model, "little-things-gb/tellinglys-%s.png" % model, 10, stop="none", press=",".join(presses))
        picture("misc", "mbc3-tester/mbc3-tester.gb", model, "mbc3-tester/mbc3-tester-%s.png" % model, 2, stop="none")
        picture("misc", "strikethrough/strikethrough.gb", model, "strikethrough/strikethrough-%s.png" % model, 1, stop="none")
        for folder in ("window_y_trigger", "window_y_trigger_wx_offscreen"):
            picture("misc", "turtle-tests/%s/%s.gb" % (folder, folder), model, "turtle-tests/%s/%s.png" % (folder, folder), 1, stop="none")
        for short in ("lycscx", "lycscy"):
            picture("misc", "scribbltests/%s/%s.gb" % (short, short), model, "scribbltests/%s/%s-cgb-dmg.png" % (short, short), 1, stop="none")
        for short in ("palettely", "scxly"):
            picture("misc", "scribbltests/%s/%s.gb" % (short, short), model, "scribbltests/%s/%s-%s.png" % (short, short, model), 1, stop="none")
        picture("misc", "scribbltests/statcount/statcount-auto.gb", model, "scribbltests/statcount/statcount_auto-cgb-dmg.png", 5, stop="none")
        subtests = [("basic-tests", "1:16,1.2:0", 15), ("range-tests", "1:8,1.2:0,1.4:16,1.6:0", 10),
                    ("sub-second-writes", "1:8,1.2:0,1.4:8,1.6:0,1.8:16,2:0", 29)]
        for label, press, seconds in subtests:
            picture("rtc3", "rtc3test/rtc3test.gb", model, "rtc3test/rtc3test-%s-%s.png" % (label, model), seconds, stop="none", press=press, label=label)
    picture("acid2", "cgb-acid2/cgb-acid2.gbc", "cgb", "cgb-acid2/cgb-acid2.png", 5)
    picture("acid2", "cgb-acid-hell/cgb-acid-hell.gbc", "cgb", "cgb-acid-hell/cgb-acid-hell.png", 5)
    return tests


def assemble(program):
    code = bytearray()
    labels, jumps = {}, []
    for item in program:
        if isinstance(item, str):
            labels[item] = len(code)
        elif isinstance(item, tuple):
            code += bytes([item[0], 0])
            jumps.append((len(code) - 1, item[1]))
        else:
            code += bytes.fromhex(" ".join(item))
    for at, label in jumps:
        code[at] = (labels[label] - at - 1) & 0xFF
    return code


def serial_rom(path, program):
    rom = bytearray(0x8000)
    rom[0x100:0x104] = bytes([0x00, 0xC3, 0x50, 0x01])
    code = assemble(program)
    rom[0x150:0x150 + len(code)] = code
    with open(path, "wb") as handle:
        handle.write(rom)


def link_roms(folder):
    jr, jr_nz, jr_z = 0x18, 0x20, 0x28

    def transfer(control, label):
        return [["3E", control, "E0 02"], label, ["F0 02 CB 7F"], (jr_nz, label)]

    def pause(label):
        return [["11 00 04"], label, ["1B 7A B3"], (jr_nz, label)]

    expected = ["78 87 80 3C E6 7F"]
    start = [["F3 31 FE FF"]]
    finish = [["04 78 E0 82 FE C8"], (jr_nz, "loop"), ["79 E0 81 3E 5A E0 80"], "end", (jr, "end")]
    master = (start + ["hello", ["3E 01 E0 01"]] + transfer("81", "w1") + pause("d0") +
              [["F0 01 FE 02"], (jr_nz, "hello"), ["06 00 0E 00"], "loop"] + pause("d1") +
              [["78 E0 01"]] + transfer("81", "w2") +
              [expected, ["57 F0 01 BA"], (jr_z, "same"), ["0C"], "same"] + finish)
    slave = (start + ["hello", ["3E 02 E0 01"]] + transfer("80", "w1") +
             [["F0 01 FE 01"], (jr_nz, "hello"), ["06 00 0E 00"], "loop", expected, ["E0 01"]] +
             transfer("80", "w2") + [["F0 01 B8"], (jr_z, "same"), ["0C"], "same"] + finish)
    os.makedirs(folder, exist_ok=True)
    paths = os.path.join(folder, "master.gb"), os.path.join(folder, "slave.gb")
    serial_rom(paths[0], master)
    serial_rom(paths[1], slave)
    return paths


def link(roms):
    master, slave = link_roms(os.path.join(HERE, ".build", "link"))
    return [Test("link", master, model, "pair", other=slave, wire=wire, seconds=20,
                 title="link/%s trade of 200 bytes [%s]" % (label, model))
            for wire, label in (("cable", "cable"), ("net", "network"))
            for model in ("dmg", "cgb")]


SUITES = {
    "link": link,
    "mooneye": lambda roms: mooneye(roms, "mooneye-test-suite", "mooneye", "bp"),
    "wilbertpol": lambda roms: mooneye(roms, "mooneye-test-suite-wilbertpol", "wilbertpol", "ill"),
    "blargg": blargg,
    "acid2": lambda roms: [t for t in misc(roms) if t.suite == "acid2"],
    "mealybug": mealybug,
    "age": age,
    "samesuite": samesuite,
    "gbmicrotest": gbmicrotest,
    "gambatte": gambatte,
    "rtc3": lambda roms: [t for t in misc(roms) if t.suite == "rtc3"],
    "misc": lambda roms: [t for t in misc(roms) if t.suite == "misc"],
}


def build_runner(build_dir, source):
    compiler = os.environ.get("CXX", "g++")
    objects_dir = os.path.join(build_dir, "obj")
    os.makedirs(objects_dir, exist_ok=True)
    flags = ["-std=c++17", "-O2", "-DLOG_DISABLE_DEBUG", "-I" + source]
    units = []
    for folder in CORE_DIRS:
        units += [u for u in find(os.path.join(source, folder), (".cpp",))
                  if os.path.basename(u) != "APUOutput.cpp"]
    system = os.path.join(os.path.dirname(source), "PLATFORM")
    units.append(os.path.join(system, "Window" if os.name == "nt" else "Linux", "net.cpp"))
    units.append(os.path.join(HERE, "runner.cpp"))
    headers = find(source, (".h",)) + find(system, (".h",))
    newest = max(os.path.getmtime(path) for path in headers)
    jobs = []
    objects = []
    for unit in units:
        target = os.path.join(objects_dir, stem(os.path.basename(unit)) + ".o")
        objects.append(target)
        if not os.path.exists(target) or os.path.getmtime(target) < max(newest, os.path.getmtime(unit)):
            jobs.append([compiler] + flags + ["-c", unit, "-o", target])
    with futures.ThreadPoolExecutor(os.cpu_count() or 2) as pool:
        for result in pool.map(lambda job: subprocess.run(job), jobs):
            if result.returncode:
                sys.exit("the test runner did not compile")
    runner = os.path.join(build_dir, "runner")
    if subprocess.run([compiler] + flags + objects + ["-o", runner]).returncode:
        sys.exit("the test runner did not link")
    return runner


def emulate(runner, test, save=None):
    options = test.options
    command = [runner, test.rom, "--model", test.model,
               "--dots", str(int(options.get("seconds", 10) * CLOCK)),
               "--stop", options.get("stop", "bp")]
    if "press" in options:
        command += ["--press", options["press"]]
    if "other" in options:
        command += ["--pair", options["other"], "--wire", options["wire"]]
    try:
        done = subprocess.run(command, capture_output=True, timeout=600)
    except subprocess.TimeoutExpired:
        return None
    newline = done.stdout.find(b"\n")
    if done.returncode or newline < 0:
        return None
    fields = done.stdout[:newline].split()
    if fields[0] == b"pair":
        values = tuple(int(v) for v in fields[1:7])
        return {"sides": (values[:3], values[3:])}
    pixels = done.stdout[newline + 1:]
    result = {
        "stop": fields[0].decode(),
        "registers": tuple(int(v) for v in fields[1:7]),
        "memory": tuple(int(v) for v in fields[7:10]),
        "sound": int(fields[10]),
        "pixels": pixels,
    }
    if save:
        with open(save, "wb") as handle:
            handle.write(b"P6\n%d %d\n255\n" % (WIDTH, HEIGHT) + pixels)
    return result


def judge(test, result):
    if result is None:
        return False, "crashed or hung"
    kind = test.check
    if kind == "pair":
        sides = result["sides"]
        return (all(side == (0x5A, 0, 200) for side in sides),
                ", ".join("%d bytes, %d wrong" % (side[2], side[1]) for side in sides))
    if kind == "registers":
        ok = result["stop"] != "time" and result["registers"] == PASS_REGS
        return ok, "%s B C D E H L = %s" % (result["stop"], " ".join("%02X" % v for v in result["registers"]))
    if kind == "microtest":
        actual, expected, verdict = result["memory"]
        return verdict == 1, "got %02X, wanted %02X" % (actual, expected)
    if kind == "sound":
        return result["sound"] == int(test.options["value"]), "sound %d" % result["sound"]
    pixels = result["pixels"]
    if kind == "digits":
        value = test.options["value"][:20]
        shown = ""
        for index in range(len(value)):
            shape = bytearray()
            for y in range(8):
                row = 0
                for x in range(8):
                    if pixels[(y * WIDTH + index * 8 + x) * 3 + 1] < 0x80:
                        row |= 0x80 >> x
                shape.append(row)
            shown += SHAPES.get(bytes(shape), "?")
        return shown == value, "shows %s, wanted %s" % (shown, value)
    wanted = read_png(test.options["png"])
    got = [tuple(pixels[i:i + 3]) for i in range(0, len(pixels), 3)]
    if test.options.get("gambatte"):
        got = [gambatte_colour(p) for p in got]
    if test.options.get("gambatte") or test.options.get("five_bit"):
        wanted = [tuple(v & 0xF8 for v in p) for p in wanted]
        got = [tuple(v & 0xF8 for v in p) for p in got]
    bad = sum(1 for a, b in zip(got, wanted) if a != b)
    return bad == 0, "%d pixels differ" % bad


def main():
    parser = argparse.ArgumentParser(description="Run the Game Boy test ROMs against this emulator.")
    parser.add_argument("suites", nargs="*", help="suites to run: " + ", ".join(SUITES) + " (default: all)")
    parser.add_argument("--roms", default=os.path.join(ROOT, "src", "ROM"), help="test ROM folder")
    parser.add_argument("--filter", help="only tests whose name matches this regular expression")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    parser.add_argument("--failures", action="store_true", help="list every failing test")
    parser.add_argument("--update", action="store_true", help="save the passing tests as the new baseline")
    parser.add_argument("--report", help="write one line per test to this file")
    parser.add_argument("--rom", help="run one ROM and keep its screen")
    parser.add_argument("--model", default="cgb", help="console for --rom")
    parser.add_argument("--seconds", type=float, default=30, help="time limit for --rom")
    parser.add_argument("--screen", default="screen.ppm", help="where --rom saves the screen")
    parser.add_argument("--runner", help="use an already built runner")
    args = parser.parse_args()

    build_dir = os.path.join(HERE, ".build")
    runner = args.runner or build_runner(build_dir, os.path.join(ROOT, "src"))

    if args.rom:
        test = Test("one", args.rom, args.model, "registers", seconds=args.seconds)
        result = emulate(runner, test, save=args.screen)
        ok, detail = judge(test, result)
        print(detail)
        if result:
            print("FF80-FF82: %02X %02X %02X" % result["memory"])
            print("screen saved to " + args.screen)
        return 0

    for name in args.suites:
        if name not in SUITES:
            sys.exit("unknown suite '%s', pick from: %s" % (name, ", ".join(SUITES)))
    chosen = args.suites or list(SUITES)
    if chosen != ["link"] and not os.path.isdir(args.roms):
        sys.exit("no test ROMs at " + args.roms)

    tests = []
    for name in chosen:
        tests += SUITES[name](args.roms)
    if args.filter:
        tests = [t for t in tests if re.search(args.filter, t.name(args.roms))]
    if not tests:
        sys.exit("no tests matched")

    def one(test):
        ok, detail = judge(test, emulate(runner, test))
        return test, ok, detail

    results = []
    with futures.ThreadPoolExecutor(args.jobs) as pool:
        for count, item in enumerate(pool.map(one, tests), 1):
            results.append(item)
            if sys.stderr.isatty():
                sys.stderr.write("\r%d / %d" % (count, len(tests)))
    if sys.stderr.isatty():
        sys.stderr.write("\r")

    baseline_path = os.path.join(HERE, "baseline.txt")
    baseline = set()
    if os.path.exists(baseline_path):
        with open(baseline_path) as handle:
            baseline = set(handle.read().splitlines())

    print("%-12s %13s %13s" % ("suite", "runs passed", "ROMs passed"))
    total_pass = 0
    for name in chosen:
        mine = [(t, ok) for t, ok, _ in results if t.suite == name]
        if not mine:
            continue
        roms = {}
        for test, ok in mine:
            roms[test.rom] = roms.get(test.rom, True) and ok
        passed = sum(ok for _, ok in mine)
        total_pass += passed
        print("%-12s %6d / %-5d %5d / %-5d" % (name, passed, len(mine), sum(roms.values()), len(roms)))
    print("%-12s %6d / %-5d" % ("total", total_pass, len(results)))

    now = {t.name(args.roms): ok for t, ok, _ in results}
    broken = sorted(n for n, ok in now.items() if not ok and n in baseline)
    fixed = sorted(n for n, ok in now.items() if ok and n not in baseline)
    if baseline and not args.update:
        print("\nagainst baseline.txt: %d newly passing, %d newly FAILING" % (len(fixed), len(broken)))
        for name in broken:
            print("  broke: " + name)
    if args.failures:
        print()
        for test, ok, detail in results:
            if not ok:
                print("FAIL %s: %s" % (test.name(args.roms), detail))
    if args.report:
        with open(args.report, "w") as handle:
            for test, ok, detail in results:
                handle.write("%s\t%s\t%s\t%s\n" % ("PASS" if ok else "FAIL", test.suite, test.name(args.roms), detail))
    if args.update:
        keep = {n for n in baseline if n not in now} | {n for n, ok in now.items() if ok}
        with open(baseline_path, "w") as handle:
            handle.write("".join(n + "\n" for n in sorted(keep)))
        print("baseline.txt updated")
    return 1 if broken and not args.update else 0


if __name__ == "__main__":
    sys.exit(main())
