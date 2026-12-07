#include "io.h"

#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    LineReader keyboard;
    LineReader server;
    OutputBuffer outgoing;
    bool input_done;
    bool write_closed;
} Client;

static void print_help(void)
{
    puts("LOGIN <user> <password>                 Dang nhap");
    puts("ROOMS                                   Liet ke phong");
    puts("CREATE <ten phong>                      Tao va vao phong");
    puts("JOIN <ma phong>                         Tham gia phong");
    puts("LEAVE                                   Roi phong");
    puts("STATUS                                  Xem vat pham dang ban");
    puts("SELL <khoi diem> <mua ngay> <ten>|<mo ta>  Dang ban");
    puts("BID <ma vat pham> <gia>                  Dat gia");
    puts("BUY <ma vat pham>                        Mua ngay");
    puts("LOGOUT / QUIT / HELP                     Dang xuat / thoat / tro giup");
    fflush(stdout);
}

static bool keyboard_line(void *context, char *line)
{
    Client *client = context;
    if (strcmp(line, "HELP") == 0) {
        print_help();
        return true;
    }
    if (*line == '\0')
        return true;
    if (!queue_line(&client->outgoing, line)) {
        client->input_done = true;
        fprintf(stderr, "Input buffer is full\n");
        return false;
    }
    if (strcmp(line, "QUIT") == 0) {
        client->input_done = true;
        return false;
    }
    return true;
}

static bool server_line(void *context, char *line)
{
    (void)context;
    puts(line);
    fflush(stdout);
    return true;
}

static int connect_to(const char *host, const char *port)
{
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *addresses = NULL;
    int error = getaddrinfo(host, port, &hints, &addresses);
    if (error != 0) {
        fprintf(stderr, "%s: %s\n", host, gai_strerror(error));
        return -1;
    }

    int connected = -1;
    for (struct addrinfo *address = addresses; address != NULL; address = address->ai_next) {
        int fd = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (fd < 0)
            continue;
        if (connect(fd, address->ai_addr, address->ai_addrlen) == 0) {
            connected = fd;
            break;
        }
        close(fd);
    }
    freeaddrinfo(addresses);
    if (connected < 0)
        fprintf(stderr, "Cannot connect to %s:%s\n", host, port);
    return connected;
}

static bool chat(int fd)
{
    Client client = {0};
    for (;;) {
        if (client.input_done && !client.write_closed && !has_output(&client.outgoing)) {
            // Allow piped commands to receive their remaining replies after stdin reaches EOF.
            (void)shutdown(fd, SHUT_WR);
            client.write_closed = true;
        }

        struct pollfd fds[] = {
            {.fd = fd, .events = POLLIN},
            {.fd = -1, .events = POLLIN}
        };
        if (has_output(&client.outgoing))
            fds[0].events |= POLLOUT;
        else if (!client.input_done)
            fds[1].fd = STDIN_FILENO;

        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            perror("poll");
            return false;
        }

        if (fds[0].revents & (POLLIN | POLLHUP)) {
            ReadResult result = read_lines(fd, &client.server, server_line, NULL);
            if (result == READ_EOF)
                return true;
            if (result != READ_OK) {
                fprintf(stderr, "Could not read server response\n");
                return false;
            }
        }
        if ((fds[0].revents & (POLLERR | POLLNVAL)) ||
            ((fds[0].revents & POLLOUT) && !flush_output(fd, &client.outgoing))) {
            fprintf(stderr, "Connection lost\n");
            return false;
        }
        if (fds[1].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) {
            ReadResult result = read_lines(STDIN_FILENO, &client.keyboard, keyboard_line, &client);
            if (result == READ_BAD_LINE || result == READ_ERROR) {
                fprintf(stderr, "Invalid or incomplete input line\n");
                return false;
            }
            if (result == READ_EOF)
                client.input_done = true;
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 3 || parse_port(argv[2]) == 0) {
        fprintf(stderr, "Usage: %s HOST PORT\n", argv[0]);
        return EXIT_FAILURE;
    }

    signal(SIGPIPE, SIG_IGN);
    int fd = connect_to(argv[1], argv[2]);
    if (fd < 0)
        return EXIT_FAILURE;
    if (!set_nonblocking(fd)) {
        perror("fcntl");
        close(fd);
        return EXIT_FAILURE;
    }

    puts("Connected. Type HELP for commands.");
    fflush(stdout);
    bool success = chat(fd);
    close(fd);
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
