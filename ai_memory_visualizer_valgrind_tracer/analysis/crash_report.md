# Crash Report — `crash_example.c`

## 1. Summary

| Field | Value |
|---|---|
| Program | `crash_example` (built with the provided Makefile, compiles cleanly) |
| Signal | `SIGSEGV` (signal 11), shell exit status 139 = 128 + 11 |
| Faulting line | `crash_example.c:32` -> `nums[0] = 42;` |
| Faulting instruction | `movl $0x2a,(%rax)` with `rax = 0x0` |
| Faulting address | `0x0` |
| Access type | **write** of 4 bytes (one `int`) |
| Memory region | **neither stack nor heap**: address 0 is unmapped. The *pointer* `nums` lives on the stack. The heap block it was supposed to point to was never allocated. |
| UB category | **NULL pointer dereference** (C standard: undefined behaviour; CERT C EXP34-C "Do not dereference null pointers"), caused by an **unchecked return value** (CERT C ERR33-C / MEM32-C) |
| Deterministic? | **Yes.** Every run takes the same path and writes to the same address 0. |

## 2. Description of the crash

Output in a terminal:
```
crash_example: deterministic NULL dereference (segmentation fault)
  requesting n=0
Segmentation fault (core dumped)
```
The line `  nums[0]=...` is never printed. Execution never gets past line 32.

Evidence (gathered once, to confirm the reasoning below):

```
gdb:     Program received signal SIGSEGV
         0x000055555555528a in main () at crash_example.c:32
         32          nums[0] = 42;
         p nums                     -> (int *) 0x0
         p n                        -> 0
         x/i $pc                    -> movl $0x2a,(%rax)
         $_siginfo...si_addr        -> 0x0

valgrind: Invalid write of size 4
             at main (crash_example.c:32)
          Address 0x0 is not stack'd, malloc'd or (recently) free'd
          Process terminating with default action of signal 11 (SIGSEGV)
          Access not within mapped region at address 0x0
```

## 3. Root cause: full causal chain

The crash can be predicted by reading the code alone. No run is needed.

**Step 1 — `main`, line 25:** `int n = 0;`
`n` is a local variable on `main`'s stack frame, and its value is 0.

**Step 2 — line 30:** `nums = allocate_numbers(n);`
`n` is passed **by value**. Inside `allocate_numbers`, the parameter `n` is a copy on the callee's stack frame, also 0.

**Step 3 — `allocate_numbers`, lines 9-10:**
```c
if (n <= 0)
    return NULL;
```
`0 <= 0` is true, so the function returns `NULL` **before** line 12. `malloc` is **never called**, and **no heap memory is allocated**. (Valgrind confirms this: the only heap allocation in the whole run is the 4096-byte stdout buffer.) The guard is correct defensive code. The function reports "no array" through its return value.

**Step 4 — line 30 (assignment):** `nums` (a stack variable in `main`) receives the value `NULL`. In gdb: `nums = (int *) 0x0`.

**Step 5 — missing check:** `main` never tests `nums` before using it. Compare `aliasing_example.c`, which does `if (!a) return 1;`. This omission is the **actual bug**: the caller ignores the function's documented failure value.

**Step 6 — line 32:** `nums[0] = 42;` means `*(nums + 0) = 42`, which means "store the 4-byte value 42 at address 0".
The compiler emits exactly that, with no check:
```
1286:  mov  -0x8(%rbp),%rax     ; load nums (from main's stack frame) -> rax = 0
128a:  movl $0x2a,(%rax)        ; write 42 to address in rax -> address 0  <-- fault
```

**Step 7 — hardware and OS:** the CPU translates virtual address 0 through the page tables. The page containing address 0 is **not mapped**. Linux deliberately refuses to map anything below `vm.mmap_min_addr` (4096 on this machine), precisely so that NULL dereferences always fault. The MMU raises a page fault. The kernel finds no valid mapping for the address and delivers `SIGSEGV` to the process. The default action of `SIGSEGV` terminates the process (and dumps core if enabled).

**In one sentence:** `n == 0` -> `allocate_numbers` returns `NULL` without allocating -> `main` stores `NULL` in `nums` without checking it -> line 32 writes through `NULL` -> the write targets the unmapped page at address 0 -> the MMU faults -> the kernel sends `SIGSEGV`.

## 4. Why this memory access is invalid

- **At the language level:** `NULL` is a pointer value that is guaranteed **not to point to any object**. Dereferencing it (`*nums`, `nums[0]`) accesses an object that does not exist. That is undefined behaviour (C standard, unary `*` operator: behaviour is undefined if the pointer has an invalid value, and a null pointer is listed as one).
- **At the memory level:** there is no object anywhere. There is no stack object at address 0, and no heap block, because `malloc` never ran. Valgrind says exactly this: "Address 0x0 is **not stack'd, malloc'd or (recently) free'd**". This differs from the use-after-free in `aliasing_example.c`, where the memory *had been* a valid heap block and its lifetime had ended. Here the object's lifetime **never started**.
- **At the OS level:** the access is a **write** to a virtual page with no mapping. With no mapping, there are no permissions, so the access cannot succeed.

### Stack vs heap involvement

| Object | Region | State at line 32 |
|---|---|---|
| `n` (in `main`) | stack | alive, value 0 |
| `nums` (in `main`) | stack | alive, value `NULL` (valid pointer variable holding an invalid-to-dereference value) |
| `arr`, `i`, `n` (in `allocate_numbers`) | stack (callee frame) | dead. The frame was destroyed when the function returned. |
| the `int` array | heap | **never existed**: `malloc` was never called |
| target of the write | address 0 | unmapped page, not part of the stack or the heap |

So the faulting access involves a **stack variable** (the pointer that is read) and **no heap memory at all**. The program wanted heap memory, but none was allocated.

### Why it is deterministic

Nothing in the chain depends on runtime state: `n` is a constant 0, the branch is always taken, `NULL` is always 0 on this platform, and page 0 is never mapped. ASLR moves the stack, heap and code, but it never maps address 0. Unlike the use-after-free in `aliasing_example.c`, whose outcome depends on the allocator, this crash happens on every run at the same instruction.

### Side effects visible in Valgrind

- `still reachable: 4,096 bytes in 1 blocks`, `1 allocs, 0 frees`: this is stdout's buffer, allocated by the first `printf`. It is never freed because the process is killed by the signal before `exit()` runs its cleanup. This is a consequence of the crash, not a separate bug.
- Line 36 `free(nums)` is never reached. Even if it were, `free(NULL)` is defined as a no-op, so it would not be a second error.

## 5. Critique of AI-proposed causes and fixes

I gave the source code and the error to an AI assistant and asked for possible causes and fixes. Evaluation of each proposal:

### Proposed causes

| # | AI claim | Verdict | Reasoning |
|---|---|---|---|
| C1 | "NULL pointer dereference at line 32 because `allocate_numbers(0)` returns NULL" | **Correct** | Matches the code path (lines 9-10) and gdb (`nums = 0x0`, fault address `0x0`). |
| C2 | "`malloc` failed and returned NULL" | **Incorrect** | `malloc` is **never called**. The `n <= 0` guard returns first. Valgrind shows no allocation from `allocate_numbers`, and the only heap block is stdout's buffer. The AI pattern-matched "NULL from an allocation function" to "malloc failure" without following the branch. |
| C3 | "`malloc(0)` returned a zero-size block and writing to it overflows" | **Incorrect** | Same mistake: line 12 is unreachable for `n = 0`. Also, if it *had* happened, `malloc(0)` on glibc returns a valid unique pointer. Writing to it would be a heap buffer overflow that usually does **not** crash immediately, and Valgrind would report "0 bytes after a block of size 0", not "Address 0x0". |
| C4 | "Stack overflow" (suggested because Valgrind prints the `--main-stacksize` hint) | **Incorrect** | That text is a generic hint Valgrind prints for every SIGSEGV. There is no recursion and no large local array, and the faulting address is 0, not near the stack limit. The report itself says "Access not within mapped region at address **0x0**". |
| C5 | "The crash happens in `allocate_numbers`" | **Incorrect** | `allocate_numbers` runs and returns correctly. Returning NULL is its documented behaviour. The backtrace has a single frame, `main () at crash_example.c:32`. The defect is in the **caller**. |
| C6 | "The output `requesting n=0` proves execution reached line 30" | **Partially wrong** | It is true in a terminal, where stdout is line-buffered. When stdout is redirected to a file or pipe, it is fully buffered, and the crash kills the process before the buffer is flushed, so **nothing is printed at all** (observed when running through a pipe). Printed output is not reliable evidence of how far a crashing program got. gdb's backtrace is. |

### Proposed fixes

| # | AI fix | Verdict | Reasoning |
|---|---|---|---|
| F1 | Check the return value: `if (!nums) { fprintf(stderr, ...); return 1; }` | **Correct, addresses the root cause** | The caller honours the function's failure contract. Works for both `n <= 0` and a real `malloc` failure. |
| F2 | Change `n` to a positive value (`n = 5`) | **Hides the bug** | It removes this trigger, but `main` still dereferences an unchecked pointer. It would crash again if `malloc` ever failed or `n` came from input. It treats the symptom. |
| F3 | Remove the `n <= 0` guard in `allocate_numbers` so it always calls `malloc` | **Incorrect / harmful** | `malloc(0)` may return NULL or a unique pointer to **zero usable bytes**. `nums[0] = 42` would then be a heap overflow: silent memory corruption instead of a clean crash. It turns a deterministic failure into a nondeterministic one. |
| F4 | Use `calloc` instead of `malloc` | **Irrelevant** | `calloc` zero-initialises memory, but the allocation is never reached. It changes nothing on this path. |
| F5 | "Add `nums = NULL` after `free`" | **Good habit, unrelated** | It prevents dangling pointers (relevant to `aliasing_example.c`), but has nothing to do with this crash, which occurs before `free`. |

The general weakness in the AI output: it recognised the *pattern* ("NULL + segfault") correctly, but several suggestions did not follow the actual control flow (C2, C3, C5) or took Valgrind's generic text literally (C4). Each claim had to be checked against the branch at line 9 and the gdb/Valgrind evidence.

## 6. Suggested fix (optional — clearly labelled, code not modified)

> **SUGGESTED FIX (not applied):**
> ```c
> nums = allocate_numbers(n);
> if (nums == NULL)
> {
>     fprintf(stderr, "allocate_numbers(%d) failed: no array\n", n);
>     return 1;
> }
> nums[0] = 42;
> ```
> Rationale: every function that can return NULL defines a failure contract, and the caller must check it before dereferencing (CERT C ERR33-C, EXP34-C). The guard inside `allocate_numbers` is correct and should stay.
