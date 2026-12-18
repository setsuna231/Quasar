# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]
### Added
- Nothing yet.

## [v1.4.0] - 2026-12-18
### Added
- Pointer types: `T*`, `T**`, multi-level pointers.
- Address-of operator `&x` (lvalue-only, compile-time checked).
- Dereference operator `*p`, and double dereference `**pp` (via `QTOKEN_POWER` disambiguation).
- Arrow operator `ptr->field` for pointer-to-struct access.
- `null` keyword literal, assignable to any pointer type.
- `cast(expr, Type)` builtin for pointer reinterpretation only.
- `void*` with implicit `T* → void*` upcast and explicit `void* → T*` via `cast()`.
- Pointer arithmetic: `ptr ± int`, `int + ptr`, `ptr - ptr` (same element type).
- Pointer indexing: `p[i]` = `*(p + i)`.
- `to_bool(pointer)` for explicit null truthiness.
- `to_string(pointer)` via new `quasar_ptr_to_string` runtime helper (`%p` formatting).
- Self-referential structs (`struct Node { next : Node*; }`) via pre-registered struct type and `struct Name*` emission in C.
- `parse_type()` now used in `parse_struct_def` — array, enum, and pointer fields all work.
### Fixed
- `check_assignment_op` accepts deref and arrow access as LHS.
- `parse_struct_def` no longer rejects array or pointer fields.
### Notes
- Pointer ordering comparisons (`p < q`, etc.) intentionally rejected.
- Implicit pointer truthiness (`if (p)`) rejected — use `if (p != null)`.
- Pointer↔int casts (`cast(p, int)`, `to_int(p)`) rejected in v1.4.
- Function pointers, pointer-to-array (`T[N]*`), array-of-pointers deferred.
- Windows builds require `-fuse-ld=lld` (GNU ld 2.47 PE-linking bug).

## [v1.3.1] - 2026-12-15
### Added
- `parse_type()` helper — unified type parsing across all declarations (struct fields, function params/returns, let declarations).
- User-defined struct types now accepted as function parameters and return types.
- Struct initializers accept expressions (e.g., function call returning a struct), not just `{...}` literals.
### Fixed
- Array-of-structs field access (`students[i].name`) now works — `make_array_access` sets `varType` to element type.
- Struct literal `{a, b}` now gets the correct type instead of falling back to `int`.
- False-positive unused-parameter warnings for params used inside struct literals, print args, assignments, and let initializers.
- Unused-parameter analyzer now recurses into `AST_MEMBER_ACCESS`, `AST_ARRAY_ACCESS`, `AST_ARRAY_LITERAL`, `AST_TYPE_CONV`, `AST_INPUT`, `AST_PRINT`, `AST_LET`, `AST_ASSIGN`, `AST_MULTI_LET`.

## [v1.3.0] - 2026-12-14
### Added
- `enum` keyword for strictly typed enumerations.
- Scoped enum access: `Color.RED`, with C name mangling (`Color_RED`).
- Auto-increment enum values by default: `enum Color { RED, GREEN, BLUE }`.
- First variant explicit with auto-increment continuation: `enum HttpStatus { OK = 200, NOT_FOUND, SERVER_ERROR }`.
- Full explicit enum values: `enum ExitCode { SUCCESS = 0, FAILURE = 1, TIMEOUT = 2 }`.
- Enum value conversion via `to_int(Enum.Variant)`.
- Enum semantic checks: duplicate variants and strict explicit/implicit value mixing rules.
- `enum` support in `type_equal()` and `type_to_string()` (fixes "expected unknown but got unknown").
- Full-feature regression suite (`test_all_v3.qs`) covering primitives, control flow, functions, arrays, structs, nested structs, and enums.
### Fixed
- Enum variant member access in `parse_postfix`.
- Missing `make_enum_def` and `make_enum_access` AST constructors.
- Array `AST_LET` codegen fallthrough causing double emission of array declarations.
- Type equality and stringification now correctly handle `TYPE_STRUCT` and `TYPE_ENUM`.
### Notes
- Windows builds require `-fuse-ld=lld` while GNU ld 2.47 (MSYS2 UCRT64) has the PE-linking crash (`ld returned 5` with no diagnostics).

## [v1.2.0] - 2026-12-07
### Added
- `struct` keyword for user-defined composite types.
- Struct literals for initialization (e.g., `Point p = {1, 2};`).
- Nested structs and nested struct initialization.
- Member access operator (`.`) for reading and writing struct fields.
- Semantic checks: duplicate structs, duplicate fields, unknown types, missing fields, invalid member access.
### Fixed
- Parser error recovery cascades when encountering invalid statements.
- Removed deprecated 150-line statement parsing block to unify assignment/expression logic.

## [v1.1.0] - 2026-09-18
### Added
- Fixed-size arrays: `let arr : int[10];`
- Array initializer lists: `let arr : int[3] = {1, 2, 3};`
- Array indexing for reads and writes: `arr[i]`, `arr[i] = x`
- Index type checking (must be `int`)
- Array bounds on initializer count
### Changed
- Type system refactored from `VarType` enum to `Type*` descriptor tree (primitive / array)
- `symtab_lookup` replaced by `symtab_lookup_type` returning `Type*`
- Codegen now uses `type_to_c_string` and `type_to_string` instead of `ctype_string`

## [v1.0.0] - 2026-08-30
### Added
- First stable release of the Quasar language core.
- Complete semantic checking, warnings, and line/col error reporting.
- Security policy and comprehensive test suite.

## [v0.20.3] - 2026-08-30
### Added
- `break` / `continue` outside loops now produce a compile‑time error.
- Return value type mismatch checking (e.g., returning a string from an `int` function).
### Changed
- Function redefinition is now a compile‑time error instead of a warning.

## [v0.20.2] - 2026-08-29
### Added
- Semantic checks for loop‑context (`break`/`continue`) and return type compatibility.

## [v0.20.1] - 2026-08-29
### Added
- Semantic checks: return type mismatch and function argument count.
- Unused function parameter warnings.
### Fixed
- Duplicate function body emission in codegen.

## [v0.20.0] - 2026-08-19
### Added
- User-defined functions (`func` keyword, parameters, return types, recursion).
- String equality using `==` and `!=`.
- Full expression type inference for all AST node types.

## [v0.19.0] - 2026-08-19
### Added
- `fallthrough` statement for explicit match fallthrough.

## [v0.18.3] - 2026-08-17
### Fixed
- Scoping format-spec bug (print with local strings).
- Numeric `to_int()` and `to_float()` conversions.

## [v0.18.2] - 2026-07-31
### Added
- String concatenation (`+`) and repetition (`*`) for strings.

## [v0.18.1] - 2026-07-20
### Added
- `return` statement for user-defined functions.

## [v0.18.0] - 2026-07-19
### Added
- Type conversion functions: `to_int()`, `to_float()`, `to_string()`, `to_char()`, `to_bool()`.

## [v0.17.0] - 2026-07-19
### Added
- `input()` for user input.
- Expression statements.

## [v0.16.1] - 2026-07-19
### Added
- Multi-let declarations.
- Scoping fix.
- Type-aware print.

## [v0.16.0] - 2026-07-18
### Added
- `match` statement with `case`/`default`.

## [v0.15.1] - 2026-07-18
### Added
- `break` and `continue` statements.

## [v0.15.0] - 2026-07-18
### Added
- `for` loop with compound assignment.

## [v0.14.5] - 2026-07-17
### Added
- Nested scoping.

## [v0.14.4] - 2026-07-17
### Added
- Compound assignment operators (`+=`, `-=`, `*=`, `/=`, `%=`, `**=`, `//=`).

## [v0.14.3] - 2026-07-17
### Fixed
- Type checking: integers can be assigned to float, not vice versa.

## [v0.14.2] - 2026-07-17
### Added
- Pre/post increment and decrement operators (`++`, `--`).

## [v0.14.1] - 2026-07-16
### Added
- Comments (`/* ... */`).

## [v0.14.0] - 2026-07-16
### Added
- Loops: `while` and `repeat...until`.

## [v0.13.0] - 2026-07-16
### Added
- Conditional statements: `if` / `elif` / `else` (blocks required).

## [v0.12.1] - 2026-07-16
### Added
- Unary minus (`-`) and unary plus (`+`).

## [v0.12.0] - 2026-07-15
### Added
- Logical operators (`&&`, `||`, `!`).

## [v0.11.2] - 2026-07-15
### Added
- Block statements using `{ ... }`.

## [v0.11.1] - 2026-07-15
### Added
- Real booleans with `stdbool.h`, `true`/`false` output, and `bool` type in errors.

## [v0.11.0] - 2026-07-14
### Added
- Arithmetic and relational operators with full type‑checking and error handling.

## [v0.10.0] - 2026-07-14
### Added
- Arithmetic operators with full type‑checking and error handling.

## [v0.9.2] - 2026-07-13
### Fixed
- Strict error handling: all error types caught, no output on failure.

## [v0.9.1] - 2026-07-13
### Fixed
- Stray identifier bug by opening source in binary mode.

## [v0.9.0] - 2026-07-13
### Added
- Variable reassignment.

## [v0.8.0] - 2026-07-12
### Added
- Variables with `let`, symbol table, and type-aware print.

## [v0.7.1] - 2026-07-12
### Added
- Multi-argument `print`.

## [v0.7.0] - 2026-07-12
### Added
- Boolean literals `true` and `false`.

## [v0.6.0] - 2026-07-12
### Added
- Character literals with full escape support.

## [v0.5.2] - 2026-07-12
### Fixed
- Memory leaks, path separators, and error recovery.

## [v0.5.1] - 2026-07-12
### Improved
- Error message for malformed numbers.

## [v0.5.0] - 2026-07-12
### Added
- Robust error recovery and precise, human‑readable error messages.

## [v0.4.0] - 2026-07-12
### Added
- Float literals with `%g` format specifier.

## [v0.3.0] - 2026-07-11
### Added
- Multi-statement support and strings with escape sequences.

## [v0.2.0-cli-build] - 2026-07-11
### Added
- Working CLI with tidy build structure.

## [v0.0.1-lexer-parser] - 2026-07-10
### Added
- Working lexer and parser for `print(integer);`.