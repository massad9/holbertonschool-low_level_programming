# C - Singly linked lists

Functions that build, traverse and free a singly linked list of `list_t` nodes.

| File | Function | Description |
|---|---|---|
| `lists.h` | — | `list_t` structure and all prototypes |
| `0-print_list.c` | `size_t print_list(const list_t *h);` | prints every node as `[len] str` (`[0] (nil)` if `str` is NULL) and returns the number of nodes |
| `1-list_len.c` | `size_t list_len(const list_t *h);` | returns the number of nodes |
| `2-add_node.c` | `list_t *add_node(list_t **head, const char *str);` | adds a node at the beginning (string duplicated) |
| `3-add_node_end.c` | `list_t *add_node_end(list_t **head, const char *str);` | adds a node at the end (string duplicated) |
| `4-free_list.c` | `void free_list(list_t *head);` | frees every node and its string |

Compiled with: `gcc -Wall -Werror -Wextra -pedantic -std=gnu89`
