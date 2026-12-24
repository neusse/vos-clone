#!/usr/bin/env python3
"""Automated documentation checks (links, anchors, bidirectional export coverage, C examples)."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
ERRORS: list[str] = []


def gh_slug(heading: str) -> str:
    """GitHub Flavored Markdown heading anchor slug."""
    text = re.sub(r"`([^`]*)`", r"\1", heading)
    text = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)
    text = text.strip().lower()
    out = []
    for ch in text:
        if ch.isalnum() or ch in ("_", "-", " "):
            out.append("-" if ch == " " else ch)
    return "".join(out)


def extract_anchors(md_path: Path) -> set[str]:
    anchors: set[str] = set()
    seen: dict[str, int] = {}
    in_code = False
    for line in md_path.read_text(encoding="utf-8").splitlines():
        if line.strip().startswith("```"):
            in_code = not in_code
            continue
        if in_code:
            continue
        m = re.match(r"^(#{1,6})\s+(.+?)\s*$", line)
        if m:
            base = gh_slug(m.group(2))
            idx = seen.get(base, 0)
            seen[base] = idx + 1
            anchors.add(base if idx == 0 else f"{base}-{idx}")
    return anchors


def check_links() -> None:
    md_files = [ROOT / "README.md", ROOT / "GLOSSARY.md"] + sorted((ROOT / "docs").rglob("*.md"))
    anchor_cache = {p.resolve(): extract_anchors(p) for p in md_files if p.exists()}

    link_re = re.compile(r"(?:!?\[[^\]]*\]\(([^)]+)\)|href=\"([^\"]+)\"|src=\"([^\"]+)\")")
    checked = 0
    for md in md_files:
        if not md.exists():
            continue
        in_code = False
        for lineno, line in enumerate(md.read_text(encoding="utf-8").splitlines(), 1):
            if line.strip().startswith("```"):
                in_code = not in_code
                continue
            if in_code:
                continue
            for m in link_re.finditer(line):
                raw = m.group(1) or m.group(2) or m.group(3)
                if not raw or raw.startswith(("http://", "https://", "mailto:")):
                    continue
                checked += 1
                if "#" in raw:
                    path_part, frag = raw.split("#", 1)
                else:
                    path_part, frag = raw, ""
                target = md.resolve() if not path_part else (md.parent / path_part).resolve()
                if not target.exists():
                    ERRORS.append(f"{md.relative_to(ROOT)}:{lineno}: broken link target '{raw}'")
                    continue
                if frag and target.suffix == ".md":
                    anchors = anchor_cache.setdefault(target, extract_anchors(target))
                    if frag not in anchors:
                        ERRORS.append(
                            f"{md.relative_to(ROOT)}:{lineno}: broken anchor '#{frag}' in '{target.relative_to(ROOT)}'"
                        )
    print(f"  Links checked: {checked}")


def check_python_vos_coverage() -> None:
    src = (ROOT / "src" / "python" / "modvos.c").read_text(encoding="utf-8")
    exports = set(re.findall(r"MP_QSTR_([a-z0-9_]+)\)\s*,\s*MP_ROM_PTR", src))
    doc_path = ROOT / "docs" / "reference" / "python-vos-module.md"
    doc = doc_path.read_text(encoding="utf-8")
    entries = set(re.findall(r"^###\s+`vos\.([a-z0-9_]+)`\s*$", doc, re.M))

    for name in sorted(exports - entries):
        ERRORS.append(f"python-vos-module.md: missing Reference entry for 'vos.{name}'")
    for name in sorted(entries - exports):
        ERRORS.append(f"python-vos-module.md: stale Reference entry 'vos.{name}' (not in modvos.c)")

    # Every entry must link to Learn
    sections = re.split(r"^###\s+`vos\.[a-z0-9_]+`\s*$", doc, flags=re.M)[1:]
    for name, body in zip(re.findall(r"^###\s+`(vos\.[a-z0-9_]+)`\s*$", doc, re.M), sections):
        if "../learn/index.md#" not in body:
            ERRORS.append(f"python-vos-module.md: entry '{name}' missing link to Learn")
    print(f"  Python vos.* coverage: {len(entries)}/{len(exports)}")


def check_c_vos_coverage() -> None:
    src = (ROOT / "src" / "cc" / "vos_cc_extrns.h").read_text(encoding="utf-8")
    exports = set(re.findall(r'^\s*\{"(vos_[a-z0-9_]+)"', src, re.M))
    doc_path = ROOT / "docs" / "reference" / "c-api-and-ui.md"
    doc = doc_path.read_text(encoding="utf-8")
    entries = set(re.findall(r"^###\s+`(vos_[a-z0-9_]+)`\s*$", doc, re.M))

    for name in sorted(exports - entries):
        ERRORS.append(f"c-api-and-ui.md: missing Reference entry for '{name}'")
    for name in sorted(entries - exports):
        ERRORS.append(f"c-api-and-ui.md: stale Reference entry '{name}' (not in vos_cc_extrns.h)")

    sections = re.split(r"^###\s+`vos_[a-z0-9_]+`\s*$", doc, flags=re.M)[1:]
    for name, body in zip(re.findall(r"^###\s+`(vos_[a-z0-9_]+)`\s*$", doc, re.M), sections):
        if "../learn/index.md#" not in body:
            ERRORS.append(f"c-api-and-ui.md: entry '{name}' missing link to Learn")
    print(f"  C vos_* coverage: {len(entries)}/{len(exports)}")


def check_config_coverage() -> None:
    src = (ROOT / "src" / "core" / "vos_config.c").read_text(encoding="utf-8")
    keys = set(re.findall(r'strcmp\(key,\s*"([a-z0-9_]+)"\)\s*==\s*0', src))
    doc_path = ROOT / "docs" / "reference" / "terminal-and-config.md"
    doc = doc_path.read_text(encoding="utf-8")
    entries = set(re.findall(r"^###\s+`([a-z0-9_]+)`\s*$", doc, re.M))

    for k in sorted(keys - entries):
        ERRORS.append(f"terminal-and-config.md: missing config.ini entry for '{k}'")
    for k in sorted(entries - keys):
        ERRORS.append(f"terminal-and-config.md: stale config.ini entry '{k}'")
    print(f"  config.ini coverage: {len(entries)}/{len(keys)}")


def check_c_examples() -> None:
    guide = (ROOT / "docs" / "guides" / "native-c-gui-apps.md").read_text(encoding="utf-8")
    blocks = re.findall(r"```c\n(.*?)```", guide, re.S)
    prelude = """
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define VOS_BLACK 0
#define VOS_WHITE 0xFFFF
#define VOS_YELLOW 0xFFE0
#define VOS_CYAN 0x07FF
int vos_millis(void); void vos_sleep(int); void vos_beep(int,int);
int vos_battery(void); int vos_wifi_ok(void); int vos_rand(void);
int vos_read_file(const char*,char*,int); int vos_write_file(const char*,const char*,int);
int vos_screenshot(void);
int vos_ui_open(const char*,int,int); void vos_ui_close(void);
int vos_ui_running(void); void vos_ui_present(void);
int vos_win_w(void); int vos_win_h(void); int vos_rgb(int,int,int);
void vos_clear(int); void vos_pixel(int,int,int);
void vos_line(int,int,int,int,int); void vos_rect(int,int,int,int,int);
void vos_fill_rect(int,int,int,int,int); void vos_circle(int,int,int,int);
void vos_fill_circle(int,int,int,int); void vos_text(int,int,const char*,int);
void vos_panel(int,int,int,int,int); int vos_button(int,int,int,int,const char*);
int vos_mouse_x(void); int vos_mouse_y(void); int vos_mouse_down(void);
int vos_mouse_clicked(void); int vos_key(void);
"""
    checked = 0
    for idx, code in enumerate(blocks, 1):
        if "int main(" not in code:
            continue
        cleaned = re.sub(r"^\s*#include\s*[<\"']vos\.h[>\"'].*$", "", code, flags=re.M)
        with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as tf:
            tf.write(prelude + "\n" + cleaned)
            tmp_path = Path(tf.name)
        try:
            res = subprocess.run(
                ["gcc", "-fsyntax-only", "-Wall", "-Wextra", str(tmp_path)],
                capture_output=True, text=True
            )
            if res.returncode != 0:
                ERRORS.append(f"native-c-gui-apps.md C example #{idx} failed gcc check:\n{res.stderr}")
            checked += 1
        finally:
            tmp_path.unlink(missing_ok=True)
    print(f"  C guide examples compiled cleanly: {checked}")


def main() -> int:
    print("Running V OS documentation checks...")
    check_links()
    check_python_vos_coverage()
    check_c_vos_coverage()
    check_config_coverage()
    check_c_examples()
    if ERRORS:
        print("\nDOCS CHECK FAILED:")
        for e in ERRORS:
            print("  FAIL:", e)
        return 1
    print("\nDOCS CHECK PASSED (0 errors)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
