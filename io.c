#include "io.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

bool set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

ReadResult read_lines(int fd, LineReader *reader, LineHandler handle, void *context)
{
    char chunk[4096];
    ssize_t count = read(fd, chunk, sizeof(chunk));
    if (count == 0)
        return reader->length == 0 ? READ_EOF : READ_BAD_LINE;
    if (count < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
            return READ_OK;
        return READ_ERROR;
    }

    // A TCP read can contain part of a line or several complete lines.
    for (ssize_t i = 0; i < count; i++) {
        unsigned char byte = (unsigned char)chunk[i];
        if (byte == '\n') {
            if (reader->length > 0 && reader->line[reader->length - 1] == '\r')
                reader->length--;
            reader->line[reader->length] = '\0';
            reader->length = 0;
            if (!handle(context, reader->line))
                return READ_STOP;
        } else {
            if (reader->length == MAX_LINE ||
                (reader->length > 0 && reader->line[reader->length - 1] == '\r') ||
                (byte < ' ' && byte != '\r') || byte == 127)
                return READ_BAD_LINE;
            reader->line[reader->length++] = (char)byte;
        }
    }
    return READ_OK;
}

bool queue_line(OutputBuffer *output, const char *line)
{
    size_t length = strlen(line);
    size_t pending = output->end - output->start;
    if (length + 1 > sizeof(output->data) - pending)
        return false;

    if (length + 1 > sizeof(output->data) - output->end) {
        memmove(output->data, output->data + output->start, pending);
        output->start = 0;
        output->end = pending;
    }
    memcpy(output->data + output->end, line, length);
    output->end += length;
    output->data[output->end++] = '\n';
    return true;
}

bool has_output(const OutputBuffer *output)
{
    return output->start < output->end;
}

bool flush_output(int fd, OutputBuffer *output)
{
    if (!has_output(output))
        return true;

    ssize_t count = send(fd, output->data + output->start,
                         output->end - output->start, 0);
    if (count < 0)
        return errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK;
    if (count == 0)
        return false;

    // Keep unsent bytes for the next POLLOUT notification.
    output->start += (size_t)count;
    if (output->start == output->end)
        output->start = output->end = 0;
    return true;
}

int parse_port(const char *text)
{
    char *end;
    long port = strtol(text, &end, 10);
    return *text != '\0' && *end == '\0' && port >= 1 && port <= 65535 ? (int)port : 0;
}
