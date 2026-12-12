#include "lists.h"

/**
 * get_dnodeint_at_index - finds the node at a given index
 * @head: first node
 * @index: position, starting at 0
 *
 * Return: the node, or NULL if it does not exist
 */
dlistint_t *get_dnodeint_at_index(dlistint_t *head, unsigned int index)
{
	unsigned int i;

	for (i = 0; head != NULL && i < index; i++)
		head = head->next;

	return (head);
}
