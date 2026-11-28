#include <stdio.h>
#include <stdarg.h>
#include "variadic_functions.h"

/**
 * print_all - Prints anything according to the format
 * @format: List of types of arguments
 */
void print_all(const char * const format, ...)
{
	va_list args;
	int i, printed, valid;
	char c;
	int num;
	double f;
	char *str;

	va_start(args, format);
	i = 0;
	printed = 0;

	while (format != NULL && format[i] != '\0')
	{
		valid = 1;

		switch (format[i])
		{
		case 'c':
			c = (char)va_arg(args, int);
			break;
		case 'i':
			num = va_arg(args, int);
			break;
		case 'f':
			f = va_arg(args, double);
			break;
		case 's':
			str = va_arg(args, char *);
			switch (str == NULL)
			{
			case 1:
				str = "(nil)";
				break;
			}
			break;
		default:
			valid = 0;
		}

		if (valid)
		{
			if (printed)
				printf(", ");

			switch (format[i])
			{
			case 'c':
				printf("%c", c);
				break;
			case 'i':
				printf("%d", num);
				break;
			case 'f':
				printf("%f", f);
				break;
			case 's':
				printf("%s", str);
				break;
			}
			printed = 1;
		}
		i++;
	}

	va_end(args);
	printf("\n");
}
