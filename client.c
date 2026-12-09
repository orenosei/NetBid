#include "io.h"
#include "terminal/ui.h"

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

static bool keyboard_line(void *context, char *line)
{
    Client *client = context;
    if (strcmp(line, "HELP") == 0) {
        terminal_plain_help();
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

static bool plain_chat(int fd)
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

static volatile sig_atomic_t stop_requested;

static void request_stop(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static bool terminal_chat(int fd, const char *host, const char *port)
{
    TerminalUI ui = {0};
    OutputBuffer outgoing = {0};
    LineReader incoming = {0};
    ClientState state = {.outgoing = &outgoing};

    if (!terminal_start()) {
        fprintf(stderr, "Không thể mở giao diện terminal. Hãy dùng --plain.\n");
        return false;
    }

    struct sigaction stop = {.sa_handler = request_stop};
    sigemptyset(&stop.sa_mask);
    sigaction(SIGINT, &stop, NULL);
    sigaction(SIGTERM, &stop, NULL);
    sigaction(SIGHUP, &stop, NULL);

    bool connected = true;
    while (!stop_requested) {
        if (!terminal_keys(&ui, &state))
            break;
        client_tick(&state);
        terminal_draw(&ui, &state, host, port);

        struct pollfd fds[] = {
            {.fd = fd, .events = POLLIN},
            {.fd = STDIN_FILENO, .events = POLLIN}
        };
        if (has_output(&outgoing))
            fds[0].events |= POLLOUT;

        // Also wake for countdown updates and resize events buffered by curses.
        if (poll(fds, 2, 125) < 0) {
            if (errno == EINTR)
                continue;
            connected = false;
            break;
        }
        if ((fds[0].revents & (POLLERR | POLLNVAL)) ||
            ((fds[0].revents & (POLLIN | POLLHUP)) &&
             read_lines(fd, &incoming, client_receive, &state) != READ_OK) ||
            ((fds[0].revents & POLLOUT) && !flush_output(fd, &outgoing))) {
            connected = false;
            break;
        }
        if (fds[1].revents & (POLLHUP | POLLERR | POLLNVAL))
            break;
    }

    terminal_stop();
    if (!connected)
        fprintf(stderr, "Mất kết nối tới máy chủ %s:%s.\n", host, port);
    return connected;
}

int main(int argc, char **argv)
{
    bool plain = argc == 4 && strcmp(argv[3], "--plain") == 0;
    if ((argc != 3 && !plain) || parse_port(argv[2]) == 0) {
        fprintf(stderr, "Usage: %s HOST PORT [--plain]\n", argv[0]);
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

    bool success;
    if (!plain && terminal_available()) {
        success = terminal_chat(fd, argv[1], argv[2]);
    } else {
        puts("Connected. Type HELP for commands.");
        fflush(stdout);
        success = plain_chat(fd);
    }
    close(fd);
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
