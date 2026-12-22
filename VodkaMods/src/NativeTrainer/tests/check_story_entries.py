"""Check F5 story entries, replay selectors and director rules against 1.0.2.1 assets."""
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import uuid
import zlib


def verify_catalogue(research, trainer):
    layout = (research / "assets/toc_files/pack__story000__story000_script@4a37000/000001000.bin").read_bytes()
    sections = [(0x23F80, 175, 0x26080), (0x27380, 126, 0x28D00), (0x43940, 294, 0x47A00),
                (0x57D40, 118, 0x5A680), (0x5F5C0, 282, 0x64000), (0x65A80, 131, 0x681C0),
                (0x6C8C0, 96, 0x6DF00), (0x8C500, 994, 0x97F80)]
    original = set()
    for start, count, entries in sections:
        for i in range(count):
            low, high, name, category = struct.unpack_from("<QQII", layout, start + 24*i)
            if category == 0x06031D29:
                program, entry = struct.unpack_from("<II", layout, entries + 8*i)
                original.add((name, program, entry, low, high))
    rows = [tuple(int(h, 16) for h in re.findall(r"0x([0-9A-F]+)", line)[:5])
            for line in (trainer / "discoveries.h").read_text().splitlines() if line.lstrip().startswith("{0x")]
    assert len(rows) == len(original) == 96 and set(rows) == original, "Content, GUID or named entry mismatch"
    for name, program, entry, _, _ in rows:
        body = (research / f"all-programs/{program:08x}.rsc").read_bytes()
        count = struct.unpack_from("<I", body, 0xC8)[0]
        start = struct.unpack_from("<I", body, 0x100)[0] & 0x0fffffff
        exports = [struct.unpack_from("<I", body, start + 12*i)[0] for i in range(count)]
        assert entry in exports, f"Missing export {entry:08X} for {name:08X}"
    print(f"{len(rows)} catalogue GUIDs match their original program and exported entry.")


def verify_west_hamlet(research, trainer):
    """Read the three original entrypoints and verify both sides of the F5 story selection."""
    source = research / "all-programs/35814913.rsc"
    body = source.read_bytes()
    code = struct.unpack_from("<I", body, 0xE8)[0] & 0x0fffffff
    assert struct.unpack_from("<I", body, 0xF8)[0] == 0x1FE23
    n = struct.unpack_from("<I", body, 0xC8)[0]
    table = struct.unpack_from("<I", body, 0x100)[0] & 0x0fffffff
    exports = dict(struct.unpack_from("<II", body, table + 12*i) for i in range(n))
    assert {0x8D8B86E2, 0xDC176E41, 0x8BBAB01F} <= exports.keys()

    patch = (trainer / "shvi-witch.patch").read_text(encoding="utf-8")
    words = [int(re.search(rf"long long {name}=0x([0-9A-F]+)", patch)[1], 16)
             for name in ("local","first")]
    site = code + 0x12ED8
    assert int.from_bytes(body[site:site+8], "little") == words[0]
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / source.name
        candidate = bytearray(body)
        candidate[site:site+8] = words[1].to_bytes(8, "little")
        path.write_bytes(candidate)
        cli = research / "openrage-0.2.0-windows-x64/openrage-cli.exe"

        def disassemble(file, entry):
            return subprocess.check_output([cli, "script", "compiled", file, "--disasm-function", entry],
                                           encoding="utf-8")

        # A sibling is interchangeable here only if it installs exactly the same
        # original controller and the named scene is the sole differing operand.
        template = None
        for name, offset in exports.items():
            listing = disassemble(source, f"0x{offset:06X}")
            selector = f"0x{name:08X}"
            instructions = re.findall(r"^\s*[0-9A-F]{6}\s+[0-9A-F]{3}\s+(.+)$", listing, re.M)
            assert len(instructions) == 27 and sum(selector in op for op in instructions) == 1
            normalized = [op.replace(selector, "<scene>") for op in instructions]
            if template is None:
                template = normalized
            assert normalized == template, f"Different scene controller at {offset:06X}"
        assert len(exports) == 9
        stock = disassemble(source, "0x012ECF")
        routed = disassemble(path, "0x012ECF")
        assert stock.count("0x8BBAB01F") == 1 and stock.replace("0x8BBAB01F", "0x8D8B86E2") == routed
        assert "0x8D8B86E2" in disassemble(source, "0x012E23")
        assert candidate[code+0x12EDB:code+0x12EDF] == body[code+0x12E2F:code+0x12E33]
        candidate[site:site+8] = words[0].to_bytes(8, "little")
        assert candidate == body
    asset_index = json.loads((research / "toc-names.txt").read_text(encoding="utf-8-sig").splitlines()[0])
    pack = trainer.parent / "GTA6.Xbox.v1.0.2.1-CYBERLEEK" / asset_index["archive"]
    script_layouts = next(t for t in asset_index["tables"] if t["base"] == 0x3127000)
    row = next(e for e in script_layouts["entries"] if e["row"] == 1701)
    with pack.open("rb") as archive:
        archive.seek(script_layouts["base"] + row["offset"])
        layout = zlib.decompress(archive.read(row["stored"]))
    assert len(layout) == row["unpacked"] and layout[:4] == b"PSIN"
    roles = {
        0x19BF6828: (-3276.1262, -3252.879, 1.07),
        0xE3EB7C81: (-3282.2144, -3254.7690, 1.31249),
        0xD1C0D82C: (-3280.4502, -3253.0403, 1.07),
    }
    for assignment, position in roles.items():
        marker = struct.pack("<III", 0xD022A479, 0xBE9A5A62, assignment)
        placements = [struct.unpack_from("<fff", layout, match.start()-32)
                      for match in re.finditer(re.escape(marker), layout) if match.start() >= 32]
        assert any(math.dist(point, position) < 0.001 for point in placements)
    print("West Hamlet local and first-encounter selectors verified against the original script.")

def verify_hotel(research, trainer):
    cli = research / "openrage-0.2.0-windows-x64/openrage-cli.exe"
    source = research / "all-programs/530a87aa.rsc"
    original = source.read_bytes()
    code = struct.unpack_from("<I", original, 0xE8)[0] & 0x0fffffff
    patch = (trainer / "shvi-hotel.patch").read_text()
    operand = re.search(r"original=(0x\w+),fallthrough=static_cast<short>\((0x\w+)\)", patch)
    before, after = (int(v, 16) for v in operand.groups())
    offset = code + 0x4F102
    assert struct.unpack_from("<H", original, offset)[0] == before
    with tempfile.TemporaryDirectory() as tmp:
        copy = bytearray(original)
        struct.pack_into("<H", copy, offset, after)
        modified = Path(tmp) / source.name
        modified.write_bytes(copy)
        args = ["--disasm-function", "0x04EFC7"]
        def branch(path):
            listing = subprocess.check_output([cli, "script", "compiled", path, *args], text=True, encoding="utf-8")
            return re.search(r"04F100\s+0A2\s+brnz\s+if a != 0 -> (0x\w+)", listing).group(1)
        assert branch(source) == "0x04F33A" and branch(modified) == "0x04F106"
    print("Hotel seen and unseen paths both reach the original door setup at 04F106 during F5 replay.")


def verify_locations_and_hours(research, trainer):
    maps = research / "malibu-scheduler"
    nodes = {}
    for group in ("story-volumes", "volumes"):
        path = maps / group / "gameshapes/nodes.jsonl"
        for line in path.read_text(encoding="utf-8").splitlines():
            node = json.loads(line)["node"]
            nodes.setdefault(node["name_hash"], []).append(node)
    data = next((maps / "toc_files").glob("*3e23df000/000001000.pso")).read_bytes()
    blocks = []
    at = 8
    while data[at+8:at+16] == b"\xaa"*8:
        blocks.append(struct.unpack_from("<II", data, at))
        at += 16
    bases = []
    for _, size in blocks:
        at = (at + 15) & ~15
        bases.append(at)
        at += size

    def reference(offset):
        word = struct.unpack_from("<Q", data, offset)[0]
        block = (word & 0xfff) - 1
        displacement = word >> 20
        assert 0 <= block < len(bases) and displacement < blocks[block][1]
        return blocks[block][0], bases[block] + displacement

    rows = {}
    for line in (trainer / "discoveries.h").read_text().splitlines():
        if line.lstrip().startswith("{0x"):
            cells = line.strip()[1:-2].split(",")
            rows[int(cells[0], 16)] = cells
    shapes = timed = records = 0
    west = {uuid.UUID(guid).bytes_le: reserved for guid, reserved in (
        ("9e65447e-44d7-48c9-96bf-79d66d1ccc20", True),
        ("e5c427a1-98e0-420f-a6a7-dab9b2cd47b6", True),
        ("35e7b14f-ffb2-424d-b572-df142cd4b62f", False),
    )}
    checked_west = set()
    local_entries = defaultdict(list)
    discovery_families = set()
    reserved_sites = []
    area_only = 0
    for (kind,size),base in zip(blocks,bases):
        if kind != 0x199C43CD:
            continue
        for off in range(base,base+size,224):
            guid = data[off:off+16]
            family, category = struct.unpack_from("<II", data, off+24)
            if category in (0x85E2C250, 0x06031D29) or family == 0x8FAF8F88:
                count = struct.unpack_from("<H", data, off+136)[0]
                rules = []
                if count:
                    _, table = reference(off+128)
                    rules = [reference(table+8*i) for i in range(count)]
                classes = [tag for tag, _ in rules]
                position = struct.unpack_from("<fff", data, off+48)
                if category == 0x85E2C250 and classes == [0x4FC99593]*2:
                    local_entries[family].append(position)
                if category == 0x06031D29:
                    discovery_families.add(family)
                    area_only += classes == [0xA3F831D8]
                    assert 0x287E7D43 not in classes
                if family == 0x8FAF8F88 and 0x287E7D43 in classes:
                    reserved_sites.append(position)
            if guid in west:
                assert guid not in checked_west
                checked_west.add(guid)
                assert struct.unpack_from("<I", data, off+24)[0] == 0x8FAF8F88
                if west[guid]:
                    assert sorted(t for t, _ in rules) == sorted((
                        0x442A06CB, 0x4FC99593, 0xDB37FBE1, 0x2905667B, 0x287E7D43))
                    rule = dict(rules)[0x287E7D43]
                    assert struct.unpack_from("<I", data, rule+16)[0] == 6
                    assert struct.unpack_from("<I", data, rule+24)[0] == 1
                    _, roles = reference(rule+32)
                    assert struct.unpack_from("<I", data, roles)[0] == 0xBE9A5A62
                else:
                    assert [t for t, _ in rules] == [0x4FC99593]*2
                    assert [struct.unpack_from("<f", data, r+32)[0] for _, r in rules] == [350, 365]
            if struct.unpack_from("<I",data,off+28)[0] != 0x06031D29:
                continue
            cells = rows[struct.unpack_from("<I",data,off+16)[0]]
            target = tuple(float(s.removesuffix("f")) for s in cells[5:8])
            hours = tuple(map(int,cells[9:11])) if len(cells)>9 else (-1,-1)
            original = struct.unpack_from("<fff",data,off+48)
            derived = len(cells)==12 and cells[11]=="true"
            if not derived:
                assert math.dist(target,original) < 0.001
            _,table = reference(off+128)
            wanted_hours = (-1,-1)
            for i in range(struct.unpack_from("<H",data,off+136)[0]):
                tag,rule = reference(table+8*i)
                if tag == 0x9E68A6C0:
                    wanted_hours = struct.unpack_from("<ii",data,rule+16)
                    timed += 1
                if tag == 0xA3F831D8:
                    matches = nodes[struct.unpack_from("<I",data,rule+16)[0]]
                    assert len(matches)==1
                    lo,hi = matches[0]["bbox"]
                    originally_inside = any(original) and all(a-0.02 <= x <= b+0.02 for x,a,b in zip(original,lo,hi))
                    assert derived != originally_inside and data[rule+20] == 1
                    if derived:
                        geometry = matches[0]["shape"]
                        if "center" in geometry:
                            assert math.dist(target,geometry["center"]) < 0.001
                        else:
                            verts = geometry["verts"]
                            x,y,z = target
                            crossings = sum((a[1]>y)!=(b[1]>y) and x < a[0]+(y-a[1])*(b[0]-a[0])/(b[1]-a[1])
                                            for a,b in zip(verts,verts[1:]+verts[:1]))
                            assert crossings%2 and geometry["base_z"] < z < geometry["base_z"]+geometry["height"]
                        shapes += 1
            assert wanted_hours == hours
            records += 1
    assert (records, shapes, timed) == (96, 18, 11)
    assert checked_west == set(west)
    assert area_only == 76 and discovery_families.isdisjoint(local_entries)
    assert len(reserved_sites) == 6 and len(local_entries[0x8FAF8F88]) == 3
    assert all(sum(math.dist(site, other) < 20 for other in local_entries[0x8FAF8F88]) == 1
               for site in reserved_sites)
    print("All six reserved witch entries map to three local sites. No discovery family has this route.")
    print("Both West Hamlet role reservations and the local entry's two radius rules match the director.")
    print("96 locations verified, including 18 map-derived targets and 11 original time windows.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("research", type=Path, help="Directory containing the extracted story assets and OpenRAGE")
    research = parser.parse_args().research.resolve()
    trainer = Path(__file__).resolve().parents[1]
    verify_catalogue(research, trainer)
    verify_locations_and_hours(research, trainer)
    verify_hotel(research, trainer)
    verify_west_hamlet(research, trainer)
