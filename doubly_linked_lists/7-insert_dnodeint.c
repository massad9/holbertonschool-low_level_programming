#include "lists.h"

/**
 * insert_dnodeint_at_index - inserts a node at a given position
 * @h: address of the head pointer
 * @idx: position of the new node, starting at 0
 * @n: value of the new node
 *
 * Return: the new node, or NULL on failure
 */
dlistint_t *insert_dnodeint_at_index(dlistint_t **h, unsigned int idx, int n)
{
	dlistint_t *new, *prev = NULL, *next;
	unsigned int i;

	if (h == NULL)
		return (NULL);

	next = *h;
	for (i = 0; i < idx; i++)
	{
		if (next == NULL)
			return (NULL);
		prev = next;
		next = next->next;
	}

	new = malloc(sizeof(dlistint_t));
	if (new == NULL)
		return (NULL);

	new->n = n;
	new->prev = prev;
	new->next = next;
	if (prev != NULL)
		prev->next = new;
	else
		*h = new;
	if (next != NULL)
		next->prev = new;

	return (new);
}
