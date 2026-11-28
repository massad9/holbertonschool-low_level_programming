#include <stdio.h>
#include <stdarg.h>
#include "variadic_functions.h"

/**
 * print_value - Prints one argument according to its type
 * @type: Type of argument
 * @args: List of arguments
 */
static void print_value(char type, va_list args)
{
	char *str;

	switch (type)
	{
	case 'c':
		printf("%c", (char)va_arg(args, int));
		break;
	case 'i':
		printf("%d", va_arg(args, int));
		break;
	case 'f':
		printf("%f", va_arg(args, double));
		break;
	case 's':
		str = va_arg(args, char *);
		switch (str == NULL)
		{
		case 1:
			printf("(nil)");
			break;
		default:
			printf("%s", str);
		}
		break;
	}
}

/**
 * print_all - Prints anything according to the format
 * @format: List of types of arguments
 */
void print_all(const char * const format, ...)
{
	va_list args;
	int i, printed, valid;

	va_start(args, format);
	i = 0;
	printed = 0;

	while (format != NULL && format[i] != '\0')
	{
		valid = 0;
		switch (format[i])
		{
		case 'c':
		case 'i':
		case 'f':
		case 's':
			valid = 1;
			break;
		}
		if (valid)
		{
			if (printed)
				printf(", ");
			print_value(format[i], args);
			printed = 1;
		}
		i++;
	}
	va_end(args);
	printf("\n");
}
