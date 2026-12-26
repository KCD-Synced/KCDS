"""Check WHGame signatures in Client. Only the Python standard library is needed.

Run with --lint in public CI. Locally pass --steam PATH --epic PATH --strict
to require both builds. Use --json for machine-readable diagnostics.
"""

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re
import struct
import sys


CLIENT = Path(__file__).resolve().parents[3] / "Client"
STRING = r'"(?:[^"\\\n]|\\.)*"'
TOKEN = re.compile(rf"{STRING}|//[^\n]*|/\*.*?\*/|'(?:\\.|[^'\\\n])'", re.S)
BYTE = r"(?:[a-fA-F0-9]{2}|\?\??|%02X)"
PATTERN = re.compile(rf"\s*{BYTE}(?:\s+{BYTE})+\s*")
OFFSET = re.compile(r"\b(?:\w*image(?:_?base)?\s*\+\s*|k\w*Rva\s*=\s*)0x[\da-f]+", re.I)
CALL = re.compile(
    r"\b(resolve_unique|resolve_any|resolve_by_text|resolve_by_vtable_class|resolve_by_callee"
    r"|resolve_by_call_chain|find_unique|resolve|r\.add)\s*\(\s*(@\d+)\s*,\s*([^)]*)\)"
)
# These constants tie the runtime's extraction sites and buffer sizes to the
# independent instruction and RTTI checks below.
CONTRACTS = {
    "runtime/branding/runtime_branding.cpp": {
        "kPatchListCryPakMov": 0xC3,
        "kOpenModPaksVtableLea": 7,
        "kFunctionDoCallSlot": 16,
    },
    "runtime/maps/custom_maps.cpp": {"kRescanSlot": 10},
    "runtime/world/navmesh_paths.hpp": {"kEngineMaxPoints": 2048, "kEngineMaxPolygons": 2048},
}


@dataclass(frozen=True)
class Pattern:
    text: str
    displacement: int = -1
    end: int = 0


@dataclass(frozen=True)
class Lookup:
    name: str
    source: str
    choices: tuple[Pattern, ...]
    rule: str = "unique"
    key: str = ""
    database: int = 0


def tokenize(source):
    """Keep line numbers, remove comments and join adjacent C++ string literals."""
    strings = {}
    pieces = []
    last = 0
    previous = None
    for match in TOKEN.finditer(source):
        gap = source[last : match.start()]
        if gap.strip():
            previous = None
        pieces.append(gap)
        token = match[0]
        if token.startswith('"'):
            if previous is None:
                previous = f"@{len(strings)}"
                strings[previous] = ""
                pieces.append(previous)
            strings[previous] += token[1:-1]
        else:
            pieces.append(" " + "\n" * token.count("\n"))
        last = match.end()
    pieces.append(source[last:])
    return "".join(pieces), strings


def extract(path, source, headers=None):
    code, strings = tokenize(source)
    lookups, errors = [], []

    def location(pos):
        return f"{path}:{code.count(chr(10), 0, pos) + 1}"

    for match in OFFSET.finditer(code):
        errors.append(f"{location(match.start())} fixed module offset {match[0]}")
    names = dict(re.findall(r"\b(\w+)\s*(?:\[\s*\])?\s*=\s*(@\d+)", code))
    integers = dict(re.findall(r"\b(\w+)\s*=\s*(0[xX][\da-fA-F]+|\d+)[uUlL]*\s*;", code))
    for key, expected in CONTRACTS.get(path, {}).items():
        if key not in integers or int(integers[key], 0) != expected:
            errors.append(f"{path} expected {key} = {expected:#x}")
    used = set()

    def number(arg):
        return sum(int(integers.get(n.strip(), n.strip()), 0) for n in arg.split("+"))

    def value(arg):
        ref = names.get(arg, arg)
        if ref in strings:
            used.add(ref)
            return strings[ref]
        return (headers or {}).get(arg, "")

    def candidate(args):
        text = value(args[0])
        if not PATTERN.fullmatch(text):
            raise ValueError(f"unrecognized pattern {args[0]}")
        if len(args) == 1 or args[1:] == ["nt"]:
            return Pattern(text)
        if len(args) < 3:
            raise ValueError("missing RIP instruction end")
        return Pattern(text, number(args[1]), number(args[2]))

    for start in re.finditer(r"\b(?:resolve\w*|find_unique|r\.add)\s*\(", code):
        match = CALL.match(code, start.start())
        if not match:
            continue
        kind, label, args = match.groups()
        name = strings[label]
        where = location(match.start())
        try:
            if kind in ("resolve_any", "resolve_by_call_chain"):
                choices = tuple(
                    candidate([a.strip() for a in entry.split(",")])
                    for entry in re.findall(r"\{([^{}]+)\}", args)
                )
                if not choices:
                    raise ValueError("unrecognized alternatives")
                if kind == "resolve_by_call_chain":
                    if len(choices) != 3 or choices[-1].displacement != -1:
                        raise ValueError("expected two branches and a handler entry")
                    for branch in choices[:2]:
                        operand = (branch.displacement, branch.end, "branch")
                        if operand not in operands(branch.text.split()):
                            raise ValueError("expected a relative branch in call chain")
                    lookups.append(Lookup(name, where, choices, "call_chain"))
                else:
                    lookups.append(Lookup(name, where, choices))
                continue
            args = [a.strip() for a in args.split(",")]
            if kind in ("resolve", "r.add", "find_unique") and not PATTERN.fullmatch(
                value(args[0])
            ):
                continue
            pattern = candidate(args)
            rule, key = "unique", ""
            if kind == "resolve_by_callee":
                # Its constructor lookup is nested inside this call.
                rule = "callee"
                key = value(args[3].split("(")[1].strip())
            elif kind.startswith("resolve_by_"):
                rule = kind.removeprefix("resolve_by_")
                key = value(args[3])
                if not key:
                    raise ValueError(f"unknown {rule} key")
            db = 0
            if re.search(r"database_from_constructor\s*\(\s*$", code[: match.start()]):
                db = number(re.match(r"\s*,\s*(\w+)\s*\)", code[match.end() :])[1])
            lookups.append(Lookup(name, where, (pattern,), rule, key, db))
        except (ValueError, IndexError, TypeError) as exc:
            errors.append(f"{where} {name}: {exc}")

    # Hook tables and local scanners also hold signatures without a literal resolver call.
    for ref, text in strings.items():
        if (
            ref in used
            or not PATTERN.fullmatch(text)
            or (len(text.split()) < 5 and "?" not in text)
        ):
            continue
        pos = re.search(ref + r"\b", code).start()
        where = location(pos)
        name = next((k for k, v in names.items() if v == ref), where)
        rule = "unique"
        if name == "kOpenModPaksPattern":
            name, rule = "OpenModPaks", "lambda"
        elif "%02X" in text:
            for page in (2, 4, 6, 7, 10):
                lookups.append(Lookup(f"MenuPageKey{page}", where, (Pattern(text % page),)))
            continue
        elif path.endswith("recipe_tables.cpp"):
            name, rule = (
                ("WorkpieceLookup", "rows") if "4C 8B 05" in text else ("WorkpieceSetter", "setter")
            )
        elif path.endswith("single_player_screens.cpp"):
            lookups.append(
                Lookup(
                    "TutorialQuery",
                    where,
                    (Pattern(text, 14, 18),),
                    "text",
                    "wh_ui_TutorialsEnabled",
                )
            )
            continue
        elif path.endswith("multiple_instances.cpp"):
            rule = "executable"
        lookups.append(Lookup(name, where, (Pattern(text),), rule))
    return lookups, errors


def inventory(root):
    sources = {}
    headers = {}
    for file in sorted(root.rglob("*")):
        path = file.relative_to(root)
        if file.suffix not in {".cpp", ".hpp", ".h", ".c", ".inl", ".cc", ".cxx"} or set(
            path.parts
        ) & {"tests", "third_party", "generated", "vendor", "node_modules", "build"}:
            continue
        source = file.read_text(encoding="utf-8")
        sources[path.as_posix()] = source
        if file.suffix in {".h", ".hpp"}:
            code, strings = tokenize(source)
            for name, ref in re.findall(r"\b(\w+)\s*(?:\[\s*\])?\s*=\s*(@\d+)", code):
                if PATTERN.fullmatch(strings[ref]):
                    headers[name] = strings[ref]
    lookups, errors = [], []
    for path, source in sources.items():
        items, issues = extract(path, source, headers)
        lookups.extend(items)
        errors.extend(issues)
    # A header definition and its consuming call are one lookup. Still check
    # literals in headers that are not referenced by any recognized call.
    consumed = {
        p.text
        for item in lookups
        if not item.source.split(":")[0].endswith((".h", ".hpp"))
        for p in item.choices
    }
    return [
        item for item in lookups if not (item.name in headers and item.choices[0].text in consumed)
    ], errors


def operands(tokens):
    """Walk x64 instruction boundaries so an E8 in a stack offset isn't a call.

    Decode the legacy/REX forms used by the client. A signature can stop in
    the middle of an instruction. Unknown opcode bytes can only be skipped.
    """
    data = [0 if "?" in t else int(t, 16) for t in tokens] + [0] * 16
    i = 0
    while i < len(tokens):
        word = 4
        wide = False
        while (
            data[i] in (0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65, 0x66, 0x67, 0xF0, 0xF2, 0xF3)
            or 0x40 <= data[i] <= 0x4F
        ):
            if data[i] == 0x66:
                word = 2
            if 0x48 <= data[i] <= 0x4F:
                wide = True
            i += 1
        op = data[i]
        i += 1
        immediate = 0
        if op == 0x0F:
            op = data[i]
            i += 1
            if 0x80 <= op <= 0x8F:
                yield i, i + 4, "branch"
                i += 4
                continue
            if op in (0x05, 0x0B, 0x31, 0x77, 0xA2) or 0xC8 <= op <= 0xCF:
                continue
            if op in (0x70, 0x71, 0x72, 0x73, 0xA4, 0xAC, 0xBA, 0xC2, 0xC4, 0xC5, 0xC6, 0x3A):
                immediate = 1
            if op in (0x38, 0x3A):
                i += 1
        elif op in (0xE8, 0xE9):
            yield i, i + 4, "branch"
            i += 4
            continue
        elif (
            op < 0x40
            and op % 8 <= 3
            or op in (0x63, 0x69, 0x6B, 0xC0, 0xC1, 0xC6, 0xC7, 0xF6, 0xF7, 0xFE, 0xFF)
            or 0x80 <= op <= 0x8F
            or 0xD0 <= op <= 0xD3
            or 0xD8 <= op <= 0xDF
        ):
            if op in (0x69, 0x81, 0xC7) or op == 0xF7 and data[i] & 0x38 == 0:
                immediate = word
            elif (
                op in (0x6B, 0x80, 0x82, 0x83, 0xC0, 0xC1, 0xC6)
                or op == 0xF6
                and data[i] & 0x38 == 0
            ):
                immediate = 1
        else:
            if 0xB8 <= op <= 0xBF:
                i += 8 if wide else word
            elif op in (0x68, 0xA9) or op < 0x40 and op % 8 == 5:
                i += word
            elif (
                0x70 <= op <= 0x7F
                or 0xB0 <= op <= 0xB7
                or op in (0x6A, 0xA8, 0xEB, 0xCD)
                or op < 0x40
                and op % 8 == 4
            ):
                i += 1
            elif op in (0xC2, 0xCA):
                i += 2
            continue

        mode, rm = data[i] >> 6, data[i] & 7
        i += 1
        if mode == 0 and rm == 5:
            yield i, i + 4 + immediate, "lea" if op == 0x8D else "memory"
            i += 4
        elif mode != 3:
            if rm == 4:
                sib = data[i]
                i += 1
                if mode == 0 and sib & 7 == 5:
                    i += 4
            i += [0, 1, 4][mode]
        i += immediate


def lint(lookups):
    errors = []
    for lookup in lookups:
        for pattern in lookup.choices:
            tokens = pattern.text.split()
            offsets = {at for at, _, _ in operands(tokens)}
            if pattern.displacement >= 0:
                offsets.add(pattern.displacement)
            for offset in sorted(offsets):
                disp = tokens[offset : offset + 4]
                if 0 < sum("?" in t for t in disp) < 4:
                    errors.append(
                        f"{lookup.source} {lookup.name} partial disp32 at +{offset}: {' '.join(disp)}"
                    )
    return errors


class Image:
    """Map PE32+ raw sections at their RVAs, including zero-initialized data."""

    def __init__(self, raw):
        if raw[:2] != b"MZ":
            raise ValueError("missing DOS header")
        pe = struct.unpack_from("<I", raw, 60)[0]
        if raw[pe : pe + 4] != b"PE\0\0" or raw[pe + 4 : pe + 6] != b"\x64\x86":
            raise ValueError("expected an AMD64 PE")
        count = struct.unpack_from("<H", raw, pe + 6)[0]
        opt = struct.unpack_from("<H", raw, pe + 20)[0]
        start = pe + 24
        if opt < 64 or raw[start : start + 2] != b"\x0b\x02":
            raise ValueError("expected PE32+")
        self.base = struct.unpack_from("<Q", raw, start + 24)[0]
        size, headers = struct.unpack_from("<II", raw, start + 56)
        if (
            not 0 < headers <= min(size, len(raw))
            or size > 512 * 1024 * 1024
            or not 1 <= count <= 96
        ):
            raise ValueError("invalid image size or section count")
        self.data = bytearray(size)
        self.data[:headers] = raw[:headers]
        self.sections = {}
        self.cache = {}
        for i in range(count):
            at = start + opt + 40 * i
            name, length, rva, n, offset = struct.unpack_from("<8sIIII", raw, at)
            name = name.rstrip(b"\0").decode("ascii")
            length = length or n
            if (
                rva < headers
                or rva + length > size
                or offset + n > len(raw)
                or name in self.sections
                or any(rva < b and rva + length > a for a, b in self.sections.values())
            ):
                raise ValueError(f"invalid section {name}")
            self.sections[name] = (rva, rva + length)
            self.data[rva : rva + min(n, length)] = raw[offset : offset + min(n, length)]
            flags = struct.unpack_from("<I", raw, at + 36)[0]
            if name == ".text" and not flags & 0x20000000:
                raise ValueError("non-executable .text")
            if name == ".data" and not flags & 0x80000000:
                raise ValueError("non-writable .data")
        if ".text" not in self.sections:
            raise ValueError("missing .text")

    def contains(self, section, rva, size=1):
        lo, hi = self.sections.get(section, (0, 0))
        return lo <= rva and rva + size <= hi

    def require(self, section, rva, size=1):
        if not self.contains(section, rva, size):
            raise ValueError(f"expected {section} at RVA {rva:#x}")
        return rva

    def rip(self, at, disp, end):
        self.require(".text", at, max(disp + 4, end))
        return at + end + struct.unpack_from("<i", self.data, at + disp)[0]

    def pointer(self, at):
        self.require(".rdata", at, 8)
        return struct.unpack_from("<Q", self.data, at)[0] - self.base

    def has_class(self, table, key):
        if not self.contains(".rdata", table - 8, 16):
            return False
        locator = self.pointer(table - 8)
        if not self.contains(".rdata", locator, 24):
            return False
        signature, _, _, descriptor, _, self_rva = struct.unpack_from("<6I", self.data, locator)
        name = key.encode() + b"\0"
        return (
            signature == 1
            and locator == self_rva
            and self.contains(".data", descriptor, 16 + len(name))
            and self.data.startswith(name, descriptor + 16)
        )

    def matches(self, text):
        if text not in self.cache:
            self.cache[text] = list(scan(self.data, text))
        return self.cache[text]


def scan(data, text):
    """Anchor on the longest literal run and check every candidate, including overlaps."""
    tokens = text.split()
    chunks = []
    for i, token in enumerate(tokens):
        if "?" in token:
            continue
        if not chunks or chunks[-1][0] + len(chunks[-1][1]) != i:
            chunks.append((i, bytearray()))
        chunks[-1][1].append(int(token, 16))
    if not chunks:
        raise ValueError("pattern has no fixed bytes")
    offset, anchor = max(chunks, key=lambda item: len(item[1]))
    pos = offset
    while (pos := data.find(anchor, pos)) >= 0:
        start = pos - offset
        if start + len(tokens) <= len(data) and all(
            data.startswith(b, start + j) for j, b in chunks
        ):
            yield start
        pos += 1


def selected(image, lookup, pattern, at, resolved):
    rule = lookup.rule
    if rule == "unique":
        return True
    if rule == "lambda":
        table = image.rip(at, 10, 14)
        if not image.contains(".rdata", table, 24):
            return False
        thunk = image.pointer(table + 16)
        return (
            image.contains(".text", thunk, 9)
            and image.data.startswith(b"\x48\x83\xc1\x08\xe9", thunk)
            and image.rip(thunk, 5, 9) == resolved.get("ModPakLambda")
        )
    if rule == "rows":
        return image.rip(at, 46, 50) == resolved["BlacksmithWorkpieceDatabase"] + 48
    if rule == "setter":
        return image.rip(at, 17, 21) == resolved["WorkpieceLookup"]
    target = image.rip(at, pattern.displacement, pattern.end)
    if rule == "vtable_class":
        return image.has_class(target, lookup.key)
    if rule == "text":
        text = lookup.key.encode() + b"\0"
        return image.contains(".rdata", target, len(text)) and image.data.startswith(text, target)
    if rule == "callee":
        return target == resolved[lookup.key]
    raise ValueError(f"unknown rule {rule}")


def check_operands(image, at, tokens):
    # A LEA may load a callback as well as an object. The resolver's explicit
    # operands get narrower section checks once the lookup's purpose is known.
    for disp, end, kind in operands(tokens):
        if disp + 4 > len(tokens) or not all("?" in t for t in tokens[disp : disp + 4]):
            continue
        target = image.rip(at, disp, end)
        if kind == "branch":
            image.require(".text", target)
        elif kind == "lea" and tokens[end : end + 3] == ["8B", "8C", "82"]:
            # The switch loads the image base, then indexes a table of code RVAs.
            if target != 0:
                raise ValueError("switch base is not the start of the image")
            image.require(".text", at + end, 7)
            table = struct.unpack_from("<I", image.data, at + end + 3)[0]
            image.require(".text", table, 4)
            image.require(".text", struct.unpack_from("<I", image.data, table)[0])
        elif not (
            image.contains(".data", target)
            or image.contains(".rdata", target)
            or kind == "lea"
            and image.contains(".text", target)
        ):
            raise ValueError(f"invalid {kind} target {target:#x} at +{disp}")


def resolve(image, lookup, resolved):
    if lookup.rule == "call_chain":
        # Match the handler first, then require exactly one caller at each step.
        callback, wrapper, handler = lookup.choices
        target = resolve(image, Lookup(lookup.name, lookup.source, (handler,)), resolved)
        for branch in (wrapper, callback):
            caller = Lookup(lookup.name, lookup.source, (branch,), "callee", lookup.name)
            target = resolve(image, caller, {lookup.name: target})
        return target
    counts = []
    for pattern in lookup.choices:
        hits = image.matches(pattern.text)
        if lookup.rule != "unique":
            hits = [at for at in hits if selected(image, lookup, pattern, at, resolved)]
        counts.append(len(hits))
        if len(hits) != 1:
            continue
        at = image.require(".text", hits[0], len(pattern.text.split()))
        check_operands(image, at, pattern.text.split())
        if lookup.database:
            d = lookup.database
            if image.data[at + d - 3 : at + d] not in (b"\x48\x8d\x05", b"\x48\x8d\x0d"):
                raise ValueError("missing database lea")
            return image.require(".data", image.rip(at, d, d + 4))
        if lookup.rule != "unique" or pattern.displacement < 0:
            return at
        operand = at + pattern.displacement
        opcode = image.data[operand - 2 : operand]
        if opcode[-1:] in (b"\xe8", b"\xe9"):
            section = ".text"
        elif (
            opcode[0] == 0x8D
            and not lookup.name.endswith("Database")
            and lookup.name
            not in {
                "PerkDefinitions",
                "TerrainCacheA",
                "TerrainCacheB",
            }
        ):
            section = ".rdata"
        else:
            section = ".data"
        return image.require(section, image.rip(at, pattern.displacement, pattern.end))
    raise ValueError(f"expected one match, got {counts}")


def check_special(image, name, at):
    if name == "TablePatchList":
        load = at + 0xC3
        if not image.data.startswith(b"\x48\x8b\x1d", load):
            raise ValueError("missing CryPak load at +0xC3")
        image.require(".data", image.rip(load, 3, 7), 8)
    elif name == "LevelSystemRescan":
        address = struct.pack("<Q", image.base + at)
        lower, upper = image.sections[".rdata"]
        # Slot ten must belong to the level system, even if other tables reuse the code.
        found = 0
        pos = lower
        while (pos := image.data.find(address, pos, upper)) >= 0:
            if pos % 8 == 0 and image.has_class(pos - 10 * 8, ".?AVCLevelSystem@@"):
                found += 1
            pos += 1
        if found != 1:
            raise ValueError(
                f"expected one CLevelSystem RTTI vtable with Rescan in slot 10, got {found}"
            )
    elif name in ("NavmeshStraightPath", "NavmeshFinalizeSliced"):
        # Check both corner writes and the separate polygon limit at the actual comparisons.
        checks = (
            [(0x5D6, b"\x81\x3f"), (0x65F, b"\x81\x3f")]
            if name == "NavmeshStraightPath"
            else [(0xDA, b"\x49\x81\xf8")]
        )
        for offset, opcode in checks:
            image.require(".text", at + offset, len(opcode) + 4)
            if not image.data.startswith(opcode + struct.pack("<I", 0x800), at + offset):
                raise ValueError(f"missing navmesh 0x800 comparison at +{offset:#x}")
    elif name in ("ModPakLambda", "ApplyBuildInfo", "LoadUserConfigs"):
        offset, expected = {
            "ModPakLambda": (75, b"[Mod] Opening paks in %s"),
            "ApplyBuildInfo": (105, b"wh_sys_MenuBuildInfo"),
            "LoadUserConfigs": (18, b"Loading user cfg files..."),
        }[name]
        target = image.require(".rdata", image.rip(at + offset, 3, 7))
        if not image.data.startswith(expected + b"\0", target):
            raise ValueError(f"missing text {expected!r}")
        if name == "ApplyBuildInfo":
            image.require(".data", image.rip(at + 9, 3, 7), 8)
    elif name == "LocalizeLabel":
        call = at + 0x1DB
        if not image.data.startswith(b"\xe8", call):
            raise ValueError("missing string assignment call")
        image.require(".text", image.rip(call, 1, 5))


def verify(image, lookups):
    resolved = {}
    errors = []
    # Resolve anchors before the signatures that call or reference them.
    order = {"lambda": 1, "callee": 1, "rows": 1, "setter": 2}
    for lookup in sorted(lookups, key=lambda item: order.get(item.rule, 0)):
        try:
            target = resolve(image, lookup, resolved)
            check_special(image, lookup.name, target)
            resolved[lookup.name] = target
        except (ValueError, KeyError, struct.error) as exc:
            errors.append(f"{lookup.source} {lookup.name}: {exc}")
    return {"passed": len(lookups) - len(errors), "total": len(lookups), "errors": errors}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lint", action="store_true", help="check source without opening binaries")
    parser.add_argument("--steam", type=Path)
    parser.add_argument("--epic", type=Path)
    parser.add_argument(
        "--strict", action="store_true", help="require both builds and zero violations"
    )
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)
    if args.strict and not (args.steam and args.epic):
        parser.error("--strict requires --steam and --epic")
    if args.lint == bool(args.steam or args.epic):
        parser.error("choose --lint or supply game binaries")
    items, errors = inventory(CLIENT)
    errors.extend(lint(items))
    lookups = [x for x in items if x.rule != "executable"]
    required = {
        "TablePatchList",
        "LevelSystemRescan",
        "NavmeshStraightPath",
        "NavmeshFinalizeSliced",
        "OpenModPaks",
        "RenderReleaseFlush",
        "RenderReleaseEnqueue",
    }
    for missing in sorted(required - {x.name for x in lookups}):
        errors.append(f"missing required lookup {missing}")
    report = {"lookups": len(lookups), "lint": errors, "builds": {}}
    for build, path in (("Steam", args.steam), ("Epic", args.epic)):
        if not path:
            continue
        try:
            result = verify(Image(path.read_bytes()), lookups)
        except (OSError, ValueError, struct.error, KeyError) as exc:
            result = {"passed": 0, "total": len(lookups), "errors": [str(exc)]}
        report["builds"][build] = result
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(f"WHGame: {len(lookups)} lookups, {len(errors)} lint violations")
        for error in errors:
            print(error)
        for build, result in report["builds"].items():
            print(f"{build}: {result['passed']}/{result['total']} passed")
            for error in result["errors"]:
                print(error)
    return int(bool(errors) or any(r["errors"] for r in report["builds"].values()))


if __name__ == "__main__":
    sys.exit(main())
