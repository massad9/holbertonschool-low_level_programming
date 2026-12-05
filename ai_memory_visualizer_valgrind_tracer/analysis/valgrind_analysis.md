# Valgrind Analysis

Programs analysed: `heap_example.c` and `aliasing_example.c` (mandatory). `stack_example.c` is included as a clean control run.

## 0. How Valgrind was run

```
valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes -s ./<program>
```

| Flag | Why |
|---|---|
| `--leak-check=full` | list every leaked block with the stack trace of its `malloc` |
| `--show-leak-kinds=all` | also show "indirectly lost", "possibly lost" and "still reachable" blocks, so nothing is hidden |
| `--track-origins=yes` | if a "use of uninitialised value" error appears, show where the value came from |
| `-s` | print the error list again at the end, grouped by context, with counts |

Toolchain: Valgrind 3.22.0, gcc 13.3.0, glibc 2.39, x86-64. Built with `-g`, so Valgrind can map addresses to `file:line`.

Note: on gcc 13 the provided Makefile refuses to build `aliasing_example` (`-Wall` enables `-Wuse-after-free`, and `-Werror` makes it fatal). It was compiled with the same flags minus `-Werror` to run it under Valgrind. See `memory_maps.md`, correction #3.

### How to read a Memcheck report

Every heap error report answers three questions:
1. **What** access failed, and where in the code: `Invalid read/write of size N at <function> (file:line)`.
2. **Which** object it touched: `Address X is K bytes inside a block of size S free'd/alloc'd`.
3. **The history** of that object: where it was freed (`free'd at`) and where it was allocated (`Block was alloc'd at`).

So each report links the faulty line to one specific heap object and its lifetime. This document follows that structure for every issue.

---

## 1. Summary of all issues

| # | Program | Valgrind classification | Line | Object involved | Precise diagnosis |
|---|---|---|---|---|---|
| 1 | heap_example | `definitely lost: 6 bytes in 1 blocks` | alloc at 21 (call from 51), ownership lost at 69 / 41 | `"Alice\0"` buffer (6 B) | **leak due to lost ownership**: the only pointer to the block was stored inside a struct that was freed |
| 2 | aliasing_example | `Invalid read of size 4` | 42 | `int[5]` block (20 B), offset 8 = `b[2]` | **use-after-free read through an alias** |
| 3 | aliasing_example | `Invalid write of size 4` | 44 | same block, offset 12 = `b[3]` | **use-after-free write through an alias** |
| 4 | aliasing_example | `Invalid read of size 4` | 45 | same block, offset 12 = `b[3]` | **use-after-free read** of the value written in #3 |
| - | all three | use of uninitialised values | - | - | **none reported** (see section 4) |
| - | stack_example | - | - | - | **0 errors, 0 leaks** (control) |

---

## 2. `heap_example.c`

### 2.1 Raw evidence

```
HEAP SUMMARY:
    in use at exit: 6 bytes in 1 blocks
  total heap usage: 5 allocs, 4 frees, 4,138 bytes allocated

6 bytes in 1 blocks are definitely lost in loss record 1 of 1
   at 0x4846828: malloc (vgpreload_memcheck-amd64-linux.so)
   by 0x109211: person_new (heap_example.c:21)
   by 0x1092FA: main (heap_example.c:51)

LEAK SUMMARY:
   definitely lost: 6 bytes in 1 blocks
   indirectly lost: 0 bytes in 0 blocks
     possibly lost: 0 bytes in 0 blocks
   still reachable: 0 bytes in 0 blocks
ERROR SUMMARY: 1 errors from 1 contexts
```

### 2.2 Accounting: checking the summary numbers by hand

| Allocation | Line | Size | Freed? |
|---|---|---|---|
| `Person` for Alice | 14 (call from 51) | 16 B | yes, line 41 via `person_free_partial` (line 69) |
| `name` "Alice\0" | 21 (call from 51) | 6 B (`len` 5 + 1) | **no** |
| `Person` for Bob | 14 (call from 52) | 16 B | yes, line 67 |
| `name` "Bob\0" | 21 (call from 52) | 4 B | yes, line 66 |
| stdout buffer (glibc, first `printf`) | - | 4096 B | yes, at exit |
| **Total** | | **16+6+16+4+4096 = 4138 B**, 5 allocs | **4 frees** |

This matches Valgrind exactly: 5 allocs, 4 frees, 4,138 bytes, and 6 bytes in use at exit. `sizeof(Person)` = 16 because of 8 bytes `char *`, 4 bytes `int` and 4 bytes of padding.

### 2.3 Issue #1: leak due to lost ownership

- **Type:** memory leak, category *definitely lost*.
- **Object:** the 6-byte heap block holding `"Alice\0"`, allocated by `malloc(len + 1)` at line 21 during the call `person_new("Alice", 30)` at line 51. The stack trace in the report is the **allocation** site, not the place where the leak happens. Valgrind cannot know when a pointer was lost, only where the unreachable block came from.
- **Lifetime and ownership chain:**
  1. Line 21: the block is created. Its only reference is `p->name`, a field **inside** the `Person` heap block.
  2. Line 33: `p` is returned. Ownership of both blocks passes to `alice` in `main`, so `alice -> Person -> name buffer`.
  3. Line 69 -> 41: `person_free_partial(alice)` calls `free(p)` only. The `Person` block's lifetime ends, and with it the **only** storage that held the address of the name buffer.
  4. From then on no pointer anywhere (stack, globals, registers, live heap blocks) contains that address. The block is still allocated, but nothing can ever reach or free it.
- **Why "definitely lost" and not "indirectly lost":** at exit, Memcheck scans the roots (stack, registers, globals) and every *still allocated* block for pointers. "Indirectly lost" means the block is pointed to only by another *leaked* block. Here the pointing block (`Person`) was **freed**, not leaked. Freed blocks are not scanned, so there is no pointer to the name at all, and that is *definitely lost*.
- **Why Bob does not leak:** lines 66-67 free the inner block first, then the outer one. Freeing in the opposite order would make `bob->name` a read from a freed struct (use-after-free).
- **Fix (not required):** `person_free_partial` should do `free(p->name); free(p);`.

Note: the early-exit path (lines 54-61) has the same bug. If only one `person_new` failed, the successful person's name would leak too. That path did not run, so Valgrind could not report it. Valgrind only sees **executed** paths.

---

## 3. `aliasing_example.c`

### 3.1 Memory state that all three errors share

```
line 30  a = make_numbers(5)   -> heap block H, 20 bytes @0x4a7f080
                                  [0]=0 [1]=11 [2]=22 [3]=33 [4]=44
line 34  b = a                 -> b is an alias: same address, same block, NOT a copy
line 38  free(a)               -> H's lifetime ends. a and b keep the value 0x4a7f080
                                  (free gets a copy of the pointer and cannot change a or b)
                                  -> both a and b are dangling pointers
```

Valgrind reports the block as "size 20" (5 x `sizeof(int)`), and reports the same two history stacks for every error:
- `free'd at ... main (aliasing_example.c:38)`: the end of the lifetime.
- `alloc'd at ... make_numbers (aliasing_example.c:12) by main (aliasing_example.c:30)`: the creation.

The block was allocated inside `make_numbers`, but it outlived that function's frame. Heap lifetime is controlled only by `malloc`/`free`.

### 3.2 Issue #2: line 42, `Invalid read of size 4`

```
Invalid read of size 4
   at 0x1092F5: main (aliasing_example.c:42)
 Address 0x4a7f088 is 8 bytes inside a block of size 20 free'd
```
- **Type:** use-after-free (read).
- **Object:** block H, offset 8. `0x4a7f088 - 0x4a7f080 = 8`, and `8 / sizeof(int) = 2`, so this is `b[2]`. Size 4 = one `int`.
- **Misuse:** `b` is an alias of `a`. Freeing through `a` ended the lifetime of the object that `b` points to. Dereferencing `b` reads memory that the program no longer owns.
- **What value came back:** under Valgrind, 22, because Valgrind's replacement allocator does not reuse or overwrite freed blocks immediately (it keeps them in a "freed blocks queue" so that this kind of access can be detected). In a **normal run** the same line printed random numbers (`585067862`, `1910065630`, ...). glibc's tcache stores its `key` field in bytes 8-15 of a freed chunk, which is exactly `b[2]`-`b[3]`. The read is undefined behaviour, and its result depends on the allocator.

### 3.3 Issue #3: line 44, `Invalid write of size 4`

```
Invalid write of size 4
   at 0x109315: main (aliasing_example.c:44)
 Address 0x4a7f08c is 12 bytes inside a block of size 20 free'd
```
- **Type:** use-after-free (write). This is more dangerous than a read.
- **Object:** block H, offset 12 -> `b[3]`.
- **Misuse:** `b[3] = 1234` stores into freed memory. Natively, those bytes are the upper half of glibc's tcache `key`, so the program corrupts allocator metadata. If another `malloc` of the same size class happened between lines 38 and 44, the allocator could hand this block to another part of the program, and this write would silently corrupt *that* object's data. This is the classic route from use-after-free to heap corruption and exploitation (CERT C rule MEM30-C: "Do not access freed memory").
- Valgrind does not stop the write. It reports it, and execution continues.

### 3.4 Issue #4: line 45, `Invalid read of size 4`

```
Invalid read of size 4
   at 0x109323: main (aliasing_example.c:45)
 Address 0x4a7f08c is 12 bytes inside a block of size 20 free'd
```
- **Type:** use-after-free (read).
- **Object:** block H, offset 12 -> `b[3]`, the same 4 bytes written at line 44.
- It prints `1234` only because nothing touched those bytes between line 44 and line 45. A value that reads back "correctly" does not make the access valid.

### 3.5 What Valgrind did **not** report, and why

- **Line 40** (`printf("%p", (void *)b)`): this prints the *value* of the dangling pointer. It does not dereference it, so it touches no heap memory and there is nothing for Memcheck to flag. Strictly, per the C standard, the value of a pointer becomes indeterminate after `free`, but Memcheck checks memory accesses, not pointer values.
- **No leak:** `2 allocs, 2 frees, 4,116 bytes` = 20 (block H) + 4096 (stdout buffer). The single block was freed exactly once.
- **No double free:** only `free(a)` is called. Adding `free(b)` would produce `Invalid free() / delete / delete[]` on the same address.

### 3.6 Order of errors in the `-s` listing

With `-s`, the final "errors in context" list shows line 45 first and line 42 last. That list is ordered by Valgrind's internal error table, **not** by execution order. The first-occurrence order is the one in the main log: 42 -> 44 -> 45.

---

## 4. Use of uninitialised memory: none reported, and why that is correct

`--track-origins=yes` was enabled, and **no** "Conditional jump or move depends on uninitialised value(s)" or "Use of uninitialised value" errors appeared in any program.

- `heap_example`: every field is written before being read (`p->name`, all `len` characters plus `'\0'`, and `p->age`).
- `aliasing_example`: all 5 elements are written by the loop at lines 16-17 before any read.
- `stack_example`: `local_buf[2..15]` **are** uninitialised (stack memory), but they are never read. `printf("%c", local_buf[0])` reads only element 0, which was set at line 9. Memcheck tracks definedness per bit and reports only when an undefined value is *used* (for a branch, an address, or a syscall). Merely having uninitialised bytes is not an error.

The control run of `stack_example` shows `ERROR SUMMARY: 0 errors` and `1 allocs, 1 frees` (only the stdout buffer). Stack frames are not heap allocations, so recursion depth does not show up in the heap summary.

---

## 5. Where the AI interpretation was wrong, and how I verified it

I pasted the Valgrind output into an AI assistant and asked for an interpretation. Each claim below was checked against the code, the numbers in the report, and the memory maps from Task 0.

### AI error #1: "The leak is at line 51, because `alice` is never freed"
- **AI claim:** the stack trace says `main (heap_example.c:51)`, so the leak happens there and `alice` is never freed.
- **Why it is wrong:**
  1. The trace in a leak record is the **allocation** stack, not the place where ownership was lost. Line 51 is where `person_new` was *called*. The leaking `malloc` is line 21.
  2. `alice` **is** freed (line 69 -> line 41). Only the *inner* block is not. The leak is 6 bytes ("Alice" + `'\0'`). If the whole `Person` had leaked, Valgrind would report 16 bytes definitely lost **plus** 6 bytes indirectly lost.
- **Verification:** the byte counting in 2.2 (6 bytes in use at exit, 5 allocs vs 4 frees) is only consistent with "the struct was freed, the name was not".

### AI error #2: "The name buffer is *indirectly lost*, because it was reachable only through the struct"
- **AI claim:** a block reachable only through another block is "indirectly lost".
- **Why it is wrong:** that definition applies only when the parent block is itself **leaked** (still allocated but unreachable). Here the parent was **freed**. Memcheck does not scan freed blocks for pointers, so the name has zero incoming pointers and is classified *definitely lost*. Valgrind's own summary confirms it: `indirectly lost: 0 bytes`.

### AI error #3: "Valgrind reports 3 errors, so the program would read wrong values 3 times: Valgrind shows the corrupted values"
- **AI claim:** the values printed under Valgrind show what the program really reads after `free`.
- **Why it is wrong:** Valgrind **replaces** `malloc`/`free` with its own implementation. It does not reuse freed blocks immediately and does not write metadata into them. That is why under Valgrind `b[2]` printed 22. Without Valgrind, glibc overwrites bytes 8-15 of the freed chunk with its tcache `key`, and `b[2]` printed a different random number on every run. Valgrind detects that the access is invalid. It does not reproduce what the access returns natively.

### AI error #4: "Line 40 should also be reported, since it uses the dangling pointer `b`"
- **AI claim:** any use of `b` after `free(a)` is a Valgrind error.
- **Why it is wrong:** Memcheck checks **memory accesses through** a pointer, not the pointer value. Line 40 only passes the address to `printf("%p")`, which formats the number without dereferencing it. That is why the error count is 3, not 4.

---

## 6. Conclusion

| Error class | Where | Root cause in one line |
|---|---|---|
| Leak (definitely lost, 6 B) | heap_example, alloc line 21 | `person_free_partial` frees the struct that held the only pointer to `name`, so ownership is lost |
| Use-after-free read | aliasing_example line 42 | `b` aliases `a`. After `free(a)` at line 38, `b[2]` reads a dead object |
| Use-after-free write | aliasing_example line 44 | same alias. Writes into freed memory, corrupting allocator metadata natively |
| Use-after-free read | aliasing_example line 45 | reads back the value written into freed memory |
| Uninitialised values | none | every value that is read was written first |
