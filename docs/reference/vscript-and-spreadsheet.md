# VScript & Spreadsheet Formula Reference

Reference for Volos-compatible **VScript** (`.vs`) programs and **Spreadsheet** (`.sh`) formulas.

For concepts, see [On-Device Programming](../learn/index.md#on-device-programming-vscript-micropython-and-native-c) and [Built-in Apps](./apps-and-shortcuts.md).

---

## VScript (`.vs`) Language

**VScript** files live in `/Apps/` in the [Storage Root](../learn/index.md#storage-root-and-settings) and execute inside a sandboxed cooperative bytecode VM in QMI PSRAM.

### Keywords & Control Flow
`app`, `window`, `var`, `print`, `if`, `elif`, `else`, `end`, `while`, `for` ... `to` ... `step`, `func`, `return`, `break`, `continue`, `wait`, `on`, `and`, `or`, `not`, `clear`, `quit`, `true`, `false`, `pi`.

### Widgets & Properties
- **Widgets:** `label`, `button`, `box`, `canvas`
- **Properties:** `text`, `x`, `y`, `w`, `h`, `visible`, `color`, `bg`
- **Event Handlers:** `on click <widget>`, `on timer <ms>`, `on mousedown`, `on mouseup`, `on mousemove`

### Built-in Functions

| Group | Functions (args) |
| :--- | :--- |
| **Math** | `int(x)`, `round(x)`, `floor(x)`, `abs(x)`, `sqrt(x)`, `pow(a, b)`, `sin(x)`, `cos(x)`, `min(a, b)`, `max(a, b)`, `rnd(lo, hi)`, `random()` |
| **Strings** | `str(x)`, `num(s)`, `len(s)`, `upper(s)`, `lower(s)`, `mid(s, start[, count])` (1-based), `find(haystack, needle)`, `chr(n)`, `asc(s)` |
| **System & Input** | `time()`, `rgb(r, g, b)`, `mousex([canvas])`, `mousey([canvas])`, `mousedown()` |
| **Canvas 2D** | `cls(c[, color])`, `pixel(c, x, y[, color])`, `line(c, x0, y0, x1, y1[, color[, w]])`, `rect(c, x, y, w, h[, color])`, `fillrect(c, x, y, w, h[, color])`, `circle(c, cx, cy, r[, color])`, `fillcircle(c, cx, cy, r[, color])`, `drawtext(c, x, y, s[, color[, scale]])`, `getpixel(c, x, y)` |

---

## Spreadsheet (`.sh`) Formulas

**Spreadsheet** saves and loads `.sh` files in `/Sheets/` on the **Storage Root**. Enter plain numbers, text, or formulas starting with `=`.

### Operators & Cell References
- Arithmetic: `+`, `-`, `*`, `/`, parentheses `(...)`, unary `-`
- Cell references: `A1`..`H16` (case-insensitive)
- Ranges: `A1:A10`, `B2:D6`

### Built-in Range Functions

| Function | Example | Result |
| :--- | :--- | :--- |
| `SUM(...)` | `=SUM(B2:B6)` | Sum of numeric cells and arguments |
| `AVG(...)` / `AVERAGE(...)` | `=AVG(B2:B6)` | Arithmetic mean of numeric cells |
| `MIN(...)` | `=MIN(B2:B6)` | Minimum numeric value |
| `MAX(...)` | `=MAX(B2:B6)` | Maximum numeric value |
| `COUNT(...)` | `=COUNT(B2:B6)` | Count of numeric cells |

### Error Values
- `#DIV/0!` — Division by zero
- `#CYCLE!` — Circular reference between cells
- `#REF!` — Out-of-bounds cell reference
- `#ERR!` — Formula syntax error or unknown function name
