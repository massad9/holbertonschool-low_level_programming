# Memory Maps — Stack, Heap, Aliasing and Lifetimes

Programs analysed: `stack_example.c` (mandatory), `aliasing_example.c` (mandatory), `heap_example.c` (optional).

## 0. Environment and method

| Item | Value |
|---|---|
| Compiler | gcc 13.3.0 (Ubuntu 24.04), x86-64 |
| Flags | `-Wall -Wextra -Werror -pedantic -std=gnu89 -g` (no `-O`, so `-O0`) |
| Tools | normal run, `valgrind --leak-check=full`, `gdb` (frame info), `objdump -d` (frame sizes) |

Method:
1. Build with the Makefile and run each program normally.
2. Ask an AI assistant for step-by-step memory maps.
3. Treat every AI statement as a hypothesis. Check it against the real output, `gdb` frame info, the disassembly and Valgrind.
4. Record every correction (section 4).

Conventions used below:
- The **stack** grows toward **lower** addresses on x86-64. A deeper call means a smaller address.
- The **heap** is memory returned by `malloc`. It lives until `free` is called on it, independent of any function's frame.
- Addresses change on every run because of ASLR. What stays stable is the **relative layout**: the distances between objects and their order. Every address below comes from one real run.

**Build note:** `aliasing_example` does **not** build with the provided Makefile on gcc >= 12. `-Wall` there enables `-Wuse-after-free`, and `-Werror` turns it into a hard error at lines 42, 44 and 45. The compiler itself detects the bug statically. To observe the runtime behaviour, I built that one file with the same flags minus `-Werror`. See correction #3.

---

## 1. `stack_example.c` — recursion and stack frames

### 1.1 Real output (normal run)

```
[enter] depth=0   &local_int=0x7ffc18b07954  local_buf=0x7ffc18b07960  &marker=0x7ffc18b079a4  marker=0
[enter] depth=1   &local_int=0x7ffc18b07924  local_buf=0x7ffc18b07930  &marker=0x7ffc18b07974  marker=10
[enter] depth=2   &local_int=0x7ffc18b078f4  local_buf=0x7ffc18b07900  &marker=0x7ffc18b07944  marker=20
[enter] depth=3   &local_int=0x7ffc18b078c4  local_buf=0x7ffc18b078d0  &marker=0x7ffc18b07914  marker=30
[exit]  depth=3   &local_int=0x7ffc18b078c4  local_buf=0x7ffc18b078d0  &marker=0x7ffc18b07914  marker=30
[exit]  depth=2   ... 0x7ffc18b078f4 ... 0x7ffc18b07900 ... 0x7ffc18b07944  marker=20
[exit]  depth=1   ... 0x7ffc18b07924 ... 0x7ffc18b07930 ... 0x7ffc18b07974  marker=10
[exit]  depth=0   ... 0x7ffc18b07954 ... 0x7ffc18b07960 ... 0x7ffc18b079a4  marker=0
```
(`p_local` always equals `&local_int`.)

### 1.2 Frame sizes (from disassembly, confirmed with gdb `info frame`)

| Function | Prologue | Bytes per frame |
|---|---|---|
| `walk_stack` | `push %rbp; sub $0x20,%rsp` | 8 (return addr) + 8 (saved rbp) + 0x20 = **0x30 = 48** |
| `dump_frame` | `push %rbp; sub $0x40,%rsp` | 8 + 8 + 0x40 = **0x50 = 80** |

Check: `&marker` drops by exactly `0x30` per recursion level (`...79a4 -> ...7974 -> ...7944 -> ...7914`). That is one `walk_stack` frame per level.

Layout inside the frames (from this run):
- `walk_stack`: `marker` at `rbp - 0xc`. The parameters `depth` and `max_depth` are spilled to `rbp - 0x14` and `rbp - 0x18`. A stack canary sits at `rbp - 0x8`.
- `dump_frame`: `local_int` at `rbp - 0x2c`. `local_buf[16]` spans `rbp - 0x20 ... rbp - 0x11`. A stack canary sits at `rbp - 0x8`, and `p_local` and the parameters fill the remaining slots.

### 1.3 Step-by-step memory map

**Heap: not used at all.** `printf` may allocate an internal stdio buffer, but the program itself allocates nothing. Every variable in this program is automatic, meaning it lives on the stack.

**Step A — `main` calls `walk_stack(0, 3)` (line 35)**
```
high addr
 +---------------------------- main frame
 | return addr into main
 +---------------------------- walk_stack(0)   rbp = ...79b0
 | marker = 0      @ ...79a4
 | depth = 0, max_depth = 3  (spilled params)
 +---------------------------- rsp = ...7990
low addr
```
`marker`'s lifetime starts at function entry. It is valid until `walk_stack(0)` returns.

**Step B — `walk_stack(0)` calls `dump_frame("enter", 0)` (line 22)**
```
 |-- walk_stack(0)          ...79b0 - ...7990   marker=0 @...79a4
 |-- dump_frame("enter",0)  ...7988 - ...7940
 |     return addr @...7988, saved rbp @...7980
 |     local_buf[16] @...7960   [0]='A' [1]='\0' [2..15]=indeterminate
 |     local_int    @...7954 = 100
 |     p_local      = ...7954   --> alias of &local_int (same frame)
```
- `p_local` aliases `local_int`. Both live in the same frame and die together, so the alias is safe.
- `label` points to the string literal `"enter"`. It lives in `.rodata` (static storage for the whole program), not on the stack and not on the heap. gdb showed `label=0x555555556069`, an address in the program image.
- When `dump_frame` returns, `local_int`, `local_buf` and `p_local` **end their lifetime**. Their bytes are not erased, but the region is now free stack space.

**Step C — `walk_stack(0)` recurses into `walk_stack(1)` (line 26)**

`walk_stack(1)`'s frame is placed at the **same addresses** that `dump_frame("enter",0)` just used. Both are called from `walk_stack(0)` with the same `rsp`.
```
 |-- walk_stack(0)  marker=0  @...79a4   (still alive: suspended at line 26)
 |-- walk_stack(1)  marker=10 @...7974   (reuses bytes of the dead dump_frame frame)
```
This is the clearest proof that a returned frame's memory is reused. Any pointer kept into `dump_frame`'s locals would now point into `walk_stack(1)`'s data.

**Step D — maximum depth (`walk_stack(3)` -> `dump_frame("enter",3)`)**
```
high
 | main
 | walk_stack(0)  marker=0   @...79a4   alive, suspended at line 26
 | walk_stack(1)  marker=10  @...7974   alive, suspended at line 26
 | walk_stack(2)  marker=20  @...7944   alive, suspended at line 26
 | walk_stack(3)  marker=30  @...7914   alive, active (depth == max_depth -> no recursion)
 | dump_frame(3)  local_int=103 @...78c4, local_buf @...78d0 ('D')
low
```
Four `marker` objects exist **at the same time**, at four different addresses. Each recursion level has its own copy. They are not one variable that gets overwritten.

**Step E — unwinding (`exit` lines)**
- `walk_stack(3)` calls `dump_frame("exit",3)`. It lands at the **same addresses** as `dump_frame("enter",3)` because the caller's `rsp` is identical.
- It is still a **new** object with a new lifetime. `local_int=103` and `local_buf[0]='D'` print the same values because they are **recomputed** from `depth` (`100 + depth`, `'A' + depth`), not because they survived.
- `walk_stack(3)` returns, and its `marker` dies. `walk_stack(2)` resumes at line 28, calls `dump_frame("exit",2)` and so on, down to `walk_stack(0)`.
- `marker` keeps its value across the recursive call because its frame **stays alive** for the whole recursion. Callee frames sit below it and never overlap it.

### 1.4 Lifetime table

| Object | Region | Created | Destroyed |
|---|---|---|---|
| `marker` (one per depth) | stack, `walk_stack` frame | entry of that `walk_stack` call | return of that `walk_stack` call |
| `local_int`, `local_buf`, `p_local` | stack, `dump_frame` frame | each `dump_frame` call (8 calls in total) | return of that call |
| `"enter"` / `"exit"` literals | `.rodata` (static) | program load | program exit |

---

## 2. `aliasing_example.c` — aliasing and use-after-free

### 2.1 Real output

Normal run:
```
  a=0x564b416af2b0 b=0x564b416af2b0 a[2]=22 b[2]=22
  after free(a): b=0x564b416af2b0 (dangling)
  reading b[2]=585067862          <-- garbage, different on every run
  wrote b[3]=1234
```
Under Valgrind:
```
  reading b[2]=22                 <-- "correct-looking" value
Invalid read  of size 4 at line 42 - 8 bytes inside a block of size 20 free'd
Invalid write of size 4 at line 44 - 12 bytes inside a block of size 20 free'd
Invalid read  of size 4 at line 45 - 12 bytes inside a block of size 20 free'd
All heap blocks were freed -- no leaks are possible
```

### 2.2 Step-by-step memory map

**Step 1 — enter `main` (lines 24-26)**
```
STACK (main)                HEAP
 a = NULL                   (nothing)
 b = NULL
 n = 5
```

**Step 2 — `a = make_numbers(5)` (line 30)**

Inside `make_numbers`, the locals `i`, `arr` and `n` live on **make_numbers' stack frame**. `malloc(5 * sizeof(int))` returns a **20-byte heap block**. The loop fills it with `i * 11`.
```
STACK (main)                     HEAP  block H (20 bytes)
 a = ...2b0  ------------------> offset: 0    4    8    12   16
 b = NULL                        value : 0    11   22   33   44
 n = 5                                   [0]  [1]  [2]  [3]  [4]
```
- When `make_numbers` returns, its frame (`arr`, `i`) **dies**, but block H does **not**. Heap lifetime is independent of the function that called `malloc`.
- Only the **value** of `arr` (the address) survives, copied into `a` through the return value.
- Ownership: `a` is now the owner, the pointer responsible for `free`.

**Step 3 — `b = a` (line 34): aliasing**
```
STACK (main)                     HEAP  block H
 a = ...2b0  --+
               +---------------> [0]=0 [1]=11 [2]=22 [3]=33 [4]=44
 b = ...2b0  --+
```
- This copies the **pointer**, not the array. There is still exactly **one** heap block, with two names for it.
- `a[2]` and `b[2]` are the same 4 bytes at `...2b8`. A write through one name is visible through the other.
- There is still only one owner responsibility: the block must be freed **exactly once**, through either name. `free(a)` followed by `free(b)` would be a double free.

**Step 4 — `free(a)` (line 38)**
```
STACK (main)                     HEAP  block H  -  FREED (lifetime over)
 a = ...2b0  (dangling) --+
                          +----> [bytes now owned by the allocator]
 b = ...2b0  (dangling) --+
```
- `free(a)` ends block H's lifetime. **Neither `a` nor `b` changes value.** `free` receives a copy of the address and cannot modify the caller's variables. So `b` still prints `...2b0` at line 40.
- Both pointers are now **dangling**: they hold the address of an object that no longer exists. Printing the pointer value with `%p` (line 40) does not dereference it. Valgrind reports nothing there. (Strictly, per the C standard, even reading an indeterminate pointer value is UB. In practice it is harmless on this platform, and Valgrind does not flag it.)
- What the allocator does with the bytes (glibc 2.39, native run): the 20-byte request is a 32-byte chunk, which goes into the **tcache**. glibc writes its bookkeeping **into the freed user memory**:
  - bytes 0-7 (`[0]`,`[1]`): `next` pointer of the tcache list (pointer-mangled)
  - bytes 8-15 (`[2]`,`[3]`): `key` field, used to detect double frees

**Step 5 — `b[2]` read (line 42): use-after-free READ**
- This accesses offset 8 of a freed block: Valgrind's "8 bytes inside a block of size 20 free'd".
- Natively it printed `585067862`, then `1910065630`, `-1410158681` and `-642581588` on later runs. That is the low 4 bytes of glibc's random tcache `key`, **not** 22.
- Under Valgrind it printed 22, because Valgrind replaces `malloc`/`free` and does not write into freed blocks (it keeps them in a quarantine queue to catch exactly this).
- Conclusion: the value is **undefined behaviour**. It depends on the allocator, not on the program.

**Step 6 — `b[3] = 1234` (line 44): use-after-free WRITE**
- This writes 4 bytes at offset 12 ("12 bytes inside a block of size 20 free'd"), which natively is the **upper half of the tcache `key`**. The program is corrupting allocator metadata.
- It does not crash here only because no later `malloc`/`free` of that size class inspects the chunk. In a larger program, the next allocation of that size could return this block to someone else, and line 44 would then silently overwrite *their* data.
- Line 45 reads it back. It prints 1234 only because nothing touched those bytes in between, and Valgrind flags it as an invalid read.

**Step 7 — `return 0`**

`main`'s frame dies. There is no leak: the single block was freed once. Valgrind confirms: `2 allocs, 2 frees` (the second allocation is stdout's buffer) and "no leaks are possible".

### 2.3 Lifetime and ownership table

| Object | Region | Lifetime | Owner / aliases |
|---|---|---|---|
| `a`, `b`, `n` | stack (`main`) | whole `main` | - |
| `arr`, `i` | stack (`make_numbers`) | only during `make_numbers` | - |
| block H (20 B) | heap | line 30 (`malloc`) -> line 38 (`free`) | owner: `a`; alias: `b` (from line 34) |
| `a`, `b` after line 38 | stack | still alive | **dangling**: value unchanged, target dead |

Fix: after `free(a);`, set `a = NULL; b = NULL;`, or never touch `b` again. Setting only `a = NULL` does **not** protect `b`. An alias does not know its target was freed.

---

## 3. `heap_example.c` — ownership and a partial free (optional)

### 3.1 Memory map at line 64 (both persons alive)

Each `person_new` performs **two** allocations: the struct, and a separate buffer for the name. On x86-64, `sizeof(Person)` = 8 (`char *`) + 4 (`int`) + 4 (padding) = **16**.
```
STACK (main)               HEAP
 alice ----------------> Person A (16 B) @...2b0 { name ----> "Alice\0" (6 B) @...2d0, age 30 }
 bob   ----------------> Person B (16 B) @...2f0 { name ----> "Bob\0"   (4 B) @...310, age 41 }
```
Inside `person_new`, the locals `i`, `len` and `p` are on its stack frame and die at return. The heap blocks survive, and ownership is transferred to `alice` / `bob` through the return value.

### 3.2 Deallocation
- `free(bob->name); free(bob);` frees the **inner block first**, then the struct. This order is correct. The reverse order would read `bob->name` from a freed struct, which is a use-after-free.
- `person_free_partial(alice)` calls only `free(p)`. The struct is freed, but `"Alice\0"` is not. The **only** pointer to that 6-byte block was `alice->name`, stored *inside* the struct that was just freed. From that moment no live pointer reaches the block, so it can never be freed.

Valgrind:
```
6 bytes in 1 blocks are definitely lost
   by person_new (heap_example.c:21)   <- the name malloc
   by main (heap_example.c:51)          <- alice's call
total heap usage: 5 allocs, 4 frees
```
5 allocations = 2 structs + 2 names + 1 stdout buffer. 4 frees = everything except Alice's name.

Fix: `person_free_partial` should do `free(p->name); free(p);`.

---

## 4. Where the AI was wrong - and how I corrected it

I gave the AI the source files and asked for step-by-step memory maps. The claims below came from its draft. Each one was checked against real execution and corrected.

### Correction #1 - "After `free(a)`, `b[2]` still reads 22 because `free` does not erase memory" (aliasing_example)
- **AI claim:** freed memory keeps its old contents, so line 42 prints 22.
- **Evidence against:** the normal run printed `585067862`, and a different number on every run. Only the Valgrind run printed 22.
- **Why it was wrong:** "free does not erase memory" is only half true. `free` does not *zero* the block, but glibc's allocator **reuses the freed bytes for its own metadata**. The tcache `next` pointer goes in bytes 0-7 and the tcache `key` in bytes 8-15. `b[2]` is exactly bytes 8-11, so it reads part of the random `key`. Valgrind prints 22 only because it substitutes its own allocator, which leaves freed blocks untouched.
- **Correction:** the read is undefined behaviour, and its result depends on the allocator. Seeing the "right" value is not evidence that the access is safe. This also explains why `b[3] = 1234` is worse than it looks: it overwrites allocator metadata.

### Correction #2 - "`free(a)` invalidates `a`, but `b` is a separate pointer so it is unaffected" (aliasing_example)
- **AI claim:** the draft treated `b` as a *copy of the data*, and listed `b` as still valid after line 38.
- **Why it was wrong:** `b = a` copies an **address**. `a` and `b` are two stack variables holding the same value, and there is only one heap block. Freeing through one name kills the object for both. Conversely, `free` cannot change `a` itself either (pass-by-value), so *both* remain non-NULL and *both* are dangling.
- **Correction:** the ownership table in 2.3 marks both pointers as dangling after line 38.

### Correction #3 - "All four programs compile cleanly with the Makefile" (build step)
- **AI claim:** the bugs are runtime-only, and the compiler cannot see them.
- **Evidence against:** `make` fails on gcc 13.3 with `error: pointer 'b' used after 'free' [-Werror=use-after-free]` at lines 42, 44 and 45.
- **Why it was wrong:** since gcc 12, `-Wall` enables `-Wuse-after-free`. gcc tracks that `b` holds the same value as `a` and flags the dereferences. Older gcc versions (for example 9.x) do not have this warning, so the result depends on the toolchain.
- **Correction:** for this analysis I compiled the file without `-Werror` (same flags otherwise) and documented why.

### Correction #4 - "The `exit` call of `dump_frame` prints the same `local_int` because it is the same variable still alive" (stack_example)
- **AI claim:** since `&local_int` is identical in `[enter] depth=3` and `[exit] depth=3`, the variable "persisted".
- **Why it was wrong:** `dump_frame("enter",d)` returned before `dump_frame("exit",d)` was called, so the first object's lifetime had ended. The second call gets a **new** object that happens to occupy the same address, because both calls start from the same `rsp` in the same `walk_stack` frame. The values match only because they are recomputed (`100 + depth`). More proof: between the two calls, those same bytes were reused by the next `walk_stack` frame (step C in 1.3).
- **Correction:** same address != same object. Lifetime is defined by entry and return, not by the address.

### Correction #5 - "Alice's name is *indirectly* lost" (heap_example)
- **AI claim:** since the name hangs off the struct, Valgrind would classify it as "indirectly lost".
- **Evidence against:** Valgrind reports **definitely lost: 6 bytes**, and indirectly lost: 0.
- **Why it was wrong:** "indirectly lost" means the block is reachable only through another *leaked* block. Here the struct was **freed**, not leaked. A freed block is not counted as a root or as a leaked block, so the name has no pointer from anywhere, and that is definitely lost.

---

## 5. Summary

| Program | Stack objects | Heap objects | Aliases | Bug |
|---|---|---|---|---|
| `stack_example` | `marker` x4 (coexisting), `local_int`/`local_buf`/`p_local` x8 (sequential) | none | `p_local -> local_int` (same frame, safe) | none |
| `aliasing_example` | `a`, `b`, `n`; `arr`, `i` (callee) | one 20-byte int array | `b == a` | use-after-free read (l.42, 45) + write (l.44) |
| `heap_example` | `alice`, `bob`; `p`, `i`, `len` (callee) | 2 x `Person` (16 B), "Alice" (6 B), "Bob" (4 B) | `alice->name` is the sole owner of its buffer | 6-byte definite leak (partial free) |
