"""Generate the two F5-specific translation units from the pinned Kerosene tree."""
from pathlib import Path
import subprocess
import sys

REVISION = "0d799f49cad295bd611cc6bdcd93ab3e604b825d"

def adapt(source, target, name, edits):
    text = (source / "src" / name).read_text(encoding="utf-8")
    for old, new in edits:
        if text.count(old) != 1:
            raise ValueError(f"{name}: expected one occurrence of {old!r}")
        text = text.replace(old, new)
    path = target / name
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8")

def prepare(source, target):
    if subprocess.check_output(["git", "-C", source, "rev-parse", "HEAD"], text=True).strip() != REVISION:
        raise ValueError(f"Expected Kerosene v0.14.2-alpha at {REVISION}")
    target.mkdir(parents=True, exist_ok=True)
    adapt(source, target, "ui.cpp", [
        ('#include "kerosene.h"', '#include "kerosene.h"\n#include "f5_client.h"'),
        ('bool reservedKey(int vk, std::string* who) {', '''bool reservedKey(int vk, std::string* who) {
    if ((vk >= VK_F4 && vk <= VK_F10) || vk == VK_F12 || vk == VK_NUMPAD9 || vk == VK_NUMPAD3 || vk == VK_ADD) {
        if (who) *who = "Native Trainer";
        return true;
    }'''),
        ('int hotkey(Hotkey h) {','int hotkey(Hotkey h) {\n    if (h == Hotkey::Menu) return VK_F5;'),
        ('const bool kb = !textInputActive();', 'const bool kb = g_open && !g_down[VK_MENU] && !textInputActive();'),
        ('mk > 0 && mk < 256 && g_pressedNow[mk]', 'mk > 0 && mk < 256 && !g_down[VK_MENU] && g_pressedNow[mk]'),
        ('void pop() {', '''void pop() {
    if (g_open && g_nav.size() == 1) f5client::returnToNative = true;'''),
        ('    typingGuard(g_text.active);', '''    // Consume a request after navigation, so Enter cannot activate the first row.
    if (f5client::poll(g_open, settings.cleanMode) && !g_open) {
        textInputStop();
        g_nav.clear();
        open();
        g_btnSwallow[B_SELECT] = true;
        f5client::poll(true, settings.cleanMode);
    }
    typingGuard(g_text.active);'''),
        ('if (g_look.site) {\n            const char* site = "kerosene.gg";',
         '{\n            const char* site = "交流群：1127853060";'),
        ('text("kerosene", sx, sy, sz, 0xFFFFFFFF, 0);', 'text(site, sx, sy, sz, 0xFFFFFFFF, 0);'),
        ('bool hotkeyPressed(Hotkey h) {','bool hotkeyPressed(Hotkey h) {\n    if (f5client::nativeOpen) return false;'),
    ])
    adapt(source, target, "settings.cpp", [
        ('ini.get("language", "en-US")', 'ini.get("language", "zh-CN")'),
        ('        for (const auto& [h, what] : kOrder) {', '''        for (const auto& [h, what] : kOrder) {
            if (h == H::Menu) {
                m.info(ui::hotkeyLabel(h), "从 Native Trainer 首页进入", [] { return std::string("F5"); });
                continue;
            }'''),
    ])

if __name__ == "__main__":
    prepare(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
