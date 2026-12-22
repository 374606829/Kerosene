"""Extract the trainer's enumerated labels from the original pause-menu script."""
import argparse
import json
from pathlib import Path
import re
from tempfile import TemporaryDirectory

from story_catalog import decompile_source, joaat


def generate(root):
    with TemporaryDirectory(dir=root.parent) as work:
        path = Path(work) / "menu.cs"
        game = joaat("gamemodes")
        profile = decompile_source(root, game, path, 0x079F06).split("Cell func_079F06", 1)[1]
        physique = decompile_source(root, game, path, 0x012CD6).split("Cell func_012CD6", 1)[1]
        fitness = decompile_source(root, game, path, 0x01114C).split("Cell func_01114C", 1)[1]
    ratings = profile.split("switch (stack_", 1)[1]
    quote = r"case (\d+):[^:]+?\(p1 == 0x257E5BAC\s*\? (0x[0-9A-F]+)\s*: (0x[0-9A-F]+)"
    grades = [(int(level), 0, int(j, 16), int(l, 16)) for level, j, l in re.findall(quote, ratings)]
    if not grades:
        raise ValueError("No default rating branches in the stock pause menu")
    conditions = re.findall(quote + r"\), [^>]+>\((0x[0-9A-F]+)\)", profile.split("switch (p2)")[0])
    if not conditions:
        raise ValueError("No overriding rating branches in the stock pause menu")
    bodies = [(int(index), int(first, 16), int(second, 16)) for index, first, second in re.findall(
        r"case (\d+):\s*if \(p2 == 0\)\s*\{\s*return (0x[0-9A-F]+);\s*\}\s*return (0x[0-9A-F]+);", physique)]
    if len(bodies) != len(re.findall(r"case \d+:", physique)) or not bodies:
        raise ValueError("Unexpected physique name layout in the stock pause menu")
    fat_block = fitness.split("switch (local_1)", 1)[1].split("default:", 1)[0]
    fat = [(int(i),int(h,16)) for i,h in re.findall(r"case (\d+):\s*local_6 = (0x[0-9A-F]+);", fat_block)]
    if not fat or len(fat)!=len(re.findall(r"case \d+:", fat_block)):
        raise ValueError("Unexpected fat rating names in the stock pause menu")
    hashes = {first for _, _, first, _ in grades} | {second for _, _, _, second in grades}
    hashes |= {int(value,16) for _, a,b,_ in conditions for value in (a,b)}
    hashes |= {value for _, first, second in bodies for value in (first, second)}
    hashes |= {key for _,key in fat}
    labels = {}
    with (root / "zh-CN.tsv").open(encoding="utf-8-sig") as text:
        for line in text:
            _, _, _, key, _, group, label, *_ = line.rstrip("\r\n").split("\t")
            if group == "ui" and re.fullmatch(r"[0-9a-fA-F]{8}", key) and int(key,16) in hashes:
                labels[int(key,16)] = label
    if hashes - labels.keys():
        raise ValueError(f"Missing source localization: {sorted(hashes - labels.keys())}")
    literal = lambda value: json.dumps(labels[value], ensure_ascii=False)
    conditions_list = []
    for condition,j,l,icon in conditions:
        j,l = int(j,16),int(l,16)
        # The two crack icons are the warning variants of the same stock base rating.
        same = [level for level,_,a,b in grades if (a,b)==(j,l)]
        conditions_list.append((same[0] if same else 0, int(condition), j,l,int(icon,16)))
    lines = ["// Generated from retail gamemodes pause-menu functions and the original zh-CN text table.",
             "inline constexpr Rating ratings[]{"]
    for level, condition, j,l in sorted(grades, reverse=True):
        lines.append(f"    {{{level},{condition},0,{{{literal(j)},{literal(l)}}}}},")
    for level, condition, j,l,icon in conditions_list:
        lines.append(f"    {{{level},{condition},0x{icon:08X},{{{literal(j)},{literal(l)}}}}},")
    lines += ["};", "inline constexpr PresetLabel physiqueLabels[]{"]
    for preset, j,l in sorted(bodies):
        # Both title variants use the same localized body type in this locale.
        if labels[j] != labels[l]:
            raise ValueError(f"Expected common physique label for {preset}")
        lines.append(f"    {{{preset},{literal(j)}}},")
    lines += ["};", "inline constexpr PresetLabel fatLabels[]{"]
    for level,key in fat:
        lines.append(f"    {{{level},{literal(key)}}},")
    return "\n".join(lines+["};", ""])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("research", type=Path)
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[1] / "character_catalog.inc")
    args = parser.parse_args()
    args.output.write_text(generate(args.research.resolve()), encoding="utf-8")
