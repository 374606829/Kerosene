"""Read original GUID rows, scheduler program pairs, script exports and stage selectors.

Regenerate the checked-in build input with: story_catalog.py <research directory>.
Only names, menu IDs and catalogue selections are editorial. All invocation operands come
from the matching game files. Refuse ambiguous parallel tables or unknown builds.
"""
import argparse
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib


def u32(data, at):
    return struct.unpack_from("<I", data, at)[0]


def joaat(name):
    value = 0
    for char in name.lower().encode("ascii"):
        value = (value + char) & 0xffffffff
        value = (value + (value << 10)) & 0xffffffff
        value ^= value >> 6
    value = (value + (value << 3)) & 0xffffffff
    value ^= value >> 11
    return (value + (value << 15)) & 0xffffffff


# The site key distinguishes variants of one named program. The English names
# are original program names. The remaining strings are player-facing captions.
NODES = [
    (1001,"Ufo","初遇 · 公路绑架","ufoabductionabandonedcar",0x862BF0AB),
    (1002,"Ufo","飞船 · 逃离 UFO","ufoabductionescapeufo",0x7884441A),
    (1003,"Ufo","设施 · 营救外星人","ufoabductionretrievealien","css_ufoara"),
    (1011,"Kyle","农场 · 凯尔变身任务","farmmonstermanmonstertransform","css_farmtr"),
    (1021,"Highway","公路 · 闹鬼遭遇","hauntedfreeway",0xC82E476E),
    (1022,"Highway","女鬼上车 · 后座现身","hauntedfreewaybackseathaunting",0xE395CAA2),
    (1023,"Highway","车尾 · 后备厢异变","hauntedfreewaytrunkhaunting",0x5D01F694),
    (1024,"Highway","车辆 · 起火","hauntedfreewaycarfire",0xE9C7FC38),
]


def read_records(data):
    if data[:4] != b"PSIN":
        raise ValueError("Expected the story content PSO")
    headers = []
    at = 8
    while data[at+8:at+16] == b"\xaa"*8:
        headers.append(struct.unpack_from("<II", data, at))
        at += 16
    records = {}
    for kind, size in headers:
        at = (at+15) & ~15
        if kind == 0x199C43CD:
            if size % 224:
                raise ValueError("Unsupported story record layout")
            for row in range(at, at+size, 224):
                records[data[row:row+16]] = (u32(data,row+16),*struct.unpack_from("<fff",data,row+48))
        at += size
    return records


def read_exports(data):
    count = u32(data,0xC8)
    start = u32(data,0x100) & 0xfffffff
    return dict(struct.unpack_from("<II",data,start+12*i) for i in range(count))


def decompile_source(root, program, output, function=None):
    command = [root/"openrage-0.2.0-windows-x64/openrage-cli.exe","script","decompile",
               root/f"all-programs/{program:08x}.rsc","--project",root/"config/gta6_script_names/project.json",
               "--level","source","-o",output]
    if function is not None:
        command.extend(["--function",f"0x{function:X}"])
    subprocess.run(command,check=True,stdout=subprocess.DEVNULL)
    return output.read_text(encoding="utf-8")


def checkpoint_locations(root, marker):
    """Follow each stage's placement array to the marker read by mission Method_20."""
    index = json.loads((root/"index/pack__story000__story000_script.json").read_text(encoding="utf-8-sig"))
    archive = Path(index["path"])
    if not archive.is_absolute():
        archive = Path(__file__).resolve().parents[2]/archive
    matches = {}
    with archive.open("rb") as stream:
        for entry in index["entries"]:
            if entry["kind"] != "pso":
                continue
            pieces = []
            for offset, stored, unpacked in entry["streams"]:
                stream.seek(offset)
                piece = stream.read(stored)
                if len(piece) != unpacked:
                    piece = zlib.decompress(piece)
                pieces.append(piece)
            data = b"".join(pieces)
            if data[:4] != b"PSIN" or struct.pack("<I", marker) not in data:
                continue
            sections = {}
            cursor = 0
            while cursor < len(data):
                length = int.from_bytes(data[cursor+4:cursor+8], "big")
                if length < 8 or cursor+length > len(data):
                    raise ValueError("Malformed layout section")
                sections[data[cursor:cursor+4]] = cursor+8
                cursor += length
            sizes = {}
            cursor = sections[b"LSCH"]
            while data[cursor+16:cursor+24] == b"\xaa"*8:
                sizes[u32(data,cursor)] = u32(data,cursor+24)
                cursor += 32
            headers = []
            cursor = sections[b"PSIN"]
            while data[cursor+8:cursor+16] == b"\xaa"*8:
                headers.append(struct.unpack_from("<II",data,cursor))
                cursor += 16
            blocks = []
            for kind, size in headers:
                cursor = (cursor+15)&~15
                blocks.append((cursor,size,sizes.get(kind)))
                cursor += size
            for start, size, stride in blocks:
                if stride != 32:
                    continue
                for row in range(start, start+size-31, stride):
                    stage=u32(data,row)
                    pointer, count, capacity = struct.unpack_from("<QHH",data,row+16)
                    block = (pointer&0xfff)-1
                    if not 0 <= block < len(blocks) or count > capacity:
                        continue
                    base, limit, placement_size = blocks[block]
                    offset = pointer>>20
                    if placement_size != 64 or offset+count*64 > limit:
                        continue
                    for at in range(base+offset,base+offset+count*64,64):
                        if u32(data,at) != marker or u32(data,at+48) != marker:
                            continue
                        pose = (*struct.unpack_from("<fff",data,at+16),struct.unpack_from("<f",data,at+40)[0])
                        if all(map(math.isfinite,pose)):
                            matches.setdefault(stage,set()).add(pose)
    return {stage:next(iter(poses)) for stage,poses in matches.items() if len(poses)==1}


def vehicle_director_binding(root, director_source):
    """Follow the story000 factory which publishes the child's vehicle argument."""
    program = joaat("gamemodes.story000")
    with tempfile.TemporaryDirectory() as work:
        source = decompile_source(root,program,Path(work)/"vehicle-director.cs")
    classes = {m[1]:m[2] for m in re.finditer(
        r"^class type_([A-F0-9]+)\b[^{}]*\{(.*?)^\}",source,re.M|re.S)}

    def one(values, label):
        matches = set(values)
        if len(matches)!=1:
            raise ValueError(f"Expected one original vehicle {label}, found {len(matches)}")
        return matches.pop()

    child_argument = "49BF070EA6A5DE33"
    register_argument = (rf"program_[0-9A-F]+\.func_[0-9A-F]+\(\w+,\s*type_80000005\.Method_1\("
                         rf"typeof\(type_{child_argument}\)\.TypeHandle\), \w+\)")
    producer = one((name for name,body in classes.items()
        if f"new type_{child_argument}()" in body and re.search(register_argument,body)), "argument producer")
    factory_pattern = rf"type_{producer} func_([0-9A-F]+)\(\)\s*\{{\s*return new type_{producer}\b"
    service,factory = one(((name,m[1]) for name,body in classes.items()
        for m in re.finditer(factory_pattern,body)), "service factory")
    record,key,key_field = one(re.findall(
        rf"= this\.func_{factory};\s*\w+\.Method_0\(new type_([A-F0-9]+) "
        r"\{ f_8 = (0x[A-F0-9]+), f_10 = \w+ \}\);\s*this\.f_([0-9A-F]+) = \2;",classes[service]),"registration")
    payload = one(re.findall(r"typeof\(type_([A-F0-9]+)\)\.TypeHandle",classes[record]),"registered payload")
    # The registration and invocation have to agree on the boxed type. Follow
    # the position and entity stores in the same original call site.
    call = one((m[0] for m in re.finditer(
        rf"type_{payload} (\w+) = default;[^{{}}]+?box<type_{payload}>\(\1\)",source)
        if ".Method_1(" in m[0]),"call site")
    if not re.search(r"\.f_0 = rva_03C09D00\((\w+), 0\);\s*\w+\.f_10 = \1;", call):
        raise ValueError("Vehicle position/reference fields changed")
    manager_field = one(re.findall(r"type_712CEC26B26C365F \w+ = \w+\.f_([A-F0-9]+);",call),"director field")
    dispatch = one((m[1] for m in re.finditer(
        r"virtual Cell Method_\d+\(Cell p1, Cell p2, Cell p3, void\* p4, Cell p5, Cell p6, Cell p7\)"
        r" // func_([A-F0-9]+)\s*\{(.*?)^    \}",director_source,re.M|re.S)
        if "this.f_38.Method_27(p1" in m[2] and "local_0.f_8, p4," in m[2]),"director method")
    data=(root/f"all-programs/{program:08x}.rsc").read_bytes()
    table=u32(data,0x30)&0xfffffff
    def type_index(name):
        return one((i for i in range(u32(data,0x28))
                    if struct.unpack_from("<Q",data,table+136*i+16)[0]==int(name,16)),"type index")
    value_index=type_index(payload)
    if struct.unpack_from("<H",data,table+136*value_index+0x70)[0]!=32:
        raise ValueError("Unexpected original boxed vehicle argument size")
    return (f"inline constexpr uint32_t vehicleFactory=0x{factory}, vehicleKey={key}, vehicleDispatch=0x{dispatch};\n"
            f"inline constexpr uint32_t vehicleManagerField=0x{manager_field}, vehicleKeyField=0x{key_field};\n"
            f"inline constexpr uint64_t vehicleServiceType=0x{service}ull, vehiclePayloadType=0x{payload}ull;\n"
            f"inline constexpr uint32_t vehicleServiceIndex={type_index(service)}, vehiclePayloadIndex={value_index};\n")


def director_binding(root):
    # Resolve the two manager callbacks and the wrapper that passes a boxed
    # content GUID. Reject an ambiguous or structurally different game build.
    program=joaat("gamemodes")
    with tempfile.TemporaryDirectory() as work:
        source=decompile_source(root,program,Path(work)/"director.cs")
    def one(pattern,text):
        matches=re.findall(pattern,text,re.M)
        if len(matches)!=1:raise ValueError(f"Expected exactly one director binding matching {pattern}")
        return matches[0]
    notify=one(r"rva_04A8FDD0\(this\.func_([0-9A-F]+)\);",source)
    launcher=one(r"type_80000002 local_\d+ = this\.func_([0-9A-F]+);\s*p6\.Method_0\(new type_E44C58CAEFF5D029\s*"
                 r"\{ f_8 = (0x[0-9A-F]+), f_10 = local_\d+ \}\);\s*this\.f_90 = \2;",source)[0]
    wrapper=one(r"^Cell func_([0-9A-F]+)\(void\* p0, Cell p1, Cell p2\)\s*\{[^}]*\{[^}]*\}[^}]*"
                r"\.Method_1\(\w+, p1, p2, box<type_44B02CC247F0DBE1>\(p1, p2\)",source)
    cli=root/"openrage-0.2.0-windows-x64/openrage-cli.exe"
    binary=root/f"all-programs/{program:08x}.rsc"
    for entry,argc in ((notify,2),(launcher,1),(wrapper,3)):
        listing=subprocess.check_output([cli,"script","compiled",binary,"--disasm-function","0x"+entry],encoding="utf-8")
        if not re.search(rf"{entry}\s+083\s+enter\s+args {argc}\b",listing):
            raise ValueError("Director binding does not match the original program")
    # The mission runtime takes the real exported callback from the first
    # scripted node's factory. Its stage transition updates the checkpoint.
    with tempfile.TemporaryDirectory() as work:
        sample=Path(work)/"node.cs"
        node=decompile_source(root,joaat("ufoabductionretrievealien"),sample)
        provider=one(r"f_10 = program_([A-F0-9]+)\.func_[A-F0-9]+\(p1, p0\.f_8\) \};",node)
        mission_source=decompile_source(root,int(provider,16),sample)
    mission=one(r"^// OpenRage: GTA VI script, program 0x([A-F0-9]+)",mission_source)
    callback=one(r"rva_04465CD0\(this\.func_([A-F0-9]+)\);\s*rva_04465D30\(this\.func_[A-F0-9]+\);\s*rva_04468310\(\(int\)local_0\.f_0, \(int\)local_0\.f_4, 1\);",mission_source)
    candidates=re.findall(r"virtual Cell Method_15\(Cell p1, Cell p2, Cell p3, Cell p4\) // func_([A-F0-9]+)\s*\{(.*?)^    \}",mission_source,re.M|re.S)
    transitions=[at for at,body in candidates if "this.f_178.Method_3((uint)p1," in body and "this.f_1C0 = 0L;" in body]
    if len(transitions)!=1:raise ValueError("Missing unique live chapter transition")
    transition=transitions[0]
    for at,argc in ((callback,2),(transition,5)):
        listing=subprocess.check_output([cli,"script","compiled",root/f"all-programs/{mission.lower()}.rsc","--disasm-function","0x"+at],encoding="utf-8")
        if not re.search(rf"{at}\s+083\s+enter\s+args {argc}\b",listing):
            raise ValueError("Mission callback signature changed")
    return ("// Generated from gamemodes' registration and GUID start paths.\n#pragma once\n#include <cstdint>\n"
            "namespace trainer::director {\n"
            f"inline constexpr uint32_t program=0x{program:08X}, notification=0x{notify}, "
            f"launcherFactory=0x{launcher}, start=0x{wrapper};\n"
            f"inline constexpr uint32_t mission=0x{mission}, chapterCallback=0x{callback}, transition=0x{transition};\n"
            +vehicle_director_binding(root,source)+"}\n")


def phase_bindings(root):
    """Resolve a named scene to the original stage that registers or prepares it."""
    scenes = [
        ("ufoabductionretrievealien","scripted@simple_character_strands@css_ufoara@ig6_ufo_attack@css_ufoara_ig6_ufo_attack_suvs","UFO 袭击车队 · IG6","outro"),
        ("farmmonstermanmonstertransform","css_farmtr_mcs1_monster_reveal","凯尔现身 · 谷仓变身",None),
    ]
    lines = ["// Generated from the original scene selector, stage factory and mission descriptor."]
    with tempfile.TemporaryDirectory() as work:
        for program,scene,label,named_stage in scenes:
            pg = joaat(program)
            path = root/f"all-programs/{pg:08x}.rsc"
            data = path.read_bytes()
            out = Path(work)/"original.cs"
            source = decompile_source(root,pg,out)
            funcs = {int(m[1],16):m[2] for m in re.finditer(r"^\w+ func_([0-9A-F]+)\([^\n]*\)\s*\n\{(.*?)^\}",source,re.M|re.S)}
            def unique(values):
                distinct=set(values)
                if len(distinct)!=1:raise ValueError(f"{program}: ambiguous scene binding {distinct!r}")
                return distinct.pop()
            selector,slot = unique((at,int(m[1])) for at,body in funcs.items()
                for m in re.finditer(rf"case (\d+):\s*return 0x{joaat(scene):08X};",body))
            prepare = {at for at,body in funcs.items() if re.search(rf"func_{selector:06X}\(\w+, {slot}\)",body)
                       and "rva_04BF3120(" in body}
            if not prepare:raise ValueError(f"No original scene setup for {scene}")
            if named_stage:
                stage = joaat(named_stage)
                ty = unique(int(m[1],16) for m in re.finditer(rf"case 0x{stage:08X}:\s*return new type_([A-F0-9]+)",source))
                types = u32(data,0x30)&0xfffffff
                row = unique(types+136*i for i in range(u32(data,0x28))
                    if struct.unpack_from("<Q",data,types+136*i+16)[0]==ty)
                table = u32(data,row+0x58)&0xfffffff
                slots = struct.unpack_from("<H",data,row+0x7E)[0]
                if not any(struct.unpack_from("<II",data,table+i*8) in {(f,0) for f in prepare} for i in range(slots)):
                    raise ValueError(f"Scene setup is not owned by stage {named_stage}")
            else:
                stage = unique(int(m[1],16) for body in funcs.values() if "f_178" in body
                    for m in re.finditer(r"case 0x([A-F0-9]+):(.*?)(?=\bcase |\bdefault:|\Z)",body,re.S)
                    if any(f"func_{at:06X}(p0.f_8)" in m[2] for at in prepare))
            descriptor,default = unique((at,int(m[1],16)) for at,body in funcs.items()
                for m in re.finditer(rf"local_0\.f_4 = 0x{pg:08X};\s*local_0\.f_8 = 0x([0-9A-F]+);",body)
                if "local_0.f_18 =" in body)
            marker = unique(int(h,16) for h in re.findall(r"local_0\.f_18 = 0x([0-9A-F]+);",funcs[descriptor]))
            placements=checkpoint_locations(root,marker)
            if stage not in placements:raise ValueError(f"No unique checkpoint for {program}/{stage:08X}")
            pose = ",".join(f"{v:.9f}f" for v in placements[stage])
            lines.append(f'    {{0x{pg:08X},0x{stage:08X},0x{joaat(scene):08X},"{label}",{pose}}},')
            # The stock default export passes the ordered stage IDs to the
            # mission factory. Only publish additional stages with a real
            # factory and a unique checkpoint in the same mission layout.
            entry=funcs[read_exports(data)[0]]
            registered=unique(re.findall(r"new type_[A-F0-9]+\[\] \{\s*((?:0x[A-F0-9]+(?:,\s*)?)+)\s*\}",entry))
            highlights={}
            for asset,caption in [
                ("scripted@simple_character_strands@css_farmtr@ig10_monster_attack@ig10_monster_attack","围堵现场 · 怪物袭击（IG10）"),
            ]:
                asset_id=joaat(asset)
                match=re.search(rf"case (\d+):\s*return 0x{asset_id:08X};",funcs[selector])
                if not match:continue
                loaders={at for at,body in funcs.items() if re.search(rf"func_{selector:06X}\(\w+, {match[1]}\)",body)
                         and "rva_04BF3120(" in body}
                owning_stage=unique(int(branch[1],16) for body in funcs.values() if "f_178" in body
                    for branch in re.finditer(r"case 0x([A-F0-9]+):(.*?)(?=\bcase |\bdefault:|\Z)",body,re.S)
                    if any(f"func_{at:06X}(p0.f_8)" in branch[2] for at in loaders))
                highlights[owning_stage]=(asset_id,caption)
            for ordinal,key in enumerate(re.findall(r"0x([A-F0-9]+)",registered),1):
                chapter=int(key,16)
                if chapter in (default,stage) or chapter not in placements:continue
                if not re.search(rf"case 0x{chapter:08X}:\s*return new type_",source):continue
                name=next((word for word in ("ESCAPE","OUTRO") if joaat(word)==chapter),None)
                asset_id,caption=highlights.get(chapter,(0,f"原版章节 {ordinal} · {name or key}"))
                pose=",".join(f"{v:.9f}f" for v in placements[chapter])
                lines.append(f'    {{0x{pg:08X},0x{chapter:08X},0x{asset_id:08X},"{caption}",{pose}}},')
    return "\n".join(lines)+"\n"


def generate(root):
    owners={joaat(site) if isinstance(site,str) else site for *_,site in NODES}
    catalogs=[]
    for path in (root/"malibu-scheduler/toc_files").rglob("*.pso"):
        data=path.read_bytes()
        if data[:4]!=b"PSIN" or any(struct.pack("<I",key) not in data for key in owners):
            continue
        rows=read_records(data)
        if owners.issubset({r[0] for r in rows.values()}):
            catalogs.append(rows)
    if len(catalogs)!=1:raise ValueError("Expected one story content catalogue")
    records=catalogs[0]
    layouts=[]
    for path in (root/"assets/toc_files").rglob("*.bin"):
        data=path.read_bytes()
        if all(any(g+struct.pack("<I",key) in data for g,row in records.items() if row[0]==key) for key in owners):
            layouts.append(data)
    if len(layouts)!=1:raise ValueError("Expected one compiled layout with all selected content GUIDs")
    layout=layouts[0]
    programs = {int(path.stem,16):read_exports(path.read_bytes()) for path in (root/"all-programs").glob("*.rsc")}

    def padding(at, count):
        return 0 < layout[at] < 32 and layout[at:at+count] == layout[at:at+1]*count

    def record(at):
        source = records.get(layout[at:at+16])
        return bool(source and source[0] == u32(layout,at+16)) or padding(at,24)

    def pair(at):
        program, entry = struct.unpack_from("<II",layout,at)
        return entry in programs.get(program,{}) or padding(at,8)

    lines = ["// Generated from original story catalogues and script exports by tools/story_catalog.py."]
    for key,group,label,script,site in NODES:
        name = joaat(site) if isinstance(site,str) else site
        pg = joaat(script)
        candidates = set()
        for guid,(owner,x,y,z) in records.items():
            if owner != name:
                continue
            for match in re.finditer(re.escape(guid+struct.pack("<I",owner)),layout):
                row = match.start()
                begin = end = row
                while begin >= 24 and record(begin-24):
                    begin -= 24
                while end+24 <= len(layout) and record(end):
                    end += 24
                index, count = (row-begin)//24, (end-begin)//24
                # Arrays begin on 64-byte boundaries. Find the equal-length
                # parallel array whose selected element names this program.
                needle = struct.pack("<I",pg)
                for hit in re.finditer(re.escape(needle),layout[end:]):
                    position = end+hit.start()
                    table = position-index*8
                    after = table+8*count
                    if table < end or table%64 or after+8 > len(layout) or pair(after):
                        continue
                    if not all(pair(table+8*i) for i in range(count)):
                        continue
                    entry = u32(layout,position+4)
                    candidates.add((guid,x,y,z,entry,programs[pg][entry]))
        if len(candidates) != 1:
            raise ValueError(f"{script}: expected one matching export and site, found {len(candidates)}")
        guid,x,y,z,entry,offset = candidates.pop()
        lo,hi = struct.unpack("<QQ",guid)
        mode = ""
        if not (x or y or z):
            with tempfile.TemporaryDirectory() as work:
                source = decompile_source(root,pg,Path(work)/"vehicle-node.cs")
            # The initializer fetches a typed argument from the original launch
            # context and retains its two-cell entity handle. Check the reader's
            # stock type as well: many other launch arguments use this pattern.
            reads = re.findall(r"if \(program_([0-9A-F]+)\.func_([0-9A-F]+)\(p2\.f_8, &p0\.(f_[0-9A-F]+)\) != 0\)"
                r"\s*\{\s*Global_\d+\.f_0 = \(Cells2\)p0\.\3->f_8;",source)
            if len(reads)!=1:raise ValueError(f"{script}: unknown launch context for a node without a map location")
            library,reader,_ = reads[0]
            with tempfile.TemporaryDirectory() as work:
                vehicle_reader=decompile_source(root,int(library,16),Path(work)/"argument.cs",int(reader,16))
            if "as type_49BF070EA6A5DE33;" not in vehicle_reader:
                raise ValueError(f"{script}: launch argument is not the stock vehicle context")
            mode = ",StorySite::PlayerVehicle"
        lines += [f'    {{{key},StoryGroup::{group},"{label}","{script}",',
                  f'     {{0x{name:08X},0x{pg:08X},0x{entry:08X},0x{lo:016X}ull,0x{hi:016X}ull,'
                  f'{x:.9f}f,{y:.9f}f,{z:.9f}f,"{script}"}},0x{offset:06X}{mode}}},']
    return "\n".join(lines)+"\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("research", type=Path)
    parser.add_argument("--check",action="store_true")
    args = parser.parse_args()
    outputs={"story_nodes.inc":generate(args.research),"story_phases.inc":phase_bindings(args.research),
             "story_director_binding.h":director_binding(args.research)}
    for name,result in outputs.items():
        output=Path(__file__).resolve().parents[1]/name
        if args.check:
            if result != output.read_text(encoding="utf-8"):
                raise SystemExit(f"{name} differs from this game build")
        else:
            output.write_text(result,encoding="utf-8")
    print(f"{len(NODES)} original bindings verified.")
