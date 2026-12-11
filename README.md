# Mini C Compiler

A small C compiler written in C++17 that translates a useful subset of C into
x86-64 GNU assembly (AT&T syntax) for Linux.

The project is organized as a classic compiler pipeline:

```
source code
    |
    v
 lexer  ->  parser  ->  semantic analysis  ->  IR generation
                                                    |
                                                    v
                                      optimizer + control-flow graph
                                                    |
                                                    v
                                          x86-64 assembly
                                                    |
                                                    v
                                            gcc / GNU as
```

It is designed as an educational compiler: the implementation is deliberately
readable and split into clear stages rather than optimized for production use.

---

## Highlights

- Hand-written lexer, recursive-descent parser, and semantic analyzer
- Typed AST with symbol tables, struct/union layout, typedefs, and enums
- Custom intermediate representation (IR)
- Multiple optimization passes
- Control-flow graph construction with dominators and dominance frontiers
- Direct x86-64 assembly generation
- Function pointers and indirect calls
- Function prototypes and forward declarations
- Variadic function declarations and calls
- File-scope global variables, including arrays and aggregates
- A small preprocessor with includes, object/function-like macros, and
  conditional compilation
- Struct/union aggregate assignment and initializer lists
- String literals stored in read-only data
- Arithmetic, logical, bitwise, comparison, assignment, ternary, and comma
  expressions
- Decimal, hexadecimal, octal, and binary integer literals

---

## Supported Language Features

### Types

- `int`, `char`, `bool`, `void`
- `float` and `double`, with SSE arithmetic, comparisons, casts, and
  System V AMD64 argument/return conventions
- Pointers, including multiple levels of indirection
- `struct`, `union`, and `enum`
- `typedef`
- Type modifiers: `const`, `signed`, `unsigned`, `long`, `short`
- Function pointer types
- One- and multi-dimensional arrays
- `extern` and `static` storage-class specifiers
- `sizeof(type)` and `sizeof expression`
- Explicit casts such as `(int)x` and `(char*)p`

### Expressions

- Arithmetic: `+`, `-`, `*`, `/`, `%`
- Floating-point arithmetic and comparisons on `float` and `double`
- Comparison: `<`, `<=`, `>`, `>=`, `==`, `!=`
- Logical: `&&`, `||`, `!`
- Bitwise: `&`, `|`, `^`, `~`
- Shifts: `<<`, `>>`
- Assignment: `=`, `+=`, `-=`, `*=`, `/=`, `%=`
- Unary: `+`, `-`, `!`, `~`, `&`, `*`
- Prefix and postfix `++` / `--` on supported lvalues
- Ternary conditional: `cond ? a : b`
- Comma operator: `(a, b)`
- Array indexing: `a[i]`, `matrix[i][j]`
- Member access: `s.member` and `p->member`
- Direct and indirect function calls
- Multiple array dimensions and partial indexing

### Statements

- Variable and array declarations
- Global variable declarations and constant initializers
- Blocks and nested scopes
- `if` / `else`
- `while`
- `do` / `while`
- `for`
- `break`
- `continue`
- `switch` / `case` / `default`
- `goto` and labels
- `return`

### Initialization

- Scalar initializers
- Brace initializer lists for arrays and structs/unions
- Nested initializer lists for multidimensional arrays and nested structs
- Inferred first array dimension: `int a[] = {1, 2, 3};`
- String-literal array initialization: `char s[] = "text";`
- String-literal initializers for global `char*` variables

### Literals

- Decimal integers
- Hexadecimal integers: `0x1F`
- Octal integers: `0755`
- Binary integers: `0b1010`
- Integer suffixes: `u`, `U`, `l`, `L`
- Boolean literals: `true`, `false`
- Character literals
- Decimal floating-point literals, including exponents and the `f` suffix:
  `3.14`, `.5`, `1e-3`, `2.5f`
- String literals, emitted as NUL-terminated `.rodata` and passed by address
- Adjacent string-literal concatenation: `"hello, " "world"`

### Functions

- Function definitions and prototypes
- Forward declarations, including unnamed parameters
- Parameters and return values
- Recursive calls
- Direct calls
- Calls through function pointers
- Variadic declarations and calls (`...`)
- Up to six integer/pointer arguments (System V AMD64 ABI registers)
- Up to eight `float`/`double` arguments passed in `xmm0`–`xmm7`
- Floating-point results returned in `xmm0`, with variadic `AL` counts
- Default argument promotion of `float` to `double` in variadic calls
- Symbols can be shared across separately compiled objects with `extern`

### Preprocessor

- `#include "file"` and `#include <file>` with recursive includes
- Built-in headers: `stdio.h`, `stdlib.h`, `string.h`, `stddef.h`, `stdint.h`,
  `limits.h`, `stdbool.h`, and a minimal `stdarg.h`
- Object-like and function-like `#define`
- `#undef`
- `#ifdef`, `#ifndef`, `#if`, `#elif`, `#else`, `#endif`, and `defined(...)`
- Line continuations with `\` and comment stripping

---

## Not Yet Supported

The compiler intentionally implements a subset of C. Notable gaps include:

- More than six integer or eight floating-point function arguments
- `%` and bitwise operators on floating-point values
- Passing or returning `struct` / `union` values by value
- Multiple declarators in one declaration, such as `int a, b;`
- General pointer arithmetic such as `p + n` and `p - n`
- Full old-value semantics for postfix `++` / `--` inside expressions
- Arrays of string pointers initialized with brace lists
- Arrays of function pointers
- Arrays hidden behind typedefs
- Anonymous enums inside structs
- `long double`
- Complete 64-bit `long` arithmetic and full integer promotion rules
- Register allocation (generated code is stack-based)
- Reliable nonzero exit codes for all parser errors

Preprocessor limitations:

- Only the built-in header stubs listed above are available; real system
  headers are not parsed.
- `#include` search is limited to the including file's directory and the
  built-in headers (no `-I` paths or system include directories).
- `va_start`, `va_arg`, `va_end`, and `va_copy` are not implemented, so
  variadic functions can be declared and called but cannot consume their
  arguments with the standard macros.

Unsupported constructs may produce a diagnostic, incorrect code, or a crash;
this is an educational compiler, not a conforming C implementation.

---

## Build

Requirements:

- A C++17 compiler (tested with `g++`)
- Linux on x86-64
- GNU assembler / `gcc` for assembling and linking

Build the compiler directly with `g++`:

```bash
g++ -std=c++17 -g \
    lexer.cpp preprocessor.cpp parser.cpp semantic.cpp ir.cpp \
    optimizer.cpp cfg.cpp codegen.cpp main.cpp \
    -o compiler
```

Optional AddressSanitizer build:

```bash
g++ -std=c++17 -g -fsanitize=address \
    lexer.cpp preprocessor.cpp parser.cpp semantic.cpp ir.cpp \
    optimizer.cpp cfg.cpp codegen.cpp main.cpp \
    -o compiler-asan
```

---

## Usage

Compile a C source file to assembly:

```bash
./compiler program.c -o program.s
```

The compiler writes GNU assembly to `program.s`. Assemble and link it with
`gcc`:

```bash
gcc -o program program.s
./program
```

To inspect the exit status of a program that returns a value:

```bash
./program
echo $?
```

During compilation, the driver also prints the token stream, AST, semantic
analysis result, original IR, optimized IR, and control-flow graphs to standard
output. The generated assembly is written to the requested output file.

If no source file is given, source is read from standard input:

```bash
./compiler -o program.s < program.c
```

Show command-line help:

```bash
./compiler --help
```

---

## Example

```c
struct Point
{
    int x;
    int y;
};

int sum(struct Point* p)
{
    return p->x + p->y;
}

int main()
{
    struct Point p;

    p.x = 0x10;
    p.y = 010;

    int larger = p.x > p.y ? p.x : p.y;

    return sum(&p) + larger;
}
```

Compile and run:

```bash
./compiler example.c -o example.s
gcc -o example example.s
./example
echo $?
```

The program exits with status `40`.

---

## Source Layout

| File | Purpose |
| --- | --- |
| `main.cpp` | Driver: reads source, preprocesses, runs each compiler stage, writes assembly |
| `lexer.h`, `lexer.cpp` | Tokenizer: keywords, identifiers, numbers, operators, comments |
| `preprocessor.h`, `preprocessor.cpp` | Includes, macro expansion, conditional compilation, built-in headers |
| `ast.h` | AST node definitions, cloning/freeing, AST printing |
| `parser.h`, `parser.cpp` | Recursive-descent parser and declaration handling |
| `semantic.h`, `semantic.cpp` | Symbol tables, type checking, struct/union layout, enums, typedefs, initializer annotation |
| `ir.h`, `ir.cpp` | IR definitions and AST-to-IR lowering |
| `optimizer.h`, `optimizer.cpp` | IR optimization passes |
| `cfg.h`, `cfg.cpp` | Basic blocks, CFG construction, dominators, unreachable block elimination |
| `codegen.h`, `codegen.cpp` | x86-64 assembly emission |
| `test_cfg.c`, `test_cfg2.c`, `test_cfg3.c` | Control-flow regression programs |

### IR overview

The IR is a linear sequence of three-address-style instructions. It includes
operations for:

- Arithmetic, bitwise, comparison, shift, and logical operations
- Labels, jumps, and conditional jumps
- Function entry/exit, parameters, arguments, and calls
- Direct and indirect calls
- Variable assignment and function addresses
- Array/object allocation, address computation, loads, stores, and object copies
- Global data declarations with constant initializers
- String-literal declarations in read-only data
- Explicit casts

### Optimization passes

The optimizer currently performs:

1. Constant folding and algebraic simplification
2. Branch-condition folding
3. Copy and constant propagation
4. Control-flow simplification
5. Dead-code elimination
6. Strength reduction
7. Common-subexpression elimination

### Code generation

The code generator emits GNU/AT&T x86-64 assembly. It uses a simple
stack-based strategy:

- Every variable and temporary receives an 8-byte stack slot.
- Arrays and struct/union objects receive reserved stack storage.
- Integer values are handled with 32-bit operations.
- Pointers and selected 64-bit operations use 64-bit registers.
- The System V AMD64 calling convention is used for direct and indirect calls.

---

## Quick Regression Check

The repository includes a few small programs used to verify control flow:

```bash
for test in test_cfg test_cfg2 test_cfg3; do
    ./compiler "$test.c" -o "/tmp/$test.s" > /dev/null
    gcc -o "/tmp/$test" "/tmp/$test.s"
    "/tmp/$test"
    echo "$test exited with $?"
done
```

Expected exit statuses are `11`, `5`, and `55`.

---

## Design Notes

- Struct and union objects are stored as reserved stack objects. Aggregate
  assignments are lowered to byte-wise object copies.
- Arrays are laid out contiguously in stack storage; multidimensional indexing
  computes strides from the remaining dimensions.
- Enum constants are evaluated during semantic analysis and folded into integer
  values.
- Initializer leaves are annotated with absolute member offsets so IR generation
  can emit stores directly.
- Function names used as values become function addresses and can be called
  indirectly through function pointers.
- Global variables are emitted in `.data`/`.bss`; their assembler labels are
  mangled (`__g_<name>`) and aliased back to the original C name with
  `.globl`/`.set`, avoiding collisions with assembler register names such as
  `ch`.
- Global initializers are encoded as `offset:width:value` entries so nested
  aggregates and padding are written correctly.
- String literals are emitted as NUL-terminated bytes in `.rodata` and referenced
  through RIP-relative addresses.
- The preprocessor runs before lexing and recursively expands built-in and
  local headers.
- Control-flow constructs are lowered to labels and jumps before code
  generation.
- The control-flow graph is built for analysis/printing and includes dominator
  and dominance-frontier information.

---

## Purpose

This project is intended for learning and experimentation: understanding how
lexing, parsing, semantic analysis, intermediate representations, optimization,
control-flow analysis, and machine-code generation fit together in a working
compiler.
