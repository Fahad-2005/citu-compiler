# Citu Compiler

**Citu** is a 6-phase compiler written from scratch in **C++17** that translates a statically typed, C89-style programming language with **Urdu keywords** into standalone **64-bit Windows executables (`.exe`)**.

Every compilation phase saves an inspectable intermediate artifact inside `build/`, allowing full visibility from raw source text down to Intel-syntax x86-64 assembly and native machine code.

---

## Language Features

* **Urdu Control & Assignment Keywords:** Uses intuitive Urdu keywords for block structure, conditionals, loops, loop exit, and assignment while keeping standard C-style types and expressions.
* **Static Type System:** Supports `int16`, `int32`, `uint16`, `uint32`, `float`, `char`, fixed-size 1D arrays, `struct` types, and multi-parameter functions.
* **C89 Block Discipline:** Enforces declarations at the top of every `shro ... khatam` block before executable statements, ensuring predictable grammar and upfront stack frame sizing.
* **Interactive Runner (`RUN`):** Supports both single-file CLI compilation and an interactive terminal mode that compiles and executes pasted code immediately.

### Keyword Reference

| Citu Keyword | Equivalent | Purpose |
| :--- | :--- | :--- |
| `shro` / `khatam` | `{` / `}` | Block start and end delimiters |
| `medalo` | `=` | Variable assignment (kept distinct from `==` equality) |
| `agar` / `magar` | `if` / `else` | Conditional branching |
| `jabtak` | `while` | Pre-test loop |
| `nikal` | `break` | Exit the innermost active `jabtak` loop |
| `return` | `return` | Return a value from a function |

---

## Example Citu Program (`examples/ex1.citu`)

```c
int32 find_min(int32 arr[20]) shro
    int32 min_val;
    int32 i;
    min_val medalo arr[0];
    i medalo 1;
    jabtak (i < 20) shro
        agar (arr[i] < min_val) shro
            min_val medalo arr[i];
        khatam
        i medalo i + 1;
    khatam
    return min_val;
khatam

int32 main() shro
    int32 numbers[20];
    int32 smallest;
    numbers[0] medalo 45;
    numbers[1] medalo 12;
    smallest medalo find_min(numbers);
    return smallest;
khatam
```

---

## 6-Phase Compilation Pipeline

```text
.citu ─▶ [Phase 1 & 2: Lexer & Parser] ─▶ .tok / .ast
      ─▶ [Phase 3: Semantic Analyzer]  ─▶ .sym
      ─▶ [Phase 4: TAC Generator]      ─▶ .ir
      ─▶ [Phase 5: Opt & x86-64 Gen]   ─▶ .opt.ir / .asm
      ─▶ [Phase 6: Assembler & Linker] ─▶ .obj / .exe
```

| Phase | Module | Output | Core Techniques & Data Structures |
| :--- | :--- | :--- | :--- |
| **Phase 1** | Language Specification | `doc/language_spec.md` | 37 token types, 15 reserved words, BNF Context-Free Grammar, C89 block rules |
| **Phase 2** | Lexer & Parser | `build/<name>.tok`<br>`build/<name>.ast` | 1-character lookahead, maximal munch, $O(1)$ keyword lookup, top-down Recursive Descent Parser, N-ary AST |
| **Phase 3** | Semantic Analyzer | `build/<name>.sym` | Parent-linked hierarchical Symbol Table, scope & type checking, `nikal` loop depth tracking, `RBP`-relative stack offsets |
| **Phase 4** | IR Generator | `build/<name>.ir` | Post-order AST traversal, Three-Address Code (TAC) quadruples, scratchpad temporaries (`t0..tn`), jump labels (`L0..Ln`), byte-offset array math |
| **Phase 5** | Optimizer & CodeGen | `build/<name>.opt.ir`<br>`build/<name>.asm` | Constant folding, algebraic simplification, constant/copy propagation, dead-code removal, bit-shift strength reduction (`shl`), peephole branch fusion (`cmp` + `jcc`), Win64 ABI |
| **Phase 6** | Assembler & Linker | `build/<name>.obj`<br>`build/<name>.exe` | 64-bit assembling, Windows runtime linking, native CPU execution, exit-code capture |

---

## Project Structure

```text
citu-compiler/
├── doc/
│   └── language_spec.md       # Formal lexical & BNF grammar specification (Phase 1)
├── examples/
│   └── ex1.citu               # Sample Citu programs
├── src/
│   ├── lexer.h / .cpp         # Scanner & token stream emitter (Phase 2)
│   ├── parser.h / .cpp        # Recursive descent parser & AST builder (Phase 2)
│   ├── semantic.h / .cpp      # Scope/type checker & stack memory mapper (Phase 3)
│   ├── ir_gen.h / .cpp        # Three-Address Code generator (Phase 4)
│   ├── optimizer.h / .cpp     # Multi-pass TAC optimizer (Phase 5)
│   ├── codegen.h / .cpp       # Intel-syntax x86-64 assembly emitter (Phase 5)
│   └── main.cpp               # End-to-end driver & interactive runner (Phase 6)
└── build/                     # Generated .tok, .ast, .sym, .ir, .opt.ir, .asm, .obj, .exe
```

---

## Building & Running

### Prerequisites
* **C++17 compiler** (e.g., `g++` via MinGW-w64)
* **64-bit Assembler & Linker** (e.g., `nasm` / `gcc` on Windows x64)

### 1. Build the Compiler
```bash
g++ -std=c++17 src/*.cpp -o citu.exe
```

### 2. Compile & Run a `.citu` File
```bash
./citu.exe examples/ex1.citu
```
All intermediate files are written to `build/`, and `main()`'s return value is printed as the process exit code (for `ex1.citu`, exit code `12`).

### 3. Interactive Mode
Launch `./citu.exe` with no arguments, paste or type your Citu program, and enter `RUN` on a new line to compile and execute it immediately.
