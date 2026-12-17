#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "main.h"

/**
 * read_error - prints a read error and exits with code 98
 * @name: name of the source file
 */
void read_error(const char *name)
{
	dprintf(STDERR_FILENO, "Error: Can't read from file %s\n", name);
	exit(98);
}

/**
 * write_error - prints a write error and exits with code 99
 * @name: name of the destination file
 */
void write_error(const char *name)
{
	dprintf(STDERR_FILENO, "Error: Can't write to %s\n", name);
	exit(99);
}

/**
 * close_fd - closes a file descriptor, exits with code 100 on failure
 * @fd: file descriptor to close
 */
void close_fd(int fd)
{
	if (close(fd) == -1)
	{
		dprintf(STDERR_FILENO, "Error: Can't close fd %d\n", fd);
		exit(100);
	}
}

/**
 * main - copies the content of a file to another file
 * @argc: number of arguments
 * @argv: array of arguments
 *
 * Return: 0 on success
 */
int main(int argc, char **argv)
{
	int from, to;
	ssize_t r = -1;
	char buf[1024];

	if (argc != 3)
	{
		dprintf(STDERR_FILENO, "Usage: cp file_from file_to\n");
		exit(97);
	}
	from = open(argv[1], O_RDONLY);
	if (from != -1)
		r = read(from, buf, sizeof(buf));
	if (r == -1)
		read_error(argv[1]);
	to = open(argv[2], O_WRONLY | O_CREAT | O_TRUNC,
		  S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH);
	if (to == -1)
		write_error(argv[2]);
	while (r > 0)
	{
		if (write(to, buf, r) != r)
			write_error(argv[2]);
		r = read(from, buf, sizeof(buf));
		if (r == -1)
			read_error(argv[1]);
	}
	close_fd(from);
	close_fd(to);
	return (0);
}
