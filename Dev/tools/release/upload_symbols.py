"""Upload a release build's private debug symbols to the crash server (GlitchTip).

    python Dev/tools/release/upload_symbols.py --build <cmake build dir> [--dry-run]

Every client binary that ships in the Client zip (package.py CLIENT_BINARIES) is uploaded together
with its PDB, so crash reports from that exact build show function names, files and lines. The PDBs
are never shipped. The upload uses the Sentry debug-file protocol that GlitchTip implements:
gzipped SHA-1-named chunks to the organization's chunk-upload endpoint, then difs/assemble per
file; GlitchTip reads each file's debug id itself. Files the server already has are skipped.

After the upload each binary's debug id (the GUID and age of its PE CodeView record: the id a crash
report names the module by) is checked against the debug ids the server registered for the binary
and for its PDB, so a release whose symbols cannot match its own crashes fails here.

Token: ~/.kcds/glitchtip-symbols-token (project:write), or the file --token-file names (the
release workflow's), read from the file and never printed.
"""

import argparse
import gzip
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import time
import urllib.error
import urllib.request
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parent))
import package  # noqa: E402  (sibling release tool: the list of shipped client binaries)

SERVER = "https://crash.kcdsynced.com"
ORGANIZATION = "kcds"
PROJECT = "kcds-client"
TOKEN = Path.home() / ".kcds/glitchtip-symbols-token"
USER_AGENT = "kcds-release-symbols"
# Seconds to wait for GlitchTip to finish assembling the uploaded files.
ASSEMBLE_TIMEOUT = 120
# Most listing pages to read when looking for the registered debug files.
LISTING_PAGES = 60
# Shipped third-party binaries (sentry-native's crash handler, Steam Audio's prebuilt phonon.dll):
# uploaded when their PDB exists.
THIRD_PARTY = {"crashpad_handler.exe", "phonon.dll"}


def fail(message):
    print("upload_symbols: " + message, file=sys.stderr)
    sys.exit(1)


token_file = TOKEN


def token():
    if not token_file.is_file():
        fail(f"token file missing: {token_file}")
    return token_file.read_text(encoding="utf8").strip()


def request(method, url, body=None, content_type=None):
    message = urllib.request.Request(url, data=body, method=method)
    message.add_header("Authorization", "Bearer " + token())
    message.add_header("User-Agent", USER_AGENT)
    if content_type:
        message.add_header("Content-Type", content_type)
    try:
        with urllib.request.urlopen(message, timeout=120) as response:
            text = response.read().decode("utf8")
            return json.loads(text) if text else None
    except urllib.error.HTTPError as error:
        fail(f"{method} {url} failed ({error.code}): {error.read(300).decode('utf8', 'replace')}")


def symbol_files(build):
    """The shipped client binaries and their PDBs, as (path, name) pairs."""
    files = []
    for source, name in package.CLIENT_BINARIES:
        binary = build / source
        pdb = binary.with_suffix(".pdb")
        if not binary.is_file():
            fail(f"missing {binary}")
        if not pdb.is_file() and name in THIRD_PARTY:
            print(f"{name}: no PDB (third-party build), skipped")
            continue
        if not pdb.is_file():
            fail(f"missing {pdb}: build Release with the PDBs (see CMakeLists.txt)")
        files.append((binary, name))
        files.append((pdb, Path(name).with_suffix(".pdb").name))
    return files


def codeview_debug_id(path):
    """The debug id of a PE file, "<guid>-<age in hex>" in lower case, from its CodeView (RSDS)
    debug directory record; None when the file is not a PE with one."""
    try:
        with open(path, "rb") as file:
            head = file.read(0x1000)
            if len(head) < 0x40 or head[:2] != b"MZ":
                return None
            (pe,) = struct.unpack_from("<I", head, 0x3C)
            file.seek(pe)
            header = file.read(24 + 240)
            if len(header) < 24 or header[:4] != b"PE\0\0":
                return None
            optional_size = struct.unpack_from("<H", header, 20)[0]
            (magic,) = struct.unpack_from("<H", header, 24)
            # The debug directory is data directory 6 (after the 16-byte entries 0-5).
            directories = 24 + (112 if magic == 0x20B else 96)
            if magic not in (0x10B, 0x20B) or optional_size < directories - 24 + 7 * 8:
                return None
            debug_rva, debug_size = struct.unpack_from("<II", header, directories + 6 * 8)
            if debug_rva == 0 or debug_size == 0:
                return None
            sections = struct.unpack_from("<H", header, 6)[0]
            file.seek(pe + 24 + optional_size)
            table = file.read(40 * sections)
            offset = None
            for index in range(len(table) // 40):
                virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from(
                    "<IIII", table, index * 40 + 8
                )
                if virtual_address <= debug_rva < virtual_address + max(virtual_size, raw_size):
                    offset = raw_pointer + debug_rva - virtual_address
                    break
            if offset is None:
                return None
            file.seek(offset)
            entries = file.read(debug_size)
            for start in range(0, len(entries) - 27, 28):
                (kind,) = struct.unpack_from("<I", entries, start + 12)
                (pointer,) = struct.unpack_from("<I", entries, start + 24)
                if kind != 2:
                    continue
                file.seek(pointer)
                record = file.read(24)
                if len(record) == 24 and record[:4] == b"RSDS":
                    guid = uuid.UUID(bytes_le=record[4:20])
                    (age,) = struct.unpack_from("<I", record, 20)
                    return f"{guid}-{age:x}" if age else str(guid)
    except (OSError, struct.error):
        return None
    return None


def expected_debug_ids(files):
    """(name, debug id) pairs the server must register: each binary with a CodeView id, and its
    PDB under the same id. A shipped binary of ours without one cannot be symbolicated: fatal."""
    expected = []
    pdb_names = {name for _, name in files if name.lower().endswith(".pdb")}
    for path, name in files:
        if path.suffix.lower() == ".pdb":
            continue
        debug_id = codeview_debug_id(path)
        if debug_id is None:
            if name in THIRD_PARTY:
                print(f"{name}: no CodeView record (third-party build), not checked")
                continue
            fail(f"{path} has no CodeView debug id: its crashes could not be symbolicated")
        expected.append((name, debug_id))
        pdb = Path(name).with_suffix(".pdb").name
        if pdb in pdb_names:
            expected.append((pdb, debug_id))
    return expected


def next_page(link):
    """The URL of the next listing page from a Link header, or None on the last page."""
    for part in (link or "").split(","):
        if 'rel="next"' in part and 'results="true"' in part:
            found = re.search(r"<([^>]+)>", part)
            if found:
                return found.group(1)
    return None


def registered_debug_ids(wanted):
    """The (name, debug id) pairs of `wanted` the server lists as debug files, reading listing
    pages until every pair is found or the pages end."""
    found = set()
    url = f"{SERVER}/api/0/projects/{ORGANIZATION}/{PROJECT}/files/dsyms/"
    for _ in range(LISTING_PAGES):
        pairs, link = listing(url)
        found.update(pair for pair in pairs if pair in wanted)
        url = next_page(link)
        if url is None or found == wanted:
            break
    return found


def listing(url):
    """One page of the server's debug files as ((name, debug id), ...) and its Link header."""
    message = urllib.request.Request(url, method="GET")
    message.add_header("Authorization", "Bearer " + token())
    message.add_header("User-Agent", USER_AGENT)
    try:
        with urllib.request.urlopen(message, timeout=120) as response:
            rows = json.loads(response.read().decode("utf8") or "[]")
            link = response.headers.get("Link")
    except urllib.error.HTTPError as error:
        fail(f"GET {url} failed ({error.code}): {error.read(300).decode('utf8', 'replace')}")
    pairs = [
        (row.get("objectName"), str(row.get("debugId") or "").lower())
        for row in rows
        if isinstance(row, dict)
    ]
    return pairs, link


def verify_registered(files):
    """Fails unless the server registered every binary and PDB under the id the binary names."""
    expected = {(name, debug_id.lower()) for name, debug_id in expected_debug_ids(files)}
    missing = sorted(expected - registered_debug_ids(expected))
    if missing:
        listed = ", ".join(f"{name} ({debug_id})" for name, debug_id in missing)
        fail(f"the server did not register these debug files under these ids: {listed}")
    print(f"symbols: {len(expected)} debug id(s) verified on {SERVER}")


def chunks_of(data, size):
    return [data[offset : offset + size] for offset in range(0, len(data), size)] or [b""]


def multipart(name, filename, payload):
    boundary = uuid.uuid4().hex
    head = (
        f"--{boundary}\r\n"
        f'Content-Disposition: form-data; name="{name}"; filename="{filename}"\r\n'
        "Content-Type: application/octet-stream\r\n\r\n"
    ).encode("ascii")
    tail = f"\r\n--{boundary}--\r\n".encode("ascii")
    return head + payload + tail, f"multipart/form-data; boundary={boundary}"


def upload(build, dry_run):
    files = symbol_files(build)
    settings = request("GET", f"{SERVER}/api/0/organizations/{ORGANIZATION}/chunk-upload/")
    chunk_size = int(settings["chunkSize"])
    assemble = {}
    for path, name in files:
        data = path.read_bytes()
        pieces = chunks_of(data, chunk_size)
        checksums = [hashlib.sha1(piece).hexdigest() for piece in pieces]
        total = hashlib.sha1(data).hexdigest()
        print(f"{name}: {len(data)} bytes, {len(pieces)} chunk(s)")
        if not dry_run:
            # One chunk per request (GlitchTip's chunksPerRequest is 1); the part's file name is
            # the chunk's SHA-1, which the server verifies after inflating it.
            for piece, checksum in zip(pieces, checksums):
                body, content_type = multipart("file_gzip", checksum, gzip.compress(piece))
                request("POST", settings["url"], body, content_type)
        assemble[total] = {"name": name, "chunks": checksums}
    if dry_run:
        for name, debug_id in expected_debug_ids(files):
            print(f"{name}: debug id {debug_id}")
        return
    url = f"{SERVER}/api/0/projects/{ORGANIZATION}/{PROJECT}/files/difs/assemble/"
    body = json.dumps(assemble).encode("utf8")
    deadline = time.monotonic() + ASSEMBLE_TIMEOUT
    while True:
        states = request("POST", url, body, "application/json")
        missing = [states[key]["missingChunks"] for key in states if states[key]["missingChunks"]]
        if missing:
            fail(f"the server is missing uploaded chunks: {missing}")
        pending = [key for key in states if states[key]["state"] != "ok"]
        if not pending:
            break
        if time.monotonic() > deadline:
            fail(f"{len(pending)} file(s) not assembled after {ASSEMBLE_TIMEOUT} s")
        time.sleep(3)
    print(f"symbols: {len(assemble)} file(s) on {SERVER} ({ORGANIZATION}/{PROJECT})")
    verify_registered(files)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build", required=True, type=Path)
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--token-file", type=Path, default=TOKEN)
    options = parser.parse_args()
    global token_file
    token_file = options.token_file
    upload(options.build, options.dry_run)


if __name__ == "__main__":
    main()
