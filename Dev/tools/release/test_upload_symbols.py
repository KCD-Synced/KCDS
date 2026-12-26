"""The release's debug symbols for the crash server (upload_symbols.py): which files go, the
token read from the file the release workflow names, and the debug ids the server must register."""

from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upload_symbols  # noqa: E402


def fake_build(folder, without_pdb=()):
    """A build folder with every shipped client binary and, except those named, its PDB."""
    for source, name in upload_symbols.package.CLIENT_BINARIES:
        binary = folder / source
        binary.parent.mkdir(parents=True, exist_ok=True)
        binary.write_bytes(b"MZ")
        if name not in without_pdb:
            binary.with_suffix(".pdb").write_bytes(b"pdb")


def pe_with_codeview(guid, age, debug_directory=True):
    """A minimal PE32+ whose debug directory holds one CodeView (RSDS) record."""
    image = bytearray(0x600)
    image[0:2] = b"MZ"
    struct.pack_into("<I", image, 0x3C, 0x80)
    image[0x80:0x84] = b"PE\0\0"
    # COFF header: machine, one section, ..., optional header size, characteristics.
    struct.pack_into("<HHIIIHH", image, 0x84, 0x8664, 1, 0, 0, 0, 240, 0x2022)
    optional = 0x80 + 24
    struct.pack_into("<H", image, optional, 0x20B)
    if debug_directory:
        # Data directory 6 (debug): RVA 0x2000, one 28-byte entry.
        struct.pack_into("<II", image, optional + 112 + 6 * 8, 0x2000, 28)
    section = optional + 240
    image[section : section + 8] = b".rdata\0\0"
    # Virtual size, virtual address, raw size, raw pointer.
    struct.pack_into("<IIII", image, section + 8, 0x200, 0x2000, 0x200, 0x400)
    record = b"RSDS" + guid.bytes_le + struct.pack("<I", age) + b"/build/x.pdb\0"
    # Debug entry: type 2 (CodeView), size, RVA of the data, file offset of the data.
    struct.pack_into("<IIHHIIII", image, 0x400, 0, 0, 0, 0, 2, len(record), 0x2040, 0x440)
    image[0x440 : 0x440 + len(record)] = record
    return bytes(image)


def fake_signed_build(folder):
    """A build folder whose shipped binaries are PEs with CodeView ids (third-party ones, which
    have no PDB, with none) and whose PDBs are present. Returns {binary name: debug id}."""
    ids = {}
    for source, name in upload_symbols.package.CLIENT_BINARIES:
        binary = folder / source
        binary.parent.mkdir(parents=True, exist_ok=True)
        if name in upload_symbols.THIRD_PARTY:
            binary.write_bytes(b"MZ")
            continue
        guid = uuid.uuid5(uuid.NAMESPACE_URL, name)
        binary.write_bytes(pe_with_codeview(guid, 1))
        binary.with_suffix(".pdb").write_bytes(b"pdb")
        ids[name] = f"{guid}-1"
    return ids


class CodeViewId(unittest.TestCase):
    def test_the_guid_and_the_age_of_the_codeview_record(self):
        guid = uuid.UUID("54ba63dc-a339-2d24-4c4c-44205044422e")
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "a.dll"
            path.write_bytes(pe_with_codeview(guid, 1))
            self.assertEqual(
                upload_symbols.codeview_debug_id(path), "54ba63dc-a339-2d24-4c4c-44205044422e-1"
            )
            path.write_bytes(pe_with_codeview(guid, 0x1A))
            self.assertEqual(
                upload_symbols.codeview_debug_id(path), "54ba63dc-a339-2d24-4c4c-44205044422e-1a"
            )

    def test_no_id_without_a_codeview_record(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "a.dll"
            path.write_bytes(b"MZ")
            self.assertIsNone(upload_symbols.codeview_debug_id(path))
            path.write_bytes(b"not a program")
            self.assertIsNone(upload_symbols.codeview_debug_id(path))
            path.write_bytes(pe_with_codeview(uuid.uuid4(), 1, debug_directory=False))
            self.assertIsNone(upload_symbols.codeview_debug_id(path))
            self.assertIsNone(upload_symbols.codeview_debug_id(Path(folder) / "missing.dll"))


class ExpectedIds(unittest.TestCase):
    def test_each_binary_and_its_pdb_are_expected_under_the_binarys_id(self):
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            ids = fake_signed_build(build)
            expected = upload_symbols.expected_debug_ids(upload_symbols.symbol_files(build))
            self.assertIn(("kcd2s-game-client-v4.dll", ids["kcd2s-game-client-v4.dll"]), expected)
            self.assertIn(("kcd2s-game-client-v4.pdb", ids["kcd2s-game-client-v4.dll"]), expected)
            self.assertEqual(len(expected), 2 * len(ids))

    def test_a_binary_of_ours_without_an_id_is_refused_and_a_third_party_one_is_not(self):
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            fake_signed_build(build)
            files = upload_symbols.symbol_files(build)
            names = [name for name, _ in upload_symbols.expected_debug_ids(files)]
            self.assertNotIn("phonon.dll", names)
            self.assertIn("kcd2s-game-client-v4.dll", names)
            client = next(path for path, name in files if name == "kcd2s-game-client-v4.dll")
            client.write_bytes(b"MZ")
            with self.assertRaises(SystemExit):
                upload_symbols.expected_debug_ids(files)


class Registered(unittest.TestCase):
    def pages(self, *pages):
        """Fake listing(): each page is (pairs, next url or None)."""
        results = iter(pages)

        def listing(url):
            pairs, link = next(results)
            header = f'<{link}>; rel="next"; results="true"; cursor="c"' if link else None
            return pairs, header

        return listing

    def test_next_page_follows_only_a_next_link_with_results(self):
        link = '<https://x/?cursor=p>; rel="previous"; results="false", <https://x/?cursor=n>; rel="next"; results="true"'
        self.assertEqual(upload_symbols.next_page(link), "https://x/?cursor=n")
        self.assertIsNone(upload_symbols.next_page('<https://x/?c=n>; rel="next"; results="false"'))
        self.assertIsNone(upload_symbols.next_page(None))

    def test_every_expected_pair_found_over_several_pages_passes(self):
        wanted = {("a.dll", "id-a"), ("a.pdb", "id-a")}
        pages = self.pages(
            ([("old.dll", "id-old"), ("a.dll", "id-a")], "https://x/2"), ([("a.pdb", "id-a")], None)
        )
        with mock.patch.object(upload_symbols, "listing", pages):
            self.assertEqual(upload_symbols.registered_debug_ids(wanted), wanted)

    def test_it_stops_reading_when_everything_is_found(self):
        wanted = {("a.dll", "id-a")}
        pages = self.pages(([("a.dll", "id-a")], "https://x/2"))
        with mock.patch.object(upload_symbols, "listing", pages):
            self.assertEqual(upload_symbols.registered_debug_ids(wanted), wanted)

    def test_a_pdb_registered_under_another_id_fails_the_release(self):
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            ids = fake_signed_build(build)
            files = upload_symbols.symbol_files(build)
            good = []
            for name, debug_id in ids.items():
                good.append((name, debug_id))
                good.append((Path(name).with_suffix(".pdb").name, debug_id))
            with mock.patch.object(upload_symbols, "listing", self.pages((good, None))):
                upload_symbols.verify_registered(files)
            # The game client's PDB comes back under another id (a stale or foreign build).
            stale = [
                (
                    (name, "00000000-0000-0000-0000-000000000000-1")
                    if name == "kcd2s-game-client-v4.pdb"
                    else (name, debug_id)
                )
                for name, debug_id in good
            ]
            with mock.patch.object(upload_symbols, "listing", self.pages((stale, None))):
                with self.assertRaises(SystemExit):
                    upload_symbols.verify_registered(files)


class SymbolFiles(unittest.TestCase):
    def test_every_shipped_binary_goes_with_its_pdb(self):
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            fake_build(build)
            names = [name for _, name in upload_symbols.symbol_files(build)]
            self.assertIn("kcd2s-game-client-v4.dll", names)
            self.assertIn("kcd2s-game-client-v4.pdb", names)
            self.assertEqual(len(names), 2 * len(upload_symbols.package.CLIENT_BINARIES))

    def test_a_third_party_binary_without_pdb_is_skipped_and_ours_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            fake_build(build, without_pdb={"crashpad_handler.exe", "phonon.dll"})
            names = [name for _, name in upload_symbols.symbol_files(build)]
            self.assertNotIn("crashpad_handler.exe", names)
            self.assertNotIn("phonon.dll", names)
            self.assertIn("kcd2s-game-client-v4.pdb", names)
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            fake_build(build, without_pdb={"kcd2s-game-client-v4.dll"})
            with self.assertRaises(SystemExit):
                upload_symbols.symbol_files(build)


class Token(unittest.TestCase):
    def test_the_token_comes_from_the_file_named(self):
        with tempfile.TemporaryDirectory() as folder:
            token = Path(folder) / "token"
            token.write_text("secret-token\n", encoding="utf8")
            with mock.patch.object(upload_symbols, "token_file", token):
                self.assertEqual(upload_symbols.token(), "secret-token")
            with mock.patch.object(upload_symbols, "token_file", Path(folder) / "missing"):
                with self.assertRaises(SystemExit):
                    upload_symbols.token()


if __name__ == "__main__":
    unittest.main()
