"""Match stock minigame controllers in the supplied retail programs."""
import re
import struct

from scene_replay import Program, opcode
from story_catalog import u32


def encoded_imm(value):
    return bytes((byte * 0x65 & 255) ^ (0x85 ^ (i * 0x11))
                 for i, byte in enumerate(struct.pack("<I", value)))


def target(row):
    return int(re.search(r"-> 0x([0-9A-F]+)", row[2])[1], 16)


def switch_rows(program, row):
    table = re.fullmatch(r"cases (\d+) table 0x([0-9A-F]+)", row[2])
    if not table:
        raise ValueError("Unexpected switch layout")
    count, start = int(table[1]), int(table[2], 16)
    for i in range(count):
        slot = start + i * 4
        original = program.sections[1][slot:slot + 4]
        yield slot, original, row[0] + 2 + struct.unpack("<i", original)[0]


def breathing(program, rows):
    # The stock dual-axis sum is one function called by four variants of
    # the breathing controller. Keep its phase-based press/release results.
    sampling = [(op, args) for _, op, args in rows[1:8]]
    if sampling != [
        ("push_0", "0"), ("push_i32", "0x26E9CD17"), ("call_native", "0x04BCA980 args 2 results 1"),
        ("push_0", "0"), ("push_i32", "0x2B314A1E"), ("call_native", "0x04BCA980 args 2 results 1"),
        ("add_f32", ""),
    ]:
        return False
    states = [i for i, row in enumerate(rows) if row[1:] == ("load_i32_p0_o8", "+0xC0")]
    if len(states) != 3:
        return False
    state = states[-1]
    case1, case2, default = rows[state + 3], rows[state + 6], rows[state + 7]
    if (case1[1], case2[1], default[1]) != ("beq_i32", "beq_i32", "jump_short"):
        raise ValueError("Unexpected breathing state branching")
    if [rows[state + i][1] for i in (2, 5)] != ["push_1", "push_2"]:
        raise ValueError("Unexpected breathing phase identifiers")
    body = {row[0]: row[1] for row in rows}
    if [body[target(row)] for row in (case1, case2, default)] != ["push_2", "push_2", "push_0"]:
        raise ValueError("Unexpected breathing input values")
    entry = rows[1][0]
    jump = opcode(0x9C) + encoded_imm((rows[state][0] - entry - 2) & 0xffffffff)
    program.edit(0, entry, program.sections[0][entry:entry + len(jump)], jump)
    program.edit(0, target(case2), opcode(0x23), opcode(0x21))
    program.branch(rows, state + 7, target(case1))
    return True


def drill(program, rows):
    # These are authored animation parameters for the running drill. Locate
    # both switch cases that read those parameters, then find the common
    # success flag read and use the original success block for each case.
    markers = {"0xC88CE1D5", "0xB50591FD", "0x2993BDA6"}
    if not markers.issubset({arg for _, op, arg in rows if op == "push_i32"}):
        return False
    candidates = []
    for i, switch in enumerate(rows):
        if switch[1] != "switch" or i < 3 or rows[i - 2][1:] != ("load_i32_o8", "+0x78"):
            continue
        cases = list(switch_rows(program, switch))
        starts = sorted({start for _, _, start in cases})
        for slot, original, start in cases:
            end = next((point for point in starts if point > start), rows[-1][0] + 1)
            body = [row for row in rows if start <= row[0] < end]
            if not markers.issubset({arg for _, op, arg in body if op == "push_i32"}):
                continue
            result = [j for j in range(1, len(body) - 1)
                      if body[j - 1][1:] == ("load_u8_o8", "+0x3E") and body[j][1] == "brz"]
            if len(result) != 1:
                raise ValueError("Expected one stock drill success predicate in each active case")
            success = body[result[0] + 1][0]
            if not {"0xAC075B93", "0x6FD76D97"}.issubset({row[2] for row in body[result[0] + 1:]}):
                raise ValueError("Drill success leaves the original cleanup path")
            candidates.append((slot, original, struct.pack("<i", success - switch[0] - 2)))
    if not candidates:
        return False
    for slot, original, replacement in candidates:
        program.edit(1, slot, original, replacement)
    return True


def controls_match(code, controls):
    return all(opcode(0x2E) + encoded_imm(control) in code for control in controls)


def discover_minigames(retail):
    controllers = (
        ("MeditationBreathing", (0x26E9CD17, 0x2B314A1E), breathing),
        ("RotaryDrill", (0xC88CE1D5, 0xB50591FD, 0x2993BDA6, 0x6FD76D97), drill),
    )
    discovered = set()
    for resource in sorted((retail / "all-programs").glob("*.rsc")):
        body = resource.read_bytes()
        code_at = u32(body, 0xE8) & 0xfffffff
        code = body[code_at:code_at + u32(body, 0xF8)]
        matches = [(family, collect) for family, controls, collect in controllers if controls_match(code, controls)]
        if not matches:
            continue
        program = Program(retail, int(resource.stem, 16))
        functions = [rows for rows in program.functions() if rows]
        for family, collect in matches:
            program.rows.clear()
            for rows in functions:
                collect(program, rows)
            if program.rows:
                discovered.add(family)
                yield program, 0, family, program.rows[:]
    absent = {family for family, _, _ in controllers} - discovered
    if absent:
        raise ValueError(f"Missing known minigame controllers: {', '.join(sorted(absent))}")
