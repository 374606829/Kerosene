"""Resolve the F5-only vehicle scene gates from the retail VM listing."""
from pathlib import Path
import argparse
import re
import struct
import subprocess
from story_catalog import joaat, u32


class Program:
    def __init__(self, root, name):
        self.hash = name if isinstance(name, int) else joaat(name)
        self.cli = root / "openrage-0.2.0-windows-x64/openrage-cli.exe"
        self.path = root / f"all-programs/{self.hash:08x}.rsc"
        body = self.path.read_bytes()
        self.sections = []
        for pointer, size in [(0xe8, 0xf8), (0xf0, 0xfc)]:
            start = u32(body, pointer) & 0xfffffff
            self.sections.append(body[start:start + u32(body, size)])
        self.rows = []

    def listing(self, entry):
        out = subprocess.check_output([self.cli, "script", "compiled", self.path,
                                       "--disasm-function", hex(entry)], encoding="utf-8")
        return self.parse_rows(out)

    @staticmethod
    def parse_rows(out):
        return [(int(a, 16), op, args.strip()) for a, op, args in
                re.findall(r"^  ([0-9A-F]+)  [0-9A-F]+  (\w+)([^\n]*)", out, re.M)]

    def functions(self):
        out = subprocess.check_output([self.cli, "script", "compiled", self.path, "--listing"], encoding="utf-8")
        return [self.parse_rows(function) for function in re.split(r"^function 0x[0-9A-F]+:\s*\n", out, flags=re.M)[1:]]

    def edit(self, section, at, original, replacement):
        if self.sections[section][at:at+len(original)] != original or len(original) != len(replacement):
            raise ValueError(f"Retail instruction mismatch at {self.hash:08X}/{at:06X}")
        changes = [i for i,(a,b) in enumerate(zip(original,replacement)) if a != b]
        first, last = changes[0], changes[-1]
        if (at+first)//8 != (at+last)//8:
            raise ValueError("Replay change crosses an atomic word")
        def pack(data): return int.from_bytes(data, "little")
        self.rows.append(f"    {{0x{self.hash:08X},{len(self.sections[0])},{section},0x{at:X},"
                         f"{len(original)},0x{pack(original):X}ull,0x{pack(replacement):X}ull}},")

    def branch(self, listing, source, target):
        at, op, args = listing[source]
        dest = int(re.search(r"-> 0x(\w+)", args)[1], 16)
        size = 1 if op.endswith("_short") else 4
        def encoded(address):
            raw = (address - at - 2).to_bytes(size, "little", signed=True)
            return bytes((b*0x65 & 255) ^ (0x85 ^ (0x11*i & 255)) for i,b in enumerate(raw))
        word = self.sections[0][at:at+2]
        self.edit(0, at, word+encoded(dest), word+encoded(target))

    def wanted(self, listing, expected):
        calls = [i for i,(_,op,arg) in enumerate(listing) if op=="call_native" and arg.startswith("0x03E885A0 ")]
        if len(calls)!=expected: raise ValueError("Wanted-level gate count changed")
        for i in calls:
            if [row[1] for row in listing[i+1:i+4]] != ["push_0","cgt_i32","brz_short"]:
                raise ValueError("Expected wanted level > 0")
            # The same two operands now compare level > level. The VM consumes both.
            self.edit(0, listing[i+1][0], opcode(0x21), opcode(0x35))
            if expected==3:
                combat = i-4
                if listing[combat][1]!="brnz_short" or "0x03CD46A0 " not in listing[combat-1][2]:
                    raise ValueError("Missing paired combat cancellation")
                self.branch(listing, combat, int(listing[i+3][2].split("0x")[-1],16))


def opcode(number):
    return struct.pack("<H", number*0x843d & 0xffff)


def generate(root):
    back = Program(root, "hauntedfreewaybackseathaunting")
    intro = back.listing(0x7af1)
    stage = next(i for i,row in enumerate(intro) if row[1:]==("push_i32","0x941A03D3"))
    if intro[stage-1][1:] != ("load_u64_p0_o8","+0x8") or [r[1] for r in intro[3:7]] != [
            "brz_short","push_local_0","push_1","beq_i32"]:
        raise ValueError("Missing original initialized back-seat transition")
    back.branch(intro, 6, intro[stage-1][0])
    # The outer interaction controller also asks permission before each tick.
    # Preserve the real driver/vehicle check, redirect its combat/seat veto.
    eligible = back.listing(0x4a3b)
    abort, = [i for i,r in enumerate(eligible) if "func 0x00F91D" in r[2]]
    success, = [eligible[i][0] for i in range(len(eligible)-1)
                if eligible[i][1]=="push_1" and eligible[i+1][1]=="return_1"]
    at, op, args = eligible[abort-3]
    if (op,args)!=("load_u64_p0_o8","+0x8"): raise ValueError("Missing outer abort block")
    delta=success-at-2
    if not 0<delta<128: raise ValueError("Unexpected outer success branch")
    back.edit(0, at, back.sections[0][at:at+3],
              opcode(0x9d)+bytes([delta*0x65 % 256 ^ 0x85]))
    back.wanted(back.listing(0x7427), 3)

    trunk = Program(root, "hauntedfreewaytrunkhaunting")
    intro = trunk.listing(0x7e7b)
    switch, = [(a,arg) for a,op,arg in intro if op=="switch"]
    table = int(switch[1].split("0x")[-1],16)
    # Case 2 is the waiting state entered after the trunk scene was loaded.
    # Run all stock interaction-success side effects before its Method_15 call.
    at = table + 2*4
    old = trunk.sections[1][at:at+4]
    by_address = {a:op for a,op,_ in intro}
    if by_address[switch[0]+2+struct.unpack("<i",old)[0]] != "return":
        raise ValueError("Unexpected trunk waiting case")
    predicate, = [i for i,r in enumerate(intro) if "func 0x03F911" in r[2]]
    if [r[1] for r in intro[predicate+1:predicate+4]] != ["brz","load_u64_p0_o8","tee_local"]:
        raise ValueError("Missing trunk interaction success block")
    trunk.edit(1, at, old, struct.pack("<i", intro[predicate+2][0]-switch[0]-2))

    fire = Program(root, "hauntedfreewaycarfire")
    intro = fire.listing(0xe298)
    # Enter the existing transition once Method_32 is scheduled. Chapter setup
    # and the fire's timed escalation are performed by the original next stage.
    if intro[1][2]!="0x04504480 args 0 results 2" or intro[2][2]!="0x03C0A900 args 2 results 1":
        raise ValueError("Missing fire speed check")
    stage = next(i for i,r in enumerate(intro) if r[1:]==("push_i32","0x4AD600A2"))
    # Keep the comparison and both stack pops. Change only the exponent in its
    # speed ceiling and direct its taken arm to the stock transition.
    speed = intro[3][0]
    def immediate(n): return bytes((b*0x65 & 255) ^ (0x85 ^ 0x11*i) for i,b in enumerate(struct.pack("<I",n)))
    fire.edit(0, speed, opcode(0x2e)+immediate(0x40e00000), opcode(0x2e)+immediate(0x7ee00000))
    fire.branch(intro, 4, intro[stage-1][0])
    fire.wanted(fire.listing(0xf237), 1)
    return "// Generated by tools/scene_replay.py from the original vehicle programs.\n"+"\n".join(back.rows+trunk.rows+fire.rows)+"\n"


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("research", type=Path)
    args.add_argument("--check", action="store_true")
    options = args.parse_args()
    output = Path(__file__).resolve().parents[1]/"scene_replay.inc"
    result = generate(options.research)
    if options.check:
        if output.read_text(encoding="utf-8") != result: raise SystemExit("Vehicle scene bindings differ")
    else:
        output.write_text(result,encoding="utf-8")
