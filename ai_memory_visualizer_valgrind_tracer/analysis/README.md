# Reviewer Guide — AI Memory Visualizer + Valgrind Tracer

This page maps each review criterion to the exact section where it is answered, so you can verify it in a few minutes.

| File | Program(s) | Content |
|---|---|---|
| [`memory_maps.md`](memory_maps.md) | stack_example, aliasing_example, heap_example | step-by-step stack/heap maps, lifetimes, aliasing |
| [`valgrind_analysis.md`](valgrind_analysis.md) | heap_example, aliasing_example | every Valgrind warning classified and mapped to code |
| [`crash_report.md`](crash_report.md) | crash_example | causal chain of the SIGSEGV, AI critique |

---

## Self-check -> where to verify

### 1. Memory model understanding
- **Stack vs heap, clearly separated:** every map draws `STACK` and `HEAP` as separate columns (memory_maps 1.3, 2.2, 3.1).
- **Stack memory does not survive return:** memory_maps 1.3 step C proves it with real addresses. After `dump_frame("enter",0)` returns, its bytes are reused by the next `walk_stack(1)` frame. Correction #4 explains why "same address" does not mean "same object".
- **When heap memory becomes invalid:** at `free`, and only at `free`. A heap block outlives the function that allocated it (memory_maps 2.2 step 2: `make_numbers` returns, but block H stays alive).
- **Who owns heap memory and who must free it:** ownership tables in memory_maps 2.3 and 3, and valgrind_analysis 2.3 (ownership chain `alice -> Person -> name`).

### 2. Pointer & aliasing reasoning
- **Two pointers, one block:** `b = a` copies an address, not the data (memory_maps 2.2 step 3).
- **Dangling pointers:** after `free(a)`, **both** `a` and `b` still hold the same address, and both are dangling. `free` cannot change them because they are passed by value (memory_maps 2.2 step 4, correction #2).
- **Use-after-free:** lines 42 (read), 44 (write) and 45 (read), with byte offsets 8 and 12 mapped to `b[2]` and `b[3]` (valgrind_analysis 3.2-3.4).

### 3. Valgrind interpretation
- Every warning has: type -> object -> lifetime violation (valgrind_analysis 1, summary table).
- **It makes sense without the output:** the leak is derived from the code alone (the only pointer to `name` lives inside a struct that gets freed), and the byte accounting in 2.2 reproduces Valgrind's numbers by hand (16+6+16+4+4096 = 4138, 5 allocs, 4 frees).
- **What Valgrind does *not* report, and why:** line 40 (pointer value only, no dereference), and no uninitialised-value errors (valgrind_analysis 3.5, 4).

### 4. Crash root cause
- **Causal chain without tools:** `n = 0` -> the guard returns `NULL` (malloc never runs) -> `main` does not check -> `nums[0] = 42` writes to address 0 -> page 0 is unmapped (`mmap_min_addr`) -> MMU fault -> kernel sends SIGSEGV (crash_report 3).
- **Deterministic:** no input, no allocator state and no ASLR dependence (crash_report 4).
- **Category:** NULL pointer dereference, caused by an unchecked return value. Neither stack nor heap memory is the target; the heap object never existed (crash_report 1, 4).

### 5. Critical use of AI
See the log below. Each document also has its own AI-critique section: memory_maps 4, valgrind_analysis 5, crash_report 5.

---

## AI usage log

**How AI was used:** an LLM assistant was given the source files (and, for Tasks 1-2, the Valgrind output) and asked to generate memory maps, interpret the Valgrind reports, and propose crash causes and fixes. Its output was treated as a **hypothesis**. Every claim was checked against:
1. the source code and its control flow,
2. a normal run vs a Valgrind run,
3. `gdb` (backtrace, `info frame`, pointer values, `$_siginfo`),
4. `objdump -d` (frame sizes, the faulting instruction).

**What the AI got right:** the overall classification of each bug (leak, use-after-free, NULL dereference).

**Where the AI was wrong — summary:**

| # | AI claim | Reality | Proof |
|---|---|---|---|
| 1 | After `free(a)`, `b[2]` still reads 22 | Natively it reads garbage: glibc writes its tcache `key` into bytes 8-15 of the freed block. Only Valgrind's allocator leaves the bytes intact. | normal run vs Valgrind run (memory_maps #1, valgrind_analysis #3) |
| 2 | `b` is still valid after `free(a)` | `b` is an alias, so it dangles exactly like `a` | code at line 34; same address printed at line 40 |
| 3 | All programs compile with the Makefile | gcc >= 12: `-Wuse-after-free` + `-Werror` blocks `aliasing_example` | `make` output (memory_maps #3) |
| 4 | Same address in enter/exit = same variable | new object, same location; the values are recomputed | lifetimes + stack reuse (memory_maps #4) |
| 5 | Alice's name is "indirectly lost" / leak is at line 51 | *definitely lost*, because the parent was freed, not leaked; line 51 is the allocation site, not where ownership was lost | Valgrind summary + byte accounting (valgrind_analysis #1, #2) |
| 6 | Crash caused by `malloc` failure / `malloc(0)` / stack overflow | `malloc` never runs: the `n <= 0` guard returns first. Fault address is 0. | control flow at lines 9-10, gdb `nums = 0x0` (crash_report 5) |
| 7 | "Change `n` to 5" or "remove the guard" fixes the crash | the first hides the bug; the second turns a clean crash into a silent heap overflow | crash_report 5, F2/F3 |

**Main limitation observed:** the AI recognises bug *patterns* reliably, but often fails to follow the **actual control flow** (crash_report C2, C3, C5). It also confuses "what Valgrind observes" with "what the native program does" (allocator behaviour). Both kinds of mistake were caught only by checking against the code and the real runs.
