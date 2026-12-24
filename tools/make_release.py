#!/usr/bin/env python3
"""Package release assets (vos_picocalc.uf2, vos-sd-starter.zip, SHA256SUMS.txt)."""
from pathlib import Path
import hashlib
import shutil
import sys
import zipfile

ROOT = Path(__file__).resolve().parent.parent
UF2_SRC = ROOT / "build-picocalc" / "vos_picocalc.uf2"

SD_FILES = {
    "C/hello.c": """#include <stdio.h>
#include <math.h>
#include <vos.h>

int main() {
    int i;
    printf("Hello from Native C on V OS!\\n");
    printf("Battery: %d%% | Wi-Fi: %s\\n",
           vos_battery(), vos_wifi_ok() ? "ON" : "OFF");
    for (i = 1; i <= 5; i++) {
        float r = sqrtf((float)i);
        printf("  sqrt(%d) = %.3f\\n", i, r);
    }
    vos_beep(1046, 40);
    return 0;
}
""",
    "C/ui_demo.c": """#include <stdio.h>
#include <vos.h>

int main() {
    int x = 60, y = 40, vx = 3, vy = 2;
    int count = 0;
    char buf[32];
    vos_ui_open("C UI Demo", 220, 168);
    while (vos_ui_running()) {
        int w = vos_win_w();
        int h = vos_win_h();
        vos_clear(vos_rgb(16, 28, 44));
        vos_panel(6, 6, w - 12, h - 42, 1);
        x = x + vx; y = y + vy;
        if (x < 16 || x > w - 16) { vx = -vx; vos_beep(660, 10); }
        if (y < 16 || y > h - 46) { vy = -vy; vos_beep(520, 10); }
        vos_fill_circle(x, y, 8, VOS_CYAN);
        vos_circle(x, y, 8, VOS_WHITE);
        sprintf(buf, "Clicks: %d", count);
        vos_text(12, 12, buf, VOS_YELLOW);
        if (vos_button(6, h - 30, 62, 24, "+1")) {
            count++;
            vos_beep(880, 18);
        }
        if (vos_button(74, h - 30, 62, 24, "Beep")) {
            vos_beep(1320, 35);
        }
        if (vos_button(142, h - 30, 62, 24, "Reset")) {
            count = 0;
            vos_beep(440, 20);
        }
        vos_ui_present();
        vos_sleep(16);
    }
    vos_ui_close();
    return count;
}
""",
    "Python/hello.py": """import math, vos
print("Hello from MicroPython 1.24 on V OS!")
print("Battery:", vos.battery())
print("Time   :", vos.time())
print("Wi-Fi  :", vos.wifi())
for i in range(1, 6):
    print(i, "sq =", i * i, "sqrt =", round(math.sqrt(i), 3))
vos.beep(880, 40)
""",
    "Apps/counter.vs": """app "Counter"
window 200 130
var n = 0
label lbl "Count: 0" 20 20
button btn_inc "+1" 20 55 70 26
button btn_rst "Reset" 102 55 70 26

on click btn_inc
    n = n + 1
    lbl.text = "Count: " + str(n)
end

on click btn_rst
    n = 0
    lbl.text = "Count: 0"
end
""",
    "README_SD.txt": """V OS Clone — MicroSD Starter Pack
=================================
Copy these folders to the root of a FAT32 MicroSD card:
  /C/       - Native C examples (run in Terminal: cc hello.c, cc ui_demo.c)
  /Python/  - MicroPython 1.24 scripts (run in Terminal: run hello.py)
  /Apps/    - VScript .vs apps (click in Files or open in VScript)

V OS also creates /Images, /Notes, /Sheets, /Draw, /Music, /Python/lib,
and /System automatically on first boot.

Full documentation: https://github.com/neusse/vos-clone/blob/main/docs/README.md
""",
}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: make_release.py <out_dir>")
        return 1
    if not UF2_SRC.exists():
        print(f"Missing firmware UF2: {UF2_SRC}. Run ./build_picocalc.sh first.")
        return 1

    out_dir = Path(sys.argv[1]).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    uf2_dst = out_dir / "vos_picocalc.uf2"
    shutil.copy2(UF2_SRC, uf2_dst)

    zip_dst = out_dir / "vos-sd-starter.zip"
    with zipfile.ZipFile(zip_dst, "w", zipfile.ZIP_DEFLATED) as zf:
        for rel, content in sorted(SD_FILES.items()):
            zf.writestr(rel, content)

    sums = out_dir / "SHA256SUMS.txt"
    lines = [
        f"{sha256_file(uf2_dst)}  {uf2_dst.name}",
        f"{sha256_file(zip_dst)}  {zip_dst.name}",
    ]
    sums.write_text("\n".join(lines) + "\n", encoding="utf-8")

    for p in (uf2_dst, zip_dst, sums):
        print(f"  {p.name:22s} {p.stat().st_size:>10d} bytes")
    print("\n" + sums.read_text(encoding="utf-8").strip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
