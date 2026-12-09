#ifndef AUCTION_H
#define AUCTION_H

#include <stdbool.h>

#define MAX_CLIENTS 64
#define AUCTION_BID_INCREMENT 10000
#define AUCTION_PAGE_SIZE 12
#define AUCTION_PREVIEW_SIZE 4

typedef void (*DeliverLine)(int client, const char *line);

bool auction_init(const char *account_file, bool demo, bool seed, DeliverLine deliver);
bool auction_command(int client, char *line);
void auction_disconnect(int client);
void auction_tick(void);
void auction_cleanup(void);
int auction_timeout(void);

#endif
