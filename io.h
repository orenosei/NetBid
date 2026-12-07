#ifndef IO_H
#define IO_H

#include <stdbool.h>
#include <stddef.h>

#define MAX_LINE 1024
#define OUTPUT_CAPACITY 16384

typedef struct {
    char line[MAX_LINE + 1];
    size_t length;
} LineReader;

typedef struct {
    char data[OUTPUT_CAPACITY];
    size_t start;
    size_t end;
} OutputBuffer;

typedef bool (*LineHandler)(void *context, char *line);

typedef enum {
    READ_OK, READ_EOF, READ_STOP, READ_BAD_LINE, READ_ERROR
} ReadResult;

bool set_nonblocking(int fd);
ReadResult read_lines(int fd, LineReader *reader, LineHandler handle, void *context);
bool queue_line(OutputBuffer *output, const char *line);
bool has_output(const OutputBuffer *output);
bool flush_output(int fd, OutputBuffer *output);
int parse_port(const char *text);

#endif
