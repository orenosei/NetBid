#include "io.h"
#include "terminal/ui.h"

#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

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
    ClientState state = {.outgoing = &outgoing, .connected = true};

    if (!terminal_start()) {
        fprintf(stderr, "Không thể mở giao diện terminal. Kiểm tra cấu hình TERM.\n");
        return false;
    }

    struct sigaction stop = {.sa_handler = request_stop};
    sigemptyset(&stop.sa_mask);
    sigaction(SIGINT, &stop, NULL);
    sigaction(SIGTERM, &stop, NULL);
    sigaction(SIGHUP, &stop, NULL);

    while (!stop_requested) {
        if (!terminal_keys(&ui, &state))
            break;
        client_tick(&state);
        terminal_draw(&ui, &state, host, port);

        struct pollfd fds[] = {
            {.fd = state.connected ? fd : -1, .events = POLLIN},
            {.fd = STDIN_FILENO, .events = POLLIN}
        };
        if (has_output(&outgoing))
            fds[0].events |= POLLOUT;

        // Also wake for countdown updates and resize events buffered by curses.
        if (poll(fds, 2, 125) < 0) {
            if (errno == EINTR)
                continue;
            state.connected = false;
            break;
        }
        if ((fds[0].revents & (POLLERR | POLLNVAL)) ||
            ((fds[0].revents & (POLLIN | POLLHUP)) &&
             read_lines(fd, &incoming, client_receive, &state) != READ_OK) ||
            ((fds[0].revents & POLLOUT) && !flush_output(fd, &outgoing))) {
            state.connected = false;
            client_notice(&state, NOTICE_ERROR, "Mất kết nối với máy chủ. Esc hoặc Ctrl+X để thoát.");
        }
        if (fds[1].revents & (POLLHUP | POLLERR | POLLNVAL))
            break;
    }

    terminal_stop();
    return state.connected;
}

int main(int argc, char **argv)
{
    if (argc != 3 || parse_port(argv[2]) == 0) {
        fprintf(stderr, "Cách dùng: %s HOST PORT\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (!terminal_available()) {
        fprintf(stderr, "Hãy chạy NetBid trong một terminal tương tác hỗ trợ ncurses.\n");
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

    bool success = terminal_chat(fd, argv[1], argv[2]);
    close(fd);
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
