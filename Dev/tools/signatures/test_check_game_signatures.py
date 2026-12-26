"""Synthetic PE32+ and client source fixtures. No game installation is needed."""

import contextlib
import io
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import check_game_signatures as gate


def fixture():
    """Raw offsets intentionally differ from virtual addresses."""
    raw = bytearray(0x1A00)
    raw[:2] = b"MZ"
    struct.pack_into("<I", raw, 60, 0x80)
    struct.pack_into("<4sHH12xH", raw, 0x80, b"PE\0\0", 0x8664, 3, 240)
    opt = 0x98
    struct.pack_into("<H", raw, opt, 0x20B)
    struct.pack_into("<Q", raw, opt + 24, 0x180000000)
    struct.pack_into("<II", raw, opt + 56, 0x4000, 0x200)
    for i, (name, offset, size, flags) in enumerate(
        [
            (b".text", 0x200, 0x1000, 0x60000020),
            (b".rdata", 0x1200, 0x400, 0x40000040),
            (b".data", 0x1600, 0x400, 0xC0000040),
        ]
    ):
        struct.pack_into(
            "<8sIIII12xI",
            raw,
            opt + 240 + i * 40,
            name,
            0x1000,
            (i + 1) * 0x1000,
            size,
            offset,
            flags,
        )
    return raw


def put(data, at, blob):
    data[at : at + len(blob)] = blob


def relative(data, at, opcode, target):
    put(data, at, opcode + struct.pack("<i", target - at - len(opcode) - 4))


def table(image, key):
    struct.pack_into("<Q", image.data, 0x20F8, image.base + 0x2200)
    struct.pack_into("<6I", image.data, 0x2200, 1, 0, 0, 0x3000, 0, 0x2200)
    put(image.data, 0x3010, key.encode() + b"\0")
    return 0x2100


class SourceTests(unittest.TestCase):
    def test_constants_alternatives_and_nested_calls(self):
        items, errors = gate.extract(
            "sample.cpp",
            """
          constexpr char kSig[] = "48 8D " /* split */ "05 ?? ?? ?? ??";
          constexpr int kDisp = 3;
          resolve_unique("Slot", kSig, kDisp, kDisp + 4);
          resolve_any("Other", {{kSig, 3, 7}, {"E9 ?? ?? CF 00", 1, 5}});
          find_unique("Early", kSig);
          resolve_by_callee("Factory", "E8 ?? ?? ?? ??", 1, 5,
            resolve_by_vtable_class("Ctor", kSig, 3, 7, ".?AVTest@@", false));
        """,
        )
        self.assertEqual(errors, [])
        self.assertEqual([x.name for x in items], ["Slot", "Other", "Early", "Factory", "Ctor"])
        self.assertEqual(items[0].choices[0].end, 7)
        self.assertEqual(len(items[1].choices), 2)
        self.assertEqual(items[3].key, "Ctor")
        self.assertEqual(len(gate.lint(items)), 1)

    def test_partial_operands(self):
        for text in [
            "48 8B 0D ?? ?? 1E 01",
            "FF 15 ?? ?? ?? 04",
            "E9 ?? ?? CF 00",
            "0F 85 01 ?? ?? ??",
            "E8 ?? 00 00 00",
            "E8 ??",
            "F0 01 05 ?? ?? ?? FF",
            "F3 0F 10 0D 01 ?? 03 04",
            "83 3D ? ? 00 00 00",
        ]:
            with self.subTest(text=text):
                items, errors = gate.extract("x.cpp", f'resolve_unique("x", "{text}");')
                self.assertEqual(errors, [])
                self.assertEqual(len(gate.lint(items)), 1)

    def test_call_chain_requires_branch_operands(self):
        source = """
          resolve_by_call_chain("Key", {"E9 ?? ?? ?? ??", 1, 5},
                                {"53 E8 ?? ?? ?? ??", 2, 6}, {"40 53 C3"});
        """
        for invalid in ("1, 5", "2, 7"):
            items, errors = gate.extract("x.cpp", source.replace("2, 6", invalid))
            self.assertIn("relative branch", errors[0])
        items, errors = gate.extract("x.cpp", source.replace("E8 ??", "E8 03"))
        self.assertEqual(errors, [])
        self.assertEqual(len(gate.lint(items)), 1)

    def test_stack_offsets_and_short_branches_are_not_rel32(self):
        items, errors = gate.extract(
            "x.cpp",
            """
          resolve_unique("x", "0F 29 70 E8 48 8B 0D ?? ?? ?? ?? 75 ?? 48 83 E9 0C E8 ?? ?? ?? ??");
          resolve_unique("y", "49 8B E8 E8 ?? ?? ?? ?? 48 8B 99 ?? 09 00 00");
        """,
        )
        self.assertEqual(errors + gate.lint(items), [])

    def test_offsets_ignore_comments_and_logging(self):
        _, errors = gate.extract(
            "x.cpp",
            """
          // image + 0x111
          log("image + 0x123 and kFakeRva = 0x1");
          auto address = image /* module */ + 0x130;
          constexpr auto kTargetRva = 0x442u;
          auto real = image + offset;
        """,
        )
        self.assertEqual(len(errors), 2)

    def test_unknown_pattern_fails_closed(self):
        _, errors = gate.extract("x.cpp", 'resolve_unique("Broken", kAbsent);')
        self.assertIn("Broken", errors[0])

    def test_header_and_source_share_one_lookup(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "sample.hpp").write_text('constexpr char kCode[] = "E8 ?? ?? ?? ??";')
            (root / "sample.cpp").write_text('resolve_unique("Reader", kCode, 1, 5);')
            items, errors = gate.inventory(root)
            self.assertFalse(errors)
            self.assertEqual([x.name for x in items], ["Reader"])

    def test_source_navmesh_limit_cannot_drift(self):
        _, errors = gate.extract(
            "runtime/world/navmesh_paths.hpp",
            "constexpr int kEngineMaxPoints = 256; constexpr int kEngineMaxPolygons = 2048;",
        )
        self.assertEqual(len(errors), 1)
        self.assertIn("kEngineMaxPoints", errors[0])


class BinaryTests(unittest.TestCase):
    def setUp(self):
        self.image = gate.Image(fixture())
        self.data = self.image.data

    def test_mapping_and_zero_fill(self):
        raw = fixture()
        raw[0x202] = 0xAB
        self.assertEqual(gate.Image(raw).data[0x1002], 0xAB)
        self.assertTrue(self.image.contains(".data", 0x3FF8, 8))
        self.assertFalse(self.image.contains(".data", 0x3FF9, 8))
        with self.assertRaises(ValueError):
            gate.Image(raw[:-1])

    def test_overlapping_and_outside_code(self):
        self.assertEqual(list(gate.scan(b"\xaa" * 4, "AA ?? AA")), [0, 1])
        put(self.data, 0x2100, b"\xab\xcd")
        lookup = gate.Lookup("x", "test", (gate.Pattern("AB CD"),))
        with self.assertRaisesRegex(ValueError, ".text"):
            gate.resolve(self.image, lookup, {})

    def test_alternatives_and_signed_rip(self):
        put(self.data, 0x1000, b"\xab" * 3)
        relative(self.data, 0x1100, b"\xe8", 0x1080)
        choices = (gate.Pattern("AB AB"), gate.Pattern("E8 ?? ?? ?? ??", 1, 5))
        self.assertEqual(gate.resolve(self.image, gate.Lookup("x", "test", choices), {}), 0x1080)
        for text in ("AB AB", "FE ED"):
            self.assertEqual(
                gate.verify(self.image, [gate.Lookup("x", "test", (gate.Pattern(text),))])[
                    "passed"
                ],
                0,
            )

    def test_wrong_target_section(self):
        relative(self.data, 0x1000, b"\x48\x8b\x05", 0x2000)
        pattern = gate.Pattern("48 8B 05 ?? ?? ?? ??", 3, 7)
        with self.assertRaisesRegex(ValueError, ".data"):
            gate.resolve(self.image, gate.Lookup("x", "test", (pattern,)), {})

    def test_callback_follows_jump_and_wrapper_call(self):
        items, errors = gate.extract(
            "x.cpp",
            """
            resolve_by_call_chain("Key", {"E9 ?? ?? ?? ?? C3", 1, 5},
                                  {"53 E8 ?? ?? ?? ??", 2, 6}, {"40 53 C3"});
            """,
        )
        self.assertEqual(errors, [])
        (lookup,) = items
        put(self.data, 0x1050, b"\x40\x53\xc3")
        for at, wrapper, handler in [(0x1100, 0x1300, 0x1080), (0x1200, 0x1400, 0x1050)]:
            relative(self.data, at, b"\xe9", wrapper)
            put(self.data, at + 5, b"\xc3")
            relative(self.data, wrapper, b"\x53\xe8", handler)
        self.assertEqual(gate.resolve(self.image, lookup, {}), 0x1200)
        self.data[0x1206] = 0x90
        self.assertEqual(gate.resolve(self.image, lookup, {}), 0x1200)
        relative(self.data, 0x1100, b"\xe9", 0x1400)
        with self.assertRaisesRegex(ValueError, "one match"):
            gate.resolve(self.image, lookup, {})
        relative(self.data, 0x1300, b"\x53\xe8", 0x1050)
        with self.assertRaisesRegex(ValueError, "one match"):
            gate.resolve(self.image, lookup, {})
        self.data[0x1050] = 0
        with self.assertRaisesRegex(ValueError, "one match"):
            gate.resolve(self.image, lookup, {})

    def test_wildcarded_call_inside_entry_must_reach_code(self):
        relative(self.data, 0x1000, b"\x53\xe8", 0x3000)
        lookup = gate.Lookup("x", "test", (gate.Pattern("53 E8 ?? ?? ?? ??"),))
        with self.assertRaisesRegex(ValueError, ".text"):
            gate.resolve(self.image, lookup, {})

    def test_memory_reference_includes_trailing_immediate(self):
        put(self.data, 0x1000, b"\x83\x3d" + struct.pack("<i", 0x2000 - 0x1007) + b"\x00")
        gate.check_operands(self.image, 0x1000, "83 3D ?? ?? ?? ?? 00".split())

    def test_image_relative_switch_checks_table_entry(self):
        relative(self.data, 0x1000, b"\x48\x8d\x15", 0)
        put(self.data, 0x1007, b"\x8b\x8c\x82" + struct.pack("<I", 0x1500))
        tokens = "48 8D 15 ?? ?? ?? ?? 8B 8C 82".split()
        struct.pack_into("<I", self.data, 0x1500, 0x1100)
        gate.check_operands(self.image, 0x1000, tokens)
        struct.pack_into("<I", self.data, 0x1500, 0x3000)
        with self.assertRaisesRegex(ValueError, ".text"):
            gate.check_operands(self.image, 0x1000, tokens)

    def test_text_database_and_duplicate(self):
        put(self.data, 0x2100, b"Recipe\0")
        for at, target in [(0x1100, 0x2100), (0x1200, 0x2101)]:
            relative(self.data, at, b"\x48\x8d\x15", target)
            relative(self.data, at + 7, b"\x48\x8d\x05", 0x3600)
        lookup = gate.Lookup(
            "x", "test", (gate.Pattern("48 8D 15 ?? ?? ?? ??", 3, 7),), "text", "Recipe", 10
        )
        self.assertEqual(gate.resolve(self.image, lookup, {}), 0x3600)
        relative(self.data, 0x1200, b"\x48\x8d\x15", 0x2100)
        with self.assertRaisesRegex(ValueError, "one match"):
            gate.resolve(self.image, lookup, {})

    def test_rescan_requires_rtti_and_slot(self):
        start = table(self.image, ".?AVCLevelSystem@@")
        struct.pack_into("<Q", self.data, start + 80, self.image.base + 0x1100)
        gate.check_special(self.image, "LevelSystemRescan", 0x1100)
        self.data[0x3015] ^= 1
        with self.assertRaisesRegex(ValueError, "RTTI"):
            gate.check_special(self.image, "LevelSystemRescan", 0x1100)

    def test_cry_pak_requires_exact_load_and_writable_slot(self):
        relative(self.data, 0x10C3, b"\x48\x8b\x1d", 0x3000)
        gate.check_special(self.image, "TablePatchList", 0x1000)
        for opcode, target in [(b"\x48\x8b\x0d", 0x3000), (b"\x48\x8b\x1d", 0x2000)]:
            relative(self.data, 0x10C3, opcode, target)
            with self.assertRaises(ValueError):
                gate.check_special(self.image, "TablePatchList", 0x1000)

    def test_lambda_thunk_must_jump_to_resolved_function(self):
        relative(self.data, 0x1007, b"\x48\x8d\x05", 0x2100)
        struct.pack_into("<Q", self.data, 0x2110, self.image.base + 0x1200)
        relative(self.data, 0x1200, b"\x48\x83\xc1\x08\xe9", 0x1100)
        lookup = gate.Lookup("OpenModPaks", "test", (), "lambda")
        for target in (0x1100, 0x1110):
            self.assertEqual(
                gate.selected(self.image, lookup, None, 0x1000, {"ModPakLambda": target}),
                target == 0x1100,
            )

    def test_each_navmesh_limit(self):
        for name, sites in [
            ("NavmeshStraightPath", [(0x15D6, b"\x81\x3f"), (0x165F, b"\x81\x3f")]),
            ("NavmeshFinalizeSliced", [(0x10DA, b"\x49\x81\xf8")]),
        ]:
            for at, opcode in sites:
                put(self.data, at, opcode + struct.pack("<I", 2048))
            gate.check_special(self.image, name, 0x1000)
            for at, opcode in sites:
                self.data[at + len(opcode)] ^= 1
                with self.assertRaisesRegex(ValueError, "0x800"):
                    gate.check_special(self.image, name, 0x1000)
                self.data[at + len(opcode)] ^= 1

    def test_strict_requires_two_builds(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            gate.main(["--strict", "--steam", "unused"])

    def test_json_reports_independent_build_failures(self):
        with tempfile.TemporaryDirectory() as directory:
            good = Path(directory) / "good.pe"
            bad = Path(directory) / "bad.pe"
            good.write_bytes(fixture())
            bad.write_bytes(b"invalid")
            out = io.StringIO()
            with patch.object(gate, "inventory", return_value=([], [])), contextlib.redirect_stdout(
                out
            ):
                result = gate.main(["--strict", "--steam", str(good), "--epic", str(bad), "--json"])
            self.assertEqual(result, 1)
            builds = json.loads(out.getvalue())["builds"]
            self.assertFalse(builds["Steam"]["errors"])
            self.assertIn("DOS", builds["Epic"]["errors"][0])


if __name__ == "__main__":
    unittest.main()
