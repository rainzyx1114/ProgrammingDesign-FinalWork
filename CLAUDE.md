# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Scope

This file covers **code_analysis/** only — the C-like language analysis and execution engine. The `ui/` and `knowledgebook/` components are maintained separately and should not be modified from this context.

## Build & Test

code_analysis has no standalone build system. It compiles as part of the Qt app via `ui/exevisualization.pro`, but the `test_runner` can be built independently.

### Compile test_runner

**Windows (MinGW):**
```
g++ -std=c++17 -I code_analysis/include code_analysis/src/*.cpp -o code_analysis/bin/test_runner.exe -lwinhttp
```

**Linux/macOS:**
```
g++ -std=c++17 -I code_analysis/include code_analysis/src/*.cpp -o code_analysis/bin/test_runner -lcurl
```

The `-lwinhttp` / `-lcurl` linker flag is needed for `ai_analyzer.cpp` (HTTP calls to the AI API). If you don't use AI mode, the test_runner still compiles and works without it.

### Run tests

```
./code_analysis/bin/test_runner.exe                     # scan ../data/ for .c/.cpp files + 3 inline tests
./code_analysis/bin/test_runner.exe -v                  # verbose: print execution trace and class views
./code_analysis/bin/test_runner.exe -q                  # quiet: summary only
./code_analysis/bin/test_runner.exe ../data/test_loop.c # single file
./code_analysis/bin/test_runner.exe --mode ai --api-key sk-...  # AI teaching mode
```

The test_runner always runs both file tests (from `data/`) and 3 inline validation tests (valid assignment, invalid `#include`, missing semicolon). Exit code 0 = all pass.

## Architecture

### Pipeline

```
Source Code
  → Lexer::tokenize()       → vector<Token>
  → Parser::parse()         → shared_ptr<Program> (AST)
  → ASTAnalyzer::visit()    → populates SymbolTable, ClassModel, Bindings
  → ExecutorVisitor::visit()→ interprets the AST, records StepSnapshots
```

### Key classes

| Class | File | Role |
|---|---|---|
| `CodeAnalyzer` | `analyzer.h` | **Facade.** Owns the pipeline. UI/test code calls only this. |
| `Lexer` | `lexer.h` | Character-by-character tokenizer. Produces `vector<Token>`. |
| `Parser` | `parser.h` | Recursive-descent parser. Returns `Program*` or nullptr on error. |
| `ASTAnalyzer` | `analyzer.h` | Visitor pass #1: resolves bindings, builds symbol table + class model. |
| `ExecutorVisitor` | `executor.h` | Visitor pass #2: interprets the AST, records execution snapshots. |
| `Memory` | `memory.h` | Call stack + lexical frames (depth × slots) + heap (map of objects). |
| `SymbolTable` | `symbol_table.h` | Nested scopes. `declare()` assigns slot indices; `lookup()` searches upward. |
| `ClassModel` | `class_model.h` | Class registry, inheritance chains, virtual method resolution, instance creation. |

### Visitor pattern

Every AST node class (in `ast.h`) has `accept(Visitor&)`. The abstract `Visitor` base declares 20 `visit()` overloads — one per node type. Two concrete visitors exist:

1. `ASTAnalyzer` — semantic analysis (first pass)
2. `ExecutorVisitor` — runtime interpretation (second pass)

When adding an AST node type, you must update: `ast.h` (class), `ast.cpp` (`accept()`), `Visitor` (pure virtual), `ASTAnalyzer`, and `ExecutorVisitor`.

### Variable binding

Variables resolve through a `Binding` struct (`scope_depth, slot_index, type`). `ASTAnalyzer` fills in the binding during semantic analysis. `ExecutorVisitor` uses it to read/write `Memory`'s lexical frames directly by `(depth, slot)` — no name lookup at runtime.

### Visualization contract

`visualization_data.h` defines plain structs (`Stepsnapshot`, `VariableInfo`, `ClassView`, `ObjectView`, `StackTraceView`) that are the **only** data types passed from `code_analysis` to the UI. The `CodeAnalyzer` facade exposes:
- `getExecutionTrace()` → `vector<Stepsnapshot>`
- `getAllClassViews()` → `vector<ClassView>`
- `getObjectsOnHeap()` → `vector<ObjectView>`
- `getVariables()` → `vector<VariableInfo>`

Never expose internal types (AST nodes, Memory internals, SymbolTable) outside code_analysis.

## Conventions

- Headers: `code_analysis/include/`. Sources: `code_analysis/src/`.
- C++17 (`shared_ptr`, `filesystem`, `dynamic_pointer_cast`).
- Test data files: `data/` (`.c` / `.cpp` extension). New test data should exercise a specific language feature.
- Inline tests in `test_runner.cpp` are for quick validation of error handling.
- All memory management through `shared_ptr` — no raw `new`/`delete` except in lexer/parser internals.
