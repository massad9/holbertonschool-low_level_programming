#include "main.h"

/**
 * _prime_helper - checks if n has a divisor starting from d
 * @n: number to check
 * @d: current divisor
 *
 * Return: 1 if no divisor is found, otherwise 0
 */
int _prime_helper(int n, int d)
{
	if (d > n / d)
		return (1);
	if (n % d == 0)
		return (0);

	return (_prime_helper(n, d + 1));
}

/**
 * is_prime_number - checks if a number is prime
 * @n: number to check
 *
 * Return: 1 if n is prime, otherwise 0
 */
int is_prime_number(int n)
{
	if (n < 2)
		return (0);

	return (_prime_helper(n, 2));
}
