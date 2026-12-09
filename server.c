#include "auction.h"
#include "io.h"

#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    int fd;
    bool closing;
    bool overflow;
    LineReader input;
    OutputBuffer output;
} Client;

static Client clients[MAX_CLIENTS];

static void deliver(int index, const char *line)
{
    Client *client = &clients[index];
    if (!client->closing && !client->overflow)
        client->overflow = !queue_line(&client->output, line);
}

static bool handle_line(void *context, char *line)
{
    Client *client = context;
    int index = (int)(client - clients);
    if (client->overflow)
        return false;

    bool keep_open = auction_command(index, line);
    return keep_open && !client->overflow;
}

static void close_client(Client *client)
{
    auction_disconnect((int)(client - clients));
    close(client->fd);
    client->fd = -1;
}

static void end_input(Client *client)
{
    // Release the account now, but send any queued replies before closing.
    auction_disconnect((int)(client - clients));
    client->closing = true;
}

static void service_client(Client *client, short events)
{
    if ((events & (POLLERR | POLLNVAL)) || client->overflow) {
        close_client(client);
        return;
    }

    if (!client->closing && (events & (POLLIN | POLLHUP))) {
        ReadResult result = read_lines(client->fd, &client->input, handle_line, client);
        if (result == READ_ERROR || client->overflow) {
            close_client(client);
            return;
        }
        if (result == READ_BAD_LINE)
            deliver((int)(client - clients), "ERR BAD_LINE");
        if (result != READ_OK)
            end_input(client);
    }

    if ((events & (POLLOUT | POLLHUP)) && !flush_output(client->fd, &client->output)) {
        close_client(client);
        return;
    }
    if (client->closing && !has_output(&client->output))
        close_client(client);
}

static void accept_client(int listener)
{
    int fd = accept(listener, NULL, NULL);
    if (fd < 0) {
        if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
            perror("accept");
        return;
    }

    if (set_nonblocking(fd)) {
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd < 0) {
                clients[i] = (Client){.fd = fd};
                deliver(i, "HELLO AUCTION 1");
                return;
            }
        }
        // Best effort on a non-blocking socket when no client slot is free.
        const char message[] = "ERR SERVER_FULL\n";
        (void)send(fd, message, sizeof(message) - 1, 0);
    }

    close(fd);
}

static int listen_on(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;

    int reuse = 1;
    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons((unsigned short)port),
        .sin_addr.s_addr = htonl(INADDR_ANY)
    };
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0 ||
        bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(fd, SOMAXCONN) < 0 || !set_nonblocking(fd)) {
        int saved_error = errno;
        close(fd);
        errno = saved_error;
        return -1;
    }
    return fd;
}

static bool serve(int listener)
{
    struct pollfd fds[MAX_CLIENTS + 1];
    fds[0] = (struct pollfd){.fd = listener, .events = POLLIN};
    for (int i = 0; i < MAX_CLIENTS; i++)
        clients[i].fd = -1;

    for (;;) {
        auction_tick();
        for (int i = 0; i < MAX_CLIENTS; i++) {
            Client *client = &clients[i];
            if (client->fd >= 0 && client->overflow)
                close_client(client);

            short events = 0;
            if (client->fd >= 0) {
                if (!client->closing)
                    events |= POLLIN;
                if (has_output(&client->output))
                    events |= POLLOUT;
            }
            fds[i + 1] = (struct pollfd){.fd = client->fd, .events = events};
        }

        if (poll(fds, MAX_CLIENTS + 1, auction_timeout()) < 0) {
            if (errno == EINTR)
                continue;
            perror("poll");
            return false;
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "Listening socket failed\n");
            return false;
        }

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (fds[i + 1].revents != 0)
                service_client(&clients[i], fds[i + 1].revents);
        }
        if (fds[0].revents & POLLIN)
            accept_client(listener);
    }
}

int main(int argc, char **argv)
{
    int port = argc >= 2 ? parse_port(argv[1]) : 0;
    bool demo = false;
    bool seed = true;
    for (int i = 2; i < argc; i++) {
        if (!demo && strcmp(argv[i], "--demo") == 0)
            demo = true;
        else if (seed && strcmp(argv[i], "--empty") == 0)
            seed = false;
        else
            port = 0;
    }
    if (port == 0) {
        fprintf(stderr, "Usage: %s PORT [--demo] [--empty]\n", argv[0]);
        return EXIT_FAILURE;
    }

    signal(SIGPIPE, SIG_IGN);
    if (!auction_init("accounts.txt", demo, seed, deliver))
        return EXIT_FAILURE;

    int listener = listen_on(port);
    if (listener < 0) {
        perror("listen setup");
        auction_cleanup();
        return EXIT_FAILURE;
    }

    printf("Auction server listening on port %d (%s, %s)\n",
           port, demo ? "demo" : "normal", seed ? "sample rooms" : "empty");
    fflush(stdout);
    bool success = serve(listener);
    close(listener);
    auction_cleanup();
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
