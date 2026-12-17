# Volos VScript (`.vs`) Language Specification, Widgets, and Runtime API

> **Research Ticket:** `neusse/vos-clone#3`  
> **Scope:** Authoritative specification of Volos Projects' **VScript** language, GUI widget system, event model, canvas drawing primitives, built-in runtime API, and host integration as implemented in **V OS**.

---

## Primary Sources

All facts in this specification are derived directly from first-party Volos Projects sources fetched from `volosprojects.net`:

1. **[VScript Official Documentation](https://volosprojects.net/docs.html)** (`docs.html`) — official user-facing language guide, widget reference, function reference, error catalog, limits, examples, and cheat sheet.
2. **[VScript Browser Simulator & Reference Interpreter](https://volosprojects.net/simulator.html)** (`simulator.html`) — official web simulator containing a line-for-line JavaScript port explicitly commented as *"The language: a copy of the board's interpreter (vscript.cpp)"*, plus the board geometry table (`retro.h`, `vscript.cpp`) and Web Serial upload protocol (`upload.cpp`).
3. **[Official VScript Example Programs](https://volosprojects.net/docs.html#examples)** — [`hello.vs`](https://volosprojects.net/examples/hello.vs), [`counter.vs`](https://volosprojects.net/examples/counter.vs), [`guess.vs`](https://volosprojects.net/examples/guess.vs), [`bounce.vs`](https://volosprojects.net/examples/bounce.vs), [`shapes.vs`](https://volosprojects.net/examples/shapes.vs), [`draw.vs`](https://volosprojects.net/examples/draw.vs).
4. **[V OS Homepage](https://volosprojects.net/index.html)** (`index.html`) — OS-level integration (Apps menu, Files, Startup autostart, themes, supported ESP32-S3 boards).

Where `docs.html` prose and the `simulator.html` (`vscript.cpp`) implementation differ slightly, both are documented and flagged in [Section 11: Gaps, Discrepancies, and Porting Notes](#11-gaps-discrepancies-and-porting-notes).

---

## 1. File Format & Lexical Grammar

### 1.1 Files & Packaging
* **Extension:** `.vs` plain text files, stored on the SD card under `/Apps` (`docs.html#start`).
* **Maximum program size (board upload):** `16,384` bytes (16 KiB) enforced by the Web Serial uploader (`simulator.html`, `sendToBoard()`).
* **Filename sanitization (board upload):** Allowed characters `[A-Za-z0-9 _\-().]`, cannot start with `.`, maximum 40 characters including `.vs` (`simulator.html`, `boardName()`).
* **Character set:** Source text is ASCII/UTF-8, but on-screen V OS bitmap fonts render **ASCII only** (`docs.html#basics`).

### 1.2 Line Structure & Comments
* **One statement per line:** Newlines (`\n`) terminate statements (`K_NL`). Multiple consecutive blank lines collapse into a single `K_NL`. `\r`, spaces, and `\t` are skipped as whitespace (`simulator.html`, `lex()`).
* **No inline statement separator:** Semicolons (`;`) are illegal tokens (`"the sign ';' means nothing here"`).
* **Comments:** `#` starts a comment running to the end of the line (`docs.html#basics`).

### 1.3 Identifiers & Keywords
* **Identifiers:** Case-sensitive, matching `[A-Za-z_][A-Za-z0-9_]*` (`simulator.html`, `lex()`). *(Note: `docs.html#vars` states names start with a letter, while the reference lexer also permits leading `_`.)*
* **Maximum identifier length:** **23 characters** (`NAME_MAX = 24`, matching a 24-byte NUL-terminated C buffer in `vscript.cpp`). Longer names fail at parse time (`"the name is too long (23 letters at most)"`).
* **Reserved keywords (30 total)** — cannot be used as variable, widget, or function names (`simulator.html`, `KEYWORDS`):
  ```text
  app     window  var     print   if      elif    else    end     while   for
  to      step    func    return  break   continue wait   on      and     or
  not     label   button  box     canvas  clear   quit    true    false   pi
  ```
* **Contextual keywords** (matched by text in specific grammar positions, NOT in `KEYWORDS`):
  * Event clauses: `click`, `timer`, `mouse`, `down`, `up`, `move`
  * Widget clauses: `at`, `size`, `text`, `color`, `bg`
  * Property names (after `.`): `text`, `x`, `y`, `w`, `h`, `visible`, `color`, `bg`

### 1.4 Literals
| Kind | Lexical Form | Notes |
| --- | --- | --- |
| **Decimal number** | `(?:\d+\.?\d*\|\.\d+)(?:[eE][+-]?\d+)?` | Stored internally as IEEE-754 `double` (`docs.html#basics`, `simulator.html`, `lex()`). Leading dot (`.5`) and scientific notation (`1e-3`) are accepted. A digit sequence immediately followed by `[A-Za-z_]` is a lex error (`"bad number"`). |
| **Hex number** | `0[xX][0-9a-fA-F]*` | Parsed as unsigned base-16 integer into `double` (e.g., `0xFF8800`). Handy for 24-bit RGB colors (`docs.html#basics`). |
| **String (Text)** | `"..."` | Single-line only; unclosed string before `\n` or EOF is an error (`'a text without its closing "'`). Escape sequences: `\n` (newline), `\t` (tab, implemented in `lex()`), and `\X` → literal `X` (e.g., `\"`, `\\`) (`docs.html#basics`, `simulator.html`). |
| **Boolean / Constant literals** | `true`, `false`, `pi` | Parsed directly into numeric literal AST nodes: `true` → `1`, `false` → `0`, `pi` → `3.141592653589793` (`simulator.html`, `primary()`). |

**Number-to-string formatting (`fmtNum` / `fmtG`):** Whole numbers with `|x| < 1e15` print as integers without `.0` (with `-0` normalized to `0`); non-integers or larger magnitudes format equivalently to C `printf("%.10g")` (`simulator.html`, `fmtNum()`).

### 1.5 Operators & Punctuation Tokens
* **Two-character operators:** `==`, `!=`, `<=`, `>=`, `<>`
* **Single-character operators/punctuation:** `+`, `-`, `*`, `/`, `%`, `(`, `)`, `,`, `.`, `=`, `<`, `>`, `[`, `]`, `:`
* *(Note: `[`, `]`, and `:` are tokenized as `K_OP` in `lex()`—likely reserved for planned lists—but are not accepted in any current grammar production.)*

---

## 2. Type System, Variables, and Scoping

### 2.1 Value Types
VScript is **dynamically typed** with **three** runtime value kinds (`docs.html#basics`, `docs.html#vars`, `simulator.html`):

1. **Number** (`double`): covers integers, floats, booleans (`0`/`1`), and 24-bit `0xRRGGBB` colors.
2. **Text** (`string`): immutable character sequence.
3. **Element** (`widget handle`): opaque reference to a created `label`, `button`, `box`, or `canvas`. Converts to string as `"[label]"`, `"[button]"`, `"[box]"`, or `"[canvas]"` (`simulator.html`, `toStr()`).

**No arrays, lists, or structs exist yet** (explicitly listed as future work in `docs.html#limits`).

### 2.2 Truthiness
Used by `if`, `elif`, `while`, `and`, `or`, `not`, and `.visible` (`docs.html#basics`, `simulator.html`, `truthy()`):
* **False:** numeric `0`, empty string `""`.
* **True:** every non-zero number (including negative numbers), every non-empty string, and any Element handle.

### 2.3 Variables & Scoping Rules
* **Declaration:** `var NAME = expr` or `var NAME` (defaults to `0` if `= expr` is omitted; `simulator.html`, `stmt()`).
* **Assignment:** `NAME = expr` updates an existing local (if inside `func` and a local exists) or writes to a global slot (creating it if needed).
* **Globals:** Variables declared outside `func`, plus all widgets, share a flat global table of up to **256** names (`MAX_GLOBALS = 256`). Reading a global before any value has been assigned raises `'<name>' has no value yet` (`S.gset[slot]`).
* **Locals:** Function parameters and `var` declarations inside `func` are local to that function invocation (up to **32** per function, `MAX_LOCALS = 32`). Non-parameter locals are zero-initialized at call entry. Locals shadow globals of the same name.
* **`for` loop variable scoping** (`simulator.html`, `stmt()`):
  * At top-level or inside `on` blocks: always binds to a global slot.
  * Inside a `func`: if `NAME` is already a local, uses that local; otherwise if `NAME` is **not** already a global, creates a new local; if `NAME` **is** already a global, reuses the global!

---

## 3. Expressions & Operator Precedence

Exact recursive-descent precedence from highest (tightest) to lowest (`simulator.html`, lines 575–667):

| Precedence | Category | Operators | Associativity | Semantics |
| --- | --- | --- | --- | --- |
| 1 (highest) | Primary | literals, `(expr)`, `true`/`false`/`pi`, `fn(args)`, `var` | — | Parenthesized grouping, calls, identifiers |
| 2 | Postfix | `.prop` | Left | Widget property read (`text`, `x`, `y`, `w`, `h`, `visible`, `color`, `bg`) |
| 3 | Unary | `-expr` | Right | Numeric negation (requires Number; unary `+` is **not** supported) |
| 4 | Multiplicative | `*`, `/`, `%` | Left | Numeric only; `/` and `%` by `0` raise `"division by zero"` |
| 5 | Additive | `+`, `-` | Left | `+`: if **either** operand is Text, concatenates `toStr(a) + toStr(b)`; otherwise numeric add. `-`: numeric only. |
| 6 | Comparison | `=`, `==`, `!=`, `<>`, `<`, `>`, `<=`, `>=` | **Non-associative** (single comparison only) | Returns `1` or `0`. Strings compare lexicographically; numbers compare numerically; elements compare handle equality. Number vs. Text: `=`/`==` → `0`, `!=`/`<>` → `1`, ordering (`<`/`>`/`<=`/`>=`) → runtime error `"a number and a text can not be compared"`. |
| 7 | Logical NOT | `not` | Right | Returns `0` if operand is truthy, else `1`. *(See note below.)* |
| 8 | Logical AND | `and` | Left | Short-circuiting; returns `0` or `1` |
| 9 (lowest) | Logical OR | `or` | Left | Short-circuiting; returns `0` or `1` |

> **Precedence detail (`not` vs. comparisons):** `docs.html#ops` summarizes "`not`/minus first", but the actual reference parser (`simulator.html`, `not_()` calls `cmp()`) places `not` **below** comparison operators and **above** `and`. Thus `not x = 3` parses as `not (x = 3)` and `not a and b` parses as `(not a) and b`.

> **Dual role of `=`:** At the start of a statement (`x = 3`, `info.text = "hi"`), `=` is assignment. Inside any expression (`if x = 3`), `=` is equality comparison (`==` is also accepted).

---

## 4. Statements, Control Flow & Functions

All compound blocks close with `end` (no curly braces, indentation is cosmetic only).

### 4.1 Statements Grammar Summary
```ebnf
stmt       := "var" NAME [ "=" expr ]
            | NAME "=" expr
            | postfix "." PROP "=" expr
            | call_or_builtin
            | "print" [ expr { "," expr } ]
            | "clear"
            | "app" expr
            | "window" expr "," expr
            | ("label" | "button" | "box" | "canvas") NAME { widget_clause }
            | "if" expr NL block { "elif" expr NL block | "else" "if" expr NL block } [ "else" NL block ] "end"
            | "while" expr NL block "end"
            | "for" NAME "=" expr "to" expr [ "step" expr ] NL block "end"
            | "break" | "continue"
            | "wait" expr
            | "quit"
            | "func" NAME "(" [ NAME { "," NAME } ] ")" NL block "end"
            | "return" [ expr ]
            | "on" event_spec NL block "end"
```
* **Expression statements:** Only user function calls and built-in calls may stand alone on a line. Any other expression (e.g., `x + 1`) is a parse error: `"this line does nothing (a value alone?)"` (`docs.html#errors`, `simulator.html`).

### 4.2 Console Printing (`print`, `clear`)
* `print [e1, e2, ...]`: Evaluates up to **16** comma-separated expressions, converts each via `toStr()`, joins with `" "`, truncates lines at **510** chars, and appends `\n` to the built-in console (`docs.html#print`, `simulator.html`).
* First `print` activates the black-background, green-text (`#40FF40`) console overlay filling the window interior **behind** all widgets (`docs.html#print`).
* Console buffer capacity: `CON_MAX = 8192` bytes; when full, the older half is discarded at the next newline (`simulator.html`, `conAdd()`).
* `clear`: Empties the console buffer.

### 4.3 Conditionals & Loops
* **`if` / `elif` / `else if` / `else` / `end`:** Both `elif` and two-word `else if` are accepted; all share one closing `end` (`docs.html#if`, `simulator.html`, `ifRest()`).
* **`while <cond> ... end`:** Standard pre-test loop.
* **`for <var> = <from> to <to> [step <step>] ... end`:**
  * `from`, `to`, and optional `step` (default `1`) are evaluated once at loop entry (`simulator.html`, `exec()`).
  * `step == 0` raises `"step 0 would go on for ever"`.
  * Inclusive termination: `v <= to` for `step > 0`, `v >= to` for `step < 0`.
  * If the loop body modifies `<var>` to another number, the next iteration advances from the modified value (`simulator.html`, lines 1456–1457).
* **`break` / `continue`:** Valid only inside `while` or `for` (enforced at parse time via `loopDepth`).
* **`wait <ms>`:** Sleeps for `max(0, ms)` milliseconds while remaining responsive to stop/quit requests (`docs.html#loops`, `simulator.html`).
* **`quit`:** Immediately terminates the program cleanly and closes back to the launcher/desktop (`docs.html#start`, `simulator.html`).

### 4.4 Functions (`func`, `return`)
* **Declaration constraints:** Must be declared outside other `func`s and outside loops. Cannot shadow a built-in function name or duplicate another function name. Max **64** functions per program (`docs.html#funcs`, `simulator.html`).
* **Hoisting:** Function declarations are collected during parsing and skipped during top-level execution; functions may be called before or after their definition (`docs.html#funcs`, `simulator.html`, `pending` resolution pass).
* **Arguments & recursion:** Up to **8** arguments per call; arity is checked statically at parse time. Recursion is supported up to **100** nested calls (`S.depth >= 100` raises `"too many calls inside each other (100 at most)"`).
* **Return value:** `return expr` exits the function with `expr`; bare `return` or falling off `end` returns `0`. `return` outside a `func` is a parse error.

---

## 5. App & Window Model

### 5.1 Statements
* `app <title_expr>`: Sets the window title bar text (coerced with `toStr()`, truncated to **63** chars). Default title before `app` is the filename without `.vs`, or `"VScript"` (`docs.html#window`, `simulator.html`).
* `window <w>, <h>`: Creates a centered framed window with interior client area `w × h` pixels (`docs.html#window`, `simulator.html`, `buildFrame()`):
  * **Minimum client size:** `120 × 60` (`"the window is too small (120 x 60 at least)"`).
  * **Default (no `window` statement):** Uses the full usable screen (`maxW × maxH`).
  * **Frame chrome & clamping:** Outer window is `min(w + 12, maxW)` wide by `min(h + TB + 12, maxH)` tall, where `TB = titlebar_height + 4`. Interior client area starts at `(4, 2 + TB)` with size `(fw - 12) × (fh - 4 - TB - 6)`.
  * **Reset behavior:** Calling `window` again destroys all existing widgets, clears the console, and **unsets all global variables holding widget handles** (`S.gset[i] = false`, `simulator.html`, lines 1470–1471).
* **Coordinate system:** `(0, 0)` is top-left of the window's interior client area; `+x` right, `+y` down (`docs.html#window`).

### 5.2 Supported Reference Board Geometries (`simulator.html`, `BOARDS`)
| Board | Screen (W × H) | Max Window Frame | Corner Radius | Title Bar Height | Default UI Font / Line Height |
| --- | --- | --- | --- | --- | --- |
| Waveshare ESP32-S3 2.41" AMOLED | 450 × 600 | 450 × 600 (client ≤ 438 × 554) | 0 | 30 px | 20 px / 22 px |
| Waveshare ESP32-S3 2.06" AMOLED | 410 × 502 | 380 × 400 | 114 px | 34 px | 20 px / 22 px |
| Waveshare ESP32-S3 3.5B | 320 × 480 | 320 × 480 | 0 | 34 px | 16 px / 19 px |
| Waveshare ESP32-S3 2.8 | 240 × 320 | 240 × 320 | 0 | 22 px | 14 px / 16 px |

### 5.3 Program Termination & Watchdog
* Programs can be stopped at any time (even inside an infinite loop) via the **middle mouse button** (wheel click), clicking the red **✕** window close button, or executing `quit` (`docs.html#start`).
* Cooperative preemption: the interpreter yields/checks stop flags every **256** steps (`breathe()` in `simulator.html`).
* Window title suffix upon exit: `" (finished)"` when top-level completes with no `on` handlers; `" (stopped)"` when user-stopped (`simulator.html`, `finish()`).

---

## 6. GUI Widgets & Properties

VScript provides **four** built-in UI element types. There are **no** text inputs, sliders, checkboxes, dropdowns, or list widgets in the current language (`docs.html#widgets`, `simulator.html`).

### 6.1 Declaration Syntax
Clauses after `NAME` may appear in **any order** (`simulator.html`, `widgetStmt()`):
```vscript
label  NAME [at X, Y] [size W, H] [text T] [color C] [bg C]
button NAME [at X, Y] [size W, H] [text T] [color C] [bg C]
box    NAME [at X, Y] [size W, H] [bg C]
canvas NAME [at X, Y] size W, H [color C] [bg C]
```
* **Placement rule:** Widgets may be created at top-level, in loops, or inside `on` handlers, but **never inside a `func`** (`"make '<name>' outside a function"`).
* **Limit:** Maximum **64** widgets per window (`MAX_WIDGETS = 64`).
* **Global binding:** `NAME` becomes a global variable holding the widget handle.
* **Z-order:** Later-created widgets render on top of earlier ones and win hit-testing first (`widgetAt()` scans `widgets[]` in reverse order). All widgets render in front of the `print` console.

### 6.2 Widget Kinds & Defaults (`docs.html#widgets`, `simulator.html`, `makeWidget()`)
| Kind | `op` | Default `at` | Default `size` | Default `color` | Default `bg` | Behavior |
| --- | --- | --- | --- | --- | --- | --- |
| `label` | 0 | `10, 10` | auto-sized to text | `0x000000` *(theme text on board)* | `-1` (transparent) | Single-line unless `size W, H` is given, in which case text word-wraps and clips to `W × H`. |
| `button` | 1 | `10, 10` | `120 × 44` | `0x000000` | `-1` (3D grey `#C0C0C0`) | 3D beveled Win95-style button; highlights (`#D6D6D6`) on hover; visually depresses for 90 ms on click. |
| `box` | 2 | `10, 10` | `40 × 40` | `0x000000` | `0x3060C0` (blue) | Solid filled rectangle (sprites, walls, color swatches, LEDs). |
| `canvas` | 3 | `10, 10` | **required** (`1..1000` each) | `0x000000` (draw fg) | `0xFFFFFF` (white) | 2D pixel framebuffer (RGB565 on hardware); initialized filled with `.bg`. |

### 6.3 Properties & Mutation (`docs.html#props`, `simulator.html`, `setProp()` / `ev()`)
Read/write with dot notation (`elem.prop`, `elem.prop = expr`):

| Property | Type | Read Behavior | Write Behavior |
| --- | --- | --- | --- |
| `.text` | Text | Current text (`""` for `box`/`canvas`) | Coerced via `toStr(v)`; updates `label`/`button` text |
| `.x`, `.y` | Number (int) | Top-left position in window client area | Truncated via `int`; repositions widget immediately |
| `.w`, `.h` | Number (int) | Current width/height (layout size for unsized `label`) | Truncated via `int`; resizes widget and enables wrapping on `label`. **Runtime error on `canvas` (`"a canvas keeps its size"`).** |
| `.visible` | Number (`0`/`1`) | `1` if shown, `0` if hidden | `truthy(v)`; hidden widgets do not render and cannot be clicked |
| `.color` | Number (`0xRRGGBB`) | Masked `& 0xFFFFFF` | Sets text color (`label`/`button`) or default drawing color (`canvas`) |
| `.bg` | Number (`0xRRGGBB`) | Masked `& 0xFFFFFF` (`0` if transparent `-1`) | Updates fill color (`label`/`button`/`box`), or sets default clear color for future `cls(c)` calls on `canvas` *(does **not** immediately repaint existing canvas pixels)* |

---

## 7. Event Handlers & Execution Lifecycle

### 7.1 Supported `on` Handlers (5 Event Types)
All `on` blocks must be declared at top-level (never inside `func` or loops). Maximum **32** `on` blocks per program (`MAX_EVENTS = 32`).

| Syntax | Trigger | Notes |
| --- | --- | --- |
| `on click NAME ... end` | Left mouse button **pressed** over topmost visible widget matching global `NAME` | Works on `button`, `label`, `box`, and `canvas`. Fires on `mousedown`, not `mouseup`. `NAME` is dereferenced dynamically at dispatch time. |
| `on timer <ms_expr> ... end` | Every `max(10, int(ms))` milliseconds | `<ms_expr>` is evaluated **once** after top-level code finishes. Minimum period is **10 ms**. Non-catching-up: if overdue, next due resets to `now + period`. |
| `on mouse down ... end` | Left mouse button pressed inside window client area | Also sets `sentDown = true` so a matching `on mouse up` will fire even if released outside. |
| `on mouse up ... end` | Left mouse button released (after a window `mouse down`) | Fires once per press/release pair. |
| `on mouse move ... end` | Pointer moves inside window client area | Coalesced (`moveQueued`): at most one `mouse move` sits in the queue at a time. |

* **No keyboard events** exist in VScript (`docs.html#events`, `docs.html#mouse`, `simulator.html`).
* **No custom/user-defined events** exist.

### 7.2 Lifecycle & Event Queue Semantics (`docs.html#events`, `simulator.html`, `program()`)
1. Top-level statements run sequentially from top to bottom (`func` and `on` blocks are already registered at parse time and skipped).
2. If there are **no** `on` blocks, the program finishes immediately (`(finished)`).
3. If one or more `on` blocks exist, timers are initialized and the runtime enters a single-threaded event loop:
   * Input event queue capacity: **16** events (`S.evq.length >= 16` drops new events).
   * Each iteration checks all `on timer` handlers first, then pops **one** queued input event and runs every matching `on` block in declaration order.
   * **Serial execution:** Events never preempt each other; a slow handler or `wait` delays subsequent clicks and timers.
   * **Simultaneous `mouse down` + `click`:** Left-clicking a widget inside the window enqueues `EV_MDOWN` (if any mouse handler exists) followed by `EV_CLICK` for the hit widget (`simulator.html`, lines 1718–1729).

---

## 8. Canvas & Drawing Primitives

All 9 drawing functions take a `canvas` widget as argument 1 (`docs.html#canvas`, `simulator.html`, `drawCall()`).
* **Color defaults:** Optional color parameter comes near the end; if omitted, `cls` uses `c.bg` and all other drawing functions use `c.color`.
* **Color precision:** 24-bit `0xRRGGBB` inputs are **quantized to RGB565** when stored into canvas pixels (`q565()` in `simulator.html`, matching the hardware display framebuffer). `getpixel` returns the RGB565-quantized 24-bit value.
* **Coordinates:** Top-left of canvas is `(0, 0)`. Floating-point coordinates are rounded **half away from zero** (`roundAway`). Out-of-bounds pixels are silently clipped.
* **Return value:** All drawing functions return `0`, except `getpixel`.

| Function | Signature | Semantics |
| --- | --- | --- |
| `cls` | `cls(c [, color])` | Fills entire canvas with `color` (default `c.bg`). |
| `pixel` | `pixel(c, x, y [, color])` | Draws one pixel at `(x, y)`. |
| `line` | `line(c, x1, y1, x2, y2 [, color [, width]])` | Bresenham line from `(x1, y1)` to `(x2, y2)`. `width` (truncated int, default `1`): when `width > 1`, stamps a `width × width` filled square centered (`x - trunc(width/2)`) at each step. Guard-capped at 5,000 steps. |
| `rect` | `rect(c, x, y, w, h [, color])` | 1-pixel rectangle outline. Negative `w`/`h` flips origin; `w == 0` or `h == 0` is a no-op. |
| `fillrect` | `fillrect(c, x, y, w, h [, color])` | Filled rectangle. Negative `w`/`h` flips origin. |
| `circle` | `circle(c, x, y, r [, color])` | 1-pixel midpoint-circle outline centered at `(x, y)` with radius `r` (`r < 0` is no-op). |
| `fillcircle` | `fillcircle(c, x, y, r [, color])` | Filled midpoint circle via horizontal scanline spans. |
| `drawtext` | `drawtext(c, x, y, text [, color [, size]])` | Draws `toStr(text)` top-aligned at `(x, y)`. Supports `\n` multi-line with line spacing `round(size * 1.12)`. `size` snaps to nearest of `{14, 18, 20, 24, 28, 32, 48}` (default `20`). |
| `getpixel` | `getpixel(c, x, y)` | Returns 24-bit RGB565-quantized color `0xRRGGBB` at `(x, y)`, or `-1` if out of bounds. |

---

## 9. Complete Built-in Function Reference (35 Functions)

Exact arity bounds `[min, max]` and semantics from `docs.html#reference` and `simulator.html` (`BUILTINS`, `builtin()`):

### 9.1 Math & Random (12)
| Function | Arity | Behavior |
| --- | --- | --- |
| `int(x)` | 1 | Truncates toward zero (`int(3.9)` → `3`, `int(-3.9)` → `-3`) |
| `round(x)` | 1 | Rounds half away from zero (`round(3.5)` → `4`, `round(-3.5)` → `-4`) |
| `floor(x)` | 1 | Greatest integer ≤ `x` (`floor(-1.5)` → `-2`) |
| `abs(x)` | 1 | Absolute value |
| `sqrt(x)` | 1 | Square root; runtime error `"sqrt of a number below 0"` if `x < 0` |
| `pow(x, y)` | 2 | `x` raised to power `y` |
| `sin(a)` | 1 | Sine (`a` in radians) |
| `cos(a)` | 1 | Cosine (`a` in radians) |
| `min(a, b)` | 2 | Smaller of `a`, `b` |
| `max(a, b)` | 2 | Larger of `a`, `b` |
| `rnd(a, b)` | 2 | Uniform random integer in `[ceil(a), floor(b)]` inclusive (swaps bounds if `floor(b) < ceil(a)`) |
| `random()` | 0 | Uniform random float in `[0, 1)` |

### 9.2 Text & Type Conversion (9)
| Function | Arity | Behavior |
| --- | --- | --- |
| `str(x)` | 1 | Converts any value to Text via `toStr(x)` |
| `num(t)` | 1 | Returns `t` if already Number; parses trimmed decimal/scientific or `0x` hex string; runtime error if invalid |
| `len(t)` | 1 | Character length of `toStr(t)` |
| `upper(t)` | 1 | Uppercase (requires Text) |
| `lower(t)` | 1 | Lowercase (requires Text) |
| `mid(t, from [, count])` | 2–3 | **1-based** substring starting at `from` (default `count = len(t)`). Clamps out-of-range indices safely (negative `from` reduces `count` and starts at index 1). |
| `find(t, part)` | 2 | **1-based** index of first occurrence of `toStr(part)` in Text `t`, or `0` if not found |
| `chr(n)` | 1 | 1-character string with code `int(n) & 255` |
| `asc(t)` | 1 | Byte code (`& 255`) of first character of Text `t`, or `0` if `""` |

### 9.3 System, Color & Mouse (5)
| Function | Arity | Behavior |
| --- | --- | --- |
| `time()` | 0 | Integer milliseconds since board boot (or simulator page load) |
| `rgb(r, g, b)` | 3 | Clamps `r`, `g`, `b` to `[0, 255]`, truncates to int, returns `(r << 16) \| (g << 8) \| b` |
| `mousex([elem])` | 0–1 | Pointer X in window client coords, or relative to `elem.x` if a widget is passed |
| `mousey([elem])` | 0–1 | Pointer Y in window client coords, or relative to `elem.y` if a widget is passed |
| `mousedown()` | 0 | `1` while left mouse button is held, `0` otherwise |

### 9.4 Canvas Drawing (9)
`cls` (1–2), `pixel` (3–4), `line` (5–7), `rect` (5–6), `fillrect` (5–6), `circle` (4–5), `fillcircle` (4–5), `drawtext` (4–6), `getpixel` (3) — see [Section 8](#8-canvas--drawing-primitives).

---

## 10. System, File, Sound, Network, GPIO APIs & OS Integration

### 10.1 Runtime System APIs
**None beyond `time()` exist in current VScript.** Specifically, there are currently **no** built-ins for:
* File / SD card read/write
* Audio / buzzer / synth / MP3 playback
* Wi-Fi / HTTP / sockets
* Hardware GPIO / I2C / SPI / ADC pins
* Lists / arrays

`docs.html#limits` explicitly confirms this roadmap:
> *"Coming in later versions: sound, reading and writing files, the board's GPIO pins, lists, and a 'My Apps' menu for your programs."*

### 10.2 V OS Host Integration (`docs.html#start`, `index.html`, `simulator.html`)
* **Built-in Editor:** *Apps → Utilities → VScript* provides syntax highlighting, 2-space Tab, auto-indent after `if`/`while`/`for`/`func`/`on`/`else`/`elif`, and jumps cursor to the error line when a script fails.
* **Launching:** Run from the VScript editor (**▶ Run**), from **Files** (double-click to edit, right-click → **Run**), or automatically at boot via **Startup** (`index.html#system`).
* **Performance profile:** `simulator.html` throttles "Board speed" to `BOARD_OPS_PER_MS = 320` (~320,000 statements/loop steps per second on ESP32-S3).
* **USB Web Serial Upload Protocol** (`upload.cpp` documented in `simulator.html`, lines 1930–2110, 115200 baud):
  * `U?` → `#U HELLO V OS <W>x<H>`
  * `U+<name.vs>|<size>|<crc32_hex>|<flags>` (`f` = overwrite, `r` = run immediately, `-` = none) → `#U READY` / `#U EXISTS` / `#U ERR <reason>`
  * `U:<base64(<=48 bytes)>` (sliding window of 3) → `#U OK <bytes_so_far>`
  * `U.` → `#U DONE <bytes>` / `#U ERR <reason>`
  * `U!` → abort transfer

### 10.3 Hard Limits Summary (`docs.html#limits`, `simulator.html`)
| Resource | Limit |
| --- | --- |
| Program file size (USB upload) | 16,384 bytes (16 KiB) |
| Identifier length | 23 chars (`NAME_MAX = 24`) |
| Window title length | 63 chars |
| Global names (variables + widgets) | 256 |
| User functions (`func`) | 64 |
| Local variables per function (incl. params) | 32 |
| Arguments per function/builtin call | 8 |
| Arguments per `print` statement | 16 (line truncated at 510 chars) |
| Console buffer | 8,192 bytes |
| Call stack depth (recursion) | 100 |
| `on` event blocks | 32 |
| Event queue depth | 16 |
| Widgets (`label`/`button`/`box`/`canvas`) | 64 |
| Canvas dimensions | 1 × 1 to 1000 × 1000 |
| Minimum window client size | 120 × 60 |
| Shortest `on timer` interval | 10 ms |

---

## 11. Gaps, Discrepancies, and Porting Notes

### 11.1 Primary-Source Gaps
1. **Closed-source board C++ implementation:** While `simulator.html` states its interpreter is a direct port of `vscript.cpp`, the ESP32-S3 firmware source (`vscript.cpp`, `retro.h`, `upload.cpp`) is not publicly hosted on GitHub. Exact on-board bitmap font metrics (glyph advance widths for sizes 14–48) and how `label` default text color adapts to the dark **Modern** vs. light **Retro** theme cannot be verified from source without inspecting the firmware binary or running on hardware.
2. **Error behavior of `for` / `window` edge cases on hardware:** All error strings and limits above are verified against `simulator.html` (which mirrors `vscript.cpp`), but subtle hardware-only limits (e.g., PSRAM allocation failure for multiple 1000×1000 RGB565 canvases) are not documented.

### 11.2 Minor Discrepancies Between `docs.html` and `simulator.html`
| Topic | `docs.html` | `simulator.html` (`vscript.cpp` port) |
| --- | --- | --- |
| `not` precedence | Prose says "`not`/minus first" | Parser puts unary `-` above `* / %`, and `not` **below comparisons** (`not x = 3` → `not (x = 3)`) |
| Identifier leading `_` | Says names "start with a letter" | Lexer accepts `[A-Za-z_]` |
| `var x` without `= ...` | Not shown | Valid; initializes `x` to `0` |
| `\t` string escape | Lists only `\n`, `\"`, `\\` | Lexer also decodes `\t` (and `\X` → `X`) |
| `at X, Y` on widgets | Shown as required | Optional in parser; defaults to `10, 10` |
| `[`, `]`, `:` tokens | Not mentioned | Lexed as `K_OP`, unused in parser |
| `time()` epoch | "milliseconds since the board started" | Milliseconds since simulator page load (`performance.now() - S.t0`) |

### 11.3 Implementation Notes for `vos-clone` (PicoCalc 320×320 + SDL2)
* **Screen size vs. example apps:** Several official examples (`shapes.vs` at 400×420, `draw.vs` at 400×440, `bounce.vs` at 400×300) exceed the PicoCalc's **320×320** screen. Note that V OS itself already supports a smaller board (Waveshare 2.8" at **240×320**) by clamping windows to `maxW × maxH` and using a 14 px UI font (`BOARDS["2.8"]`). `vos-clone` should follow that clamping behavior and consider viewport scrolling/scaling if larger `.vs` scripts are run on 320×320.
* **Pointer input & stop shortcut:** Because VScript has **mouse events only** (no `on key`) and relies on the middle mouse button to halt runaway scripts, PicoCalc builds need a virtual pointer (e.g., arrow keys + Enter/Space for left click) and a dedicated hardware stop chord (e.g., `Esc` or `Ctrl+C`) that sets the interpreter's `stopReq` flag checked in `breathe()`.
* **Color fidelity:** Backing `canvas` with `uint16_t` RGB565 buffers natively matches V OS's hardware behavior (including `getpixel()` round-trip quantization) and saves 50% PSRAM compared to 32-bit RGBA.
