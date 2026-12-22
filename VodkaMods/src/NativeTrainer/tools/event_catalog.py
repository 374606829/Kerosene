"""Build the browsable story000 catalogue, native stages and flow successors."""
import argparse
from collections import defaultdict
from itertools import groupby
import json
from pathlib import Path
import re
import struct
from story_catalog import joaat, read_exports, u32


class Pso:
    def __init__(self,path):
        self.data=b=path.read_bytes()
        offset=8
        blocks=[]
        while b[offset+8:offset+16]==b"\xaa"*8:
            blocks.append(struct.unpack_from("<II",b,offset));offset+=16
        self.blocks=[]
        for kind,size in blocks:
            offset=(offset+15)&~15
            self.blocks.append((kind,offset,size));offset+=size
        at=0
        while b[at:at+4]!=b"LSCH":
            size=struct.unpack_from(">I",b,at+4)[0]
            if size<8:raise ValueError("Invalid PSO section")
            at+=size
        at+=8
        headers=[]
        while b[at+16:at+24]==b"\xaa"*8:
            headers.append((u32(b,at),u32(b,at+24),self.short(at+30)));at+=32
        self.types={}
        for kind,stride,count in headers:
            members=[struct.unpack_from("<IIBBHI",b,at+i*16) for i in range(count)]
            self.types[kind]=(stride,members);at+=16*count

    def short(self,at):return struct.unpack_from("<H",self.data,at)[0]
    def member(self,kind,key):return next(m for m in self.types[kind][1] if m[0]==key)
    def ref(self,at):
        word=struct.unpack_from("<Q",self.data,at)[0]
        idx=(word&4095)-1
        if idx<0:raise ValueError("Null PSO reference")
        kind,base,size=self.blocks[idx]
        if word>>20>=size:raise ValueError("Invalid PSO reference")
        return kind,base+(word>>20)
    def entries(self,at):
        if self.short(at+16):
            kind,base=self.ref(at+8)
            for i in range(self.short(at+16)):yield kind,base+i*self.types[kind][0]


def successors(graph,known):
    g=graph
    root,base,_=next(b for b in g.blocks if b[0]==0xbddc5950)
    key,val=0x6098a50e,0x063fa3f2
    props=g.member(root,0xeab9e422)
    guidmap=g.member(props[5],0xb35dbac1)
    content=defaultdict(set)
    for outer,o in g.entries(base+props[1]+guidmap[1]):
        for inner,i in g.entries(o+g.member(outer,val)[1]):
            at=i+g.member(inner,val)[1]
            guid=g.data[at:at+16]
            if guid in known:content[u32(g.data,i+g.member(inner,key)[1])].add(guid)
    at=base+g.member(root,0xe492ee45)[1]
    kind,slots=g.ref(at+8)
    field=g.member(kind,0x93c495af)
    slot=g.types[kind][1][field[4]][5]
    node=g.member(slot,val)
    ports=g.member(node[5],0xd9000d42)
    links=defaultdict(lambda:defaultdict(set))
    for n in range(u32(g.data,at)):
        group=slots+n*g.types[kind][0]
        for j in range(16):
            if g.data[group+g.member(kind,0xb8794c89)[1]+j]>=128:continue
            row=group+field[1]+j*g.types[slot][0]
            source=u32(g.data,row+g.member(slot,key)[1])
            for pk,p in g.entries(row+node[1]+ports[1]+g.member(ports[5],0xdfa67420)[1]):
                v=g.member(pk,val)
                a=p+v[1]+g.member(v[5],0x50c89589)[1]
                count=u32(g.data,a+4)
                if count:
                    _,dst=g.ref(a+8)
                    port=u32(g.data,p+g.member(pk,key)[1])
                    links[source][port].update(struct.unpack_from(f"<{count}I",g.data,dst))
    result=defaultdict(set)
    for source,guids in content.items():
        pending=[(target,source,port) for port,targets in links[source].items() for target in targets]
        visited=set()
        while pending:
            target,junction,output=pending.pop()
            state=target,junction,output
            if target==source or state in visited:continue
            visited.add(state)
            if target in content:
                for guid in guids:
                    result[guid].update((g,junction,output) for g in content[target] if g!=guid)
            else:
                fork=junction==source and len(links[source])==1 and len(links[target])>1
                for port,targets in links[target].items():
                    pending.extend((dst,target if fork else junction,port if fork else output) for dst in targets)
    return result


def program_pairs(layout, rows, exports, additional_anchors=None):
    # Each 64-byte-aligned GUID vector has a parallel vector of actual script
    # exports. Never assign an ambiguous equal-length vector to a content row.
    def pad(at,n):return 0<layout[at]<32 and layout[at:at+n]==layout[at:at+1]*n
    def valid(at):
        g=layout[at:at+16]
        return g in rows and rows[g][0]==u32(layout,at+16)
    def pair(at):
        pg,entry=struct.unpack_from("<II",layout,at)
        return entry in exports.get(pg,{}) or pad(at,8)
    runs=[]
    for at in range(0,len(layout)-24,64):
        if not valid(at) or at>=24 and (valid(at-24) or pad(at-24,24)):continue
        end=at
        while end+24<=len(layout) and (valid(end) or pad(end,24)):end+=24
        runs.append((at,end))
    result=defaultdict(set)
    # A verified binding disambiguates a table after an intervening GUID
    # vector. Require a unique complete vector and validate every export.
    anchors={struct.pack("<QQ",0x11DA795B3490929B,0xD88CFFCE855FD7B4):
             struct.pack("<II",0x96DB713F,0x8E0D1DE7)}
    anchors.update(additional_anchors or {})
    for i,(begin,end) in enumerate(runs):
        count=(end-begin)//24
        bound=runs[i+1][0] if i+1<len(runs) else len(layout)
        matches=[]
        for table in range((end+63)&~63,bound-8*count,64):
            if pair(table) and not pair(table+8*count) and all(pair(table+8*j) for j in range(count)):
                matches.append(table)
        anchored=None
        for j in range(count):
            anchor=anchors.get(layout[begin+j*24:begin+j*24+16])
            if not anchor:continue
            confirmed=[]
            at=layout.find(anchor,end)
            while at>=0:
                table=at-8*j
                if table>=end and table%64==0 and table+8*count<=len(layout) and all(pair(table+8*k) for k in range(count)):
                    confirmed.append(table)
                at=layout.find(anchor,at+1)
            if len(confirmed)!=1 or (anchored is not None and confirmed!=anchored):
                raise ValueError("Original anchored export table no longer matches")
            anchored=confirmed
        if anchored is not None:matches=anchored
        if len(matches)!=1:continue
        for j in range(count):
            pg,entry=struct.unpack_from("<II",layout,matches[0]+8*j)
            guid=layout[begin+24*j:begin+24*j+16]
            if guid in rows and entry in exports.get(pg,{}):result[guid].add((pg,entry))
    return {g:next(iter(v)) for g,v in result.items() if len(v)==1}


def registered_stages(program,offset,stage_type,follow=True):
    # Retail mission factory entries construct the stage array before handing
    # the closure to the director. Match complete, ordered array writes only.
    def op(n):return struct.pack("<H",n*0x843d&65535)
    def integer(code,at):
        n=struct.unpack_from("<H",code,at)[0]*0x3315&65535
        if 0x21<=n<=0x2b:return n-0x21,at+2
        if n==0x2d:return (code[at+2]^0x85)*0x6d&255,at+3
        return -1,at
    start=(u32(program,0xe8)&0xfffffff)+offset
    code=program[start:start+2048]
    if len(code)<24:return []
    if follow and code[:2]==op(0x83) and code[3:5]==op(2):
        call=code[5:7]
        if call in (op(0x85),op(0x86)):
            n=5 if call==op(0x85) else 3
            operands=bytes(((v^(0x85^(j*17)))*0x6d)&255 for j,v in enumerate(code[7:7+n]))
            if operands[0]==0:
                return registered_stages(program,int.from_bytes(operands[1:],"little"),stage_type,False)
    array=code.find(op(0x17b),2,22)
    if array<0:return []
    type_id=int.from_bytes(bytes(((v^(0x85^(j*17)))*0x6d)&255 for j,v in enumerate(code[array+2:array+6])),"little")
    if type_id!=stage_type:return []
    counts=[integer(code,i)[0] for i in range(array) if integer(code,i)[1]==array]
    if len(counts)!=1 or not 1<=counts[0]<=64:return []
    result=[]
    at=array+6
    for i in range(counts[0]):
        if code[at:at+2]!=op(0x35):return []
        index,at=integer(code,at+2)
        if index!=i or code[at:at+2]!=op(0x2e):return []
        num=int.from_bytes(bytes(((v^(0x85^(j*17)))*0x6d)&255 for j,v in enumerate(code[at+2:at+6])),"little")
        at+=6
        if code[at:at+2]!=op(0x170) or code[at+4:at+6]!=op(0x73) or code[at+7:at+9]!=op(0x186):return []
        at+=9;result.append(num)
    return result


def build(root):
    maps=root/"malibu-scheduler"
    cat=Pso(next((maps/"toc_files").glob("*3e23df000/000001000.pso")))
    rows={};shapes=defaultdict(list)
    for directory in ("story-volumes","volumes"):
        for line in (maps/directory/"gameshapes/nodes.jsonl").open(encoding="utf8"):
            node=json.loads(line)["node"]
            if "bbox" in node:shapes[node["name_hash"]].append(node["bbox"])
    for kind,start,size in cat.blocks:
        if kind!=0x199c43cd:continue
        for at in range(start,start+size,224):
            raw=cat.data
            guid=raw[at:at+16]
            fields=struct.unpack_from("<4I",raw,at+16)
            pos=struct.unpack_from("<fff",raw,at+48)
            hours=(-1,-1);volumes=[];derived=False
            if cat.short(at+136):
                _,rules=cat.ref(at+128)
                for i in range(cat.short(at+136)):
                    rule,r=cat.ref(rules+8*i)
                    if rule==0x9e68a6c0:hours=struct.unpack_from("<ii",raw,r+16)
                    if rule==0xa3f831d8:volumes.extend(shapes[u32(raw,r+16)])
            candidates={tuple((a+b)/2 for a,b in zip(*box)) for box in volumes}
            if not any(pos) and len(candidates)==1:pos=candidates.pop();derived=True
            if guid in rows:raise ValueError("Duplicate content GUID")
            rows[guid]=(*fields,pos,hours,derived)
    layout=next((root/"assets/toc_files").glob("*4a37000/000001000.bin")).read_bytes()
    paths={int(p.stem,16):p for p in (root/"all-programs").glob("*.rsc")}
    exports={pg:read_exports(p.read_bytes()) for pg,p in paths.items()}
    pairs=program_pairs(layout,rows,exports)
    # The trainer already resolved some sparse/padded tables by matching the
    # program name against game exports. Preserve these exact GUID bindings.
    for file in ("story_nodes.inc","discoveries.h"):
        source=(Path(__file__).resolve().parents[1]/file).read_text(encoding="utf8")
        for match in re.finditer(r"\{0x([\dA-F]+),0x([\dA-F]+),0x([\dA-F]+),0x([\dA-F]+)ull,0x([\dA-F]+)ull",source):
            key,pg,entry,lo,hi=(int(s,16) for s in match.groups())
            guid=struct.pack("<QQ",lo,hi)
            if rows[guid][0]!=key or entry not in exports[pg] or pairs.get(guid,(pg,entry))!=(pg,entry):
                raise ValueError("Conflicting original event binding")
            pairs[guid]=pg,entry
    # Resolve the VM's imported type index for the actual mission stage ID.
    stage_program=0x48391B87
    lib=paths[stage_program].read_bytes()
    type_table=u32(lib,0x30)&0xfffffff
    stage_local,=[i for i in range(u32(lib,0x28))
                  if struct.unpack_from("<Q",lib,type_table+136*i+16)[0]==0xFB9ED3D410EDB0D9]
    stages={}
    for pg,group in groupby(sorted(set(pairs.values())),key=lambda x:x[0]):
        data=paths[pg].read_bytes()
        stage_type=stage_local if pg==stage_program else None
        for i in range(1,u32(data,0x140)):
            at=(u32(data,0x148)&0xfffffff)+24*i
            if u32(data,at+8)==stage_program:stage_type=u32(data,at+16)+stage_local
        for _,entry in group:
            stages[pg,entry]=registered_stages(data,exports[pg][entry],stage_type)
    graph=successors(Pso(next((maps/"toc_files").glob("*3bfaa3000/000202000.pso"))),rows)
    wanted={k for row in rows.values() for k in row[:4]}|set(paths)|{s for values in stages.values() for s in values}
    wanted.update(port for routes in graph.values() for _,_,port in routes)
    names={}
    for spelling in ("InteractiveEvent","SwitchOpportunity","Discoverable","Secret","Puzzle","SpawnScene",
                     "ContactInteraction","CharacterInteraction","PartnerConversation","AmbientConversation"):
        name_hash=joaat(spelling)
        if name_hash in wanted:names[name_hash]=spelling
    for path in sorted((root/"names/data/community").glob("*.tsv")):
        with path.open(encoding="utf8") as stream:
            next(stream)
            for line in stream:
                h,words,*_=line.rstrip().split("\t")
                number=int(h,16)
                if number in wanted:
                    for word in words.split(" | "):
                        if word.isascii() and joaat(word)==number:
                            names[number]=word;break
    gids=sorted(rows)
    indices={g:i for i,g in enumerate(gids)}
    quote=lambda s:json.dumps(s,ensure_ascii=False)
    stage_rows=[];event_rows=[];edges=[]
    for g in gids:
        key,name,family,kind,pos,hours,derived=rows[g]
        pg,entry=pairs.get(g,(0,0));lo,hi=struct.unpack("<QQ",g)
        label=names.get(key) or names.get(name) or names.get(pg) or f"{key:08X}"
        stages_here=stages.get((pg,entry),[])
        s=len(stage_rows);e=len(edges)
        for n in stages_here:stage_rows.append(f'    {{0x{n:08X},{quote(names.get(n,f"{n:08X}"))}}},')
        for dest,junction,port in sorted(graph.get(g,())):
            edges.append(f'    {{{indices[dest]},0x{junction:08X},0x{port:08X},{quote(names.get(port,f"{port:08X}"))}}},')
        xyz=",".join(f"{v:.9f}f" for v in pos)
        event_rows.append(f'    {{{{0x{key:08X},0x{pg:08X},0x{entry:08X},0x{lo:016X}ull,0x{hi:016X}ull,{xyz},'
                          f'{quote(label)},{hours[0]},{hours[1]},{str(derived).lower()}}},0x{kind:08X},0x{family:08X},'
                          f'{quote(names.get(kind,f"{kind:08X}"))},{quote(names.get(family,f"{family:08X}"))},'
                          f'{s},{len(stages_here)},{e},{len(edges)-e}}},')
    chunks=["// Generated by tools/event_catalog.py from story000.\n","inline constexpr EventStage catalogStages[]{",
            *stage_rows,"};","inline constexpr EventEdge catalogEdges[]{",*edges,"};",
            "inline constexpr CatalogEvent catalogEvents[]{",*event_rows,"};"]
    return "\n".join(chunks)+"\n"


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("research",type=Path);parser.add_argument("--check",action="store_true")
    args=parser.parse_args()
    path=Path(__file__).resolve().parents[1]/"event_catalog.inc"
    data=build(args.research)
    if args.check:
        if path.read_text(encoding="utf8")!=data:raise SystemExit("Event catalogue differs from retail")
    else:path.write_text(data,encoding="utf8")
