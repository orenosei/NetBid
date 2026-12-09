#include "auction.h"
#include "io.h"
#include "sample_data.h"

#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_ACCOUNTS 64
#define MAX_ROOMS 32
#define ROOM_CAPACITY 32
#define WARNING_COUNT 3
#define ITEM_NAME_SIZE 81
#define ITEM_DESCRIPTION_SIZE 241

typedef struct {
    char username[32];
    char password[64];
} Account;

typedef struct Item {
    struct Item *next;
    size_t position;
    int64_t id;
    char name[ITEM_NAME_SIZE];
    char description[ITEM_DESCRIPTION_SIZE];
    int64_t price, starting_price, buy_now, sold_price;
    const Account *seller;
    const Account *leader, *buyer;
} Item;

typedef struct {
    int id;
    char name[65];
    Item *first, *current, *last, *last_closed;
    size_t count, total;
    int warnings;
    int64_t deadline;  // Zero until the first item opens, or when the queue is empty.
} Room;

typedef struct {
    const Account *account;
    Room *room;
} Session;

// The server's event loop is the only owner of the auction state.
static Account accounts[MAX_ACCOUNTS];
static size_t account_count;
static Room rooms[MAX_ROOMS];
static size_t room_count;
static Session sessions[MAX_CLIENTS];
static int64_t next_item_id = 1;
static int64_t idle_ms;
static int64_t warning_ms;
static DeliverLine deliver_line;

static int64_t now_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static char *next_word(char **rest)
{
    char *word = *rest + strspn(*rest, " ");
    char *end = word + strcspn(word, " ");
    if (*end != '\0')
        *end++ = '\0';
    *rest = end + strspn(end, " ");
    return word;
}

static char *trim_spaces(char *text)
{
    text += strspn(text, " ");
    size_t length = strlen(text);
    while (length > 0 && text[length - 1] == ' ')
        text[--length] = '\0';
    return text;
}

static bool valid_text(const char *text, size_t capacity)
{
    return *text != '\0' && strlen(text) < capacity && strchr(text, '|') == NULL;
}

static int64_t positive_number(const char *text)
{
    if (*text == '\0' || text[strspn(text, "0123456789")] != '\0')
        return 0;

    errno = 0;
    intmax_t number = strtoimax(text, NULL, 10);
    return errno == 0 && number > 0 && number <= INT64_MAX ? (int64_t)number : 0;
}

static const Account *find_account(const char *username)
{
    for (size_t i = 0; i < account_count; i++) {
        if (strcmp(accounts[i].username, username) == 0)
            return &accounts[i];
    }
    return NULL;
}

static Room *create_room(const char *name)
{
    if (room_count == MAX_ROOMS)
        return NULL;

    Room *room = &rooms[room_count++];
    room->id = (int)room_count;
    strcpy(room->name, name);
    return room;
}

static Item *enqueue_item(Room *room, const Account *seller, const char *name,
                          const char *description, int64_t price, int64_t buy_now)
{
    if (room->count == ROOM_CAPACITY || next_item_id == INT64_MAX)
        return NULL;

    Item *item = calloc(1, sizeof(*item));
    if (item == NULL)
        return NULL;
    *item = (Item){
        .id = next_item_id++, .position = ++room->total,
        .price = price, .starting_price = price, .buy_now = buy_now, .seller = seller
    };
    strcpy(item->name, name);
    strcpy(item->description, description);

    if (room->last != NULL)
        room->last->next = item;
    else
        room->first = item;
    room->last = item;
    if (room->current == NULL)
        room->current = item;
    room->count++;
    return item;
}

static bool load_samples(void)
{
    static const Account sample_seller = {.username = "NetBid"};
    for (size_t i = 0; i < sizeof(sample_rooms) / sizeof(sample_rooms[0]); i++) {
        if (!valid_text(sample_rooms[i].name, sizeof(rooms[0].name)))
            return false;
        Room *room = create_room(sample_rooms[i].name);
        if (room == NULL)
            return false;

        for (size_t j = 0; j < sizeof(sample_rooms[i].items) / sizeof(SampleItem); j++) {
            const SampleItem *sample = &sample_rooms[i].items[j];
            if (sample->starting_price <= 0 || sample->buy_now < sample->starting_price ||
                !valid_text(sample->name, ITEM_NAME_SIZE) ||
                !valid_text(sample->description, ITEM_DESCRIPTION_SIZE) ||
                enqueue_item(room, &sample_seller, sample->name, sample->description,
                             sample->starting_price, sample->buy_now) == NULL)
                return false;
        }
    }
    return true;
}

bool auction_init(const char *account_file, bool demo, bool seed, DeliverLine deliver)
{
    FILE *file = fopen(account_file, "r");
    if (file == NULL) {
        perror(account_file);
        return false;
    }

    char line[256];
    bool valid = true;
    while (fgets(line, sizeof(line), file) != NULL) {
        size_t length = strcspn(line, "\r\n");
        if (length == sizeof(line) - 1) {
            valid = false;
            break;
        }
        line[length] = '\0';
        char *rest = trim_spaces(line);
        if (*rest == '\0' || *rest == '#')
            continue;

        const char *username = next_word(&rest);
        const char *password = next_word(&rest);
        if (account_count == MAX_ACCOUNTS || *rest != '\0' ||
            !valid_text(username, sizeof(accounts[0].username)) ||
            !valid_text(password, sizeof(accounts[0].password)) ||
            find_account(username) != NULL) {
            valid = false;
            break;
        }

        Account *account = &accounts[account_count++];
        strcpy(account->username, username);
        strcpy(account->password, password);
    }
    valid = valid && !ferror(file) && account_count > 0;
    fclose(file);
    if (!valid) {
        fprintf(stderr, "Invalid or empty account file: %s\n", account_file);
        return false;
    }

    idle_ms = demo ? 6000 : 180000;
    warning_ms = demo ? 2000 : 30000;
    deliver_line = deliver;
    if (seed && !load_samples()) {
        fprintf(stderr, "Invalid sample auction data\n");
        return false;
    }
    return true;
}

static void reply(int client, const char *format, ...)
{
    char line[MAX_LINE];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    deliver_line(client, line);
}

static void broadcast(const Room *room, const char *format, ...)
{
    char line[MAX_LINE];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (sessions[i].room == room)
            deliver_line(i, line);
    }
}

static Item *active_item(Room *room)
{
    return room->current;
}

static void reset_timer(Room *room)
{
    room->warnings = 0;
    room->deadline = now_ms() + idle_ms;
}

static void open_item(Room *room)
{
    const Item *item = active_item(room);
    if (item == NULL) {
        room->deadline = 0;
        return;
    }

    reset_timer(room);
    broadcast(room, "EVENT ITEM_OPEN %d %" PRId64 " %" PRId64 " %" PRId64
              " %s | %s | %s", room->id, item->id, item->price, item->buy_now,
              item->seller->username, item->name, item->description);
}

static void finish_item(Room *room, const Account *buyer, int64_t price,
                        const char *method)
{
    Item *item = active_item(room);
    item->buyer = buyer;
    item->sold_price = buyer != NULL ? price : 0;
    if (buyer != NULL) {
        broadcast(room, "EVENT SOLD %d %" PRId64 " %s %" PRId64 " %s | %s",
                  room->id, item->id, buyer->username, price, method, item->name);
    } else {
        broadcast(room, "EVENT UNSOLD %d %" PRId64 " | %s", room->id, item->id, item->name);
    }

    room->last_closed = item;
    room->current = item->next;
    room->count--;
    open_item(room);
}

void auction_tick(void)
{
    int64_t now = now_ms();

    for (size_t i = 0; i < room_count; i++) {
        Room *room = &rooms[i];
        Item *item = active_item(room);
        if (room->deadline == 0 || now < room->deadline)
            continue;

        room->warnings++;
        broadcast(room, "EVENT WARNING %d %" PRId64 " %d %" PRId64 " %s",
                  room->id, item->id, room->warnings, item->price,
                  item->leader != NULL ? item->leader->username : "-");

        if (room->warnings == WARNING_COUNT)
            finish_item(room, item->leader, item->price, "AUCTION");
        else
            room->deadline = now + warning_ms;
    }
}

int auction_timeout(void)
{
    int64_t now = now_ms();
    int timeout = -1;

    for (size_t i = 0; i < room_count; i++) {
        if (rooms[i].deadline == 0)
            continue;

        int64_t remaining = rooms[i].deadline - now;
        if (remaining <= 0)
            return 0;
        if (timeout < 0 || remaining < timeout)
            timeout = (int)remaining;
    }
    return timeout;
}

void auction_disconnect(int client)
{
    sessions[client] = (Session){0};
}

static void login(int client, char *args)
{
    const char *username = next_word(&args);
    const char *password = next_word(&args);
    if (*username == '\0' || *password == '\0' || *args != '\0') {
        reply(client, "ERR USAGE LOGIN <user> <password>");
        return;
    }
    if (sessions[client].account != NULL) {
        reply(client, "ERR ALREADY_LOGGED_IN");
        return;
    }

    const Account *account = find_account(username);
    if (account == NULL || strcmp(account->password, password) != 0) {
        reply(client, "ERR INVALID_LOGIN");
        return;
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (sessions[i].account == account) {
            reply(client, "ERR ACCOUNT_IN_USE");
            return;
        }
    }
    sessions[client].account = account;
    reply(client, "OK LOGIN %s", account->username);
}

static void enter_room(int client, char *args, bool create)
{
    if (sessions[client].room != NULL) {
        reply(client, "ERR LEAVE_CURRENT_ROOM_FIRST");
        return;
    }

    Room *room;
    if (create) {
        if (!valid_text(args, sizeof(rooms[0].name))) {
            reply(client, "ERR USAGE CREATE <room name>");
            return;
        }
        room = create_room(args);
        if (room == NULL) {
            reply(client, "ERR ROOM_LIMIT");
            return;
        }
    } else {
        int64_t id = positive_number(args);
        if (id == 0 || id > (int64_t)room_count) {
            reply(client, "ERR ROOM_NOT_FOUND");
            return;
        }
        room = &rooms[id - 1];
    }

    sessions[client].room = room;
    reply(client, "OK %s %d | %s", create ? "CREATE" : "JOIN", room->id, room->name);
    // Sample rooms are stocked at startup and open on their first visit.
    if (room->count > 0 && room->deadline == 0)
        open_item(room);
}

static void room_status(int client, Room *room)
{
    const Item *item = active_item(room);
    if (item == NULL) {
        reply(client, "OK STATUS %d EMPTY", room->id);
        return;
    }

    int64_t remaining = room->deadline - now_ms();
    int64_t seconds = remaining > 0 ? (remaining + 999) / 1000 : 0;
    const Item *next = item->next;
    reply(client, "OK STATUS %d %" PRId64 " %" PRId64 " %" PRId64
          " %s %s %zu %d %" PRId64 " | %s | %s%s%s",
          room->id, item->id, item->price, item->buy_now, item->seller->username,
          item->leader != NULL ? item->leader->username : "-", room->count - 1,
          room->warnings, seconds, item->name, item->description,
          next != NULL ? " | " : "", next != NULL ? next->name : "");
}

static void lobby(int client)
{
    reply(client, "OK LOBBY %zu", room_count);
    for (size_t i = 0; i < room_count; i++) {
        const Room *room = &rooms[i];
        int people = 0;
        for (int j = 0; j < MAX_CLIENTS; j++)
            if (sessions[j].room == room)
                people++;
        const char *status = room->deadline != 0 ? "ACTIVE" :
                             room->current != NULL ? "WAIT" : "EMPTY";
        reply(client, "LOBBY %d %d %s | %s | %s", room->id, people, status,
              room->name, room->deadline != 0 ? room->current->name : "");
    }
}

static const char *item_status(const Room *room, const Item *item)
{
    const Item *current = room->current;
    if (current == NULL || item->position < current->position)
        return item->buyer != NULL ? "SOLD" : "UNSOLD";
    if (item == current)
        return "ACTIVE";
    return item == current->next ? "NEXT" : "WAIT";
}

static void list_items(int client, Room *room, bool preview, size_t offset)
{
    const Item *item = preview ? room->current : room->first;
    if (!preview) {
        if (offset > room->total)
            offset = room->total;
        for (size_t i = 0; i < offset; i++)
            item = item->next;
    }
    size_t count = preview ? room->count : room->total - offset;
    size_t limit = preview ? AUCTION_PREVIEW_SIZE : AUCTION_PAGE_SIZE;
    if (count > limit)
        count = limit;
    const char *command = preview ? "QUEUE" : "ITEMS";
    reply(client, "OK %s %d %zu %zu %zu", command, room->id,
          offset, room->total, count);
    for (size_t i = 0; i < count; i++, item = item->next)
        reply(client, "%s %d %zu %" PRId64 " %s %" PRId64 " | %s",
              command, room->id, item->position, item->id, item_status(room, item),
              item->starting_price, item->name);
    if (preview && room->last_closed != NULL) {
        const Item *closed = room->last_closed;
        reply(client, "RECENT %d %zu %" PRId64 " %s %" PRId64 " | %s",
              room->id, closed->position, closed->id, item_status(room, closed),
              closed->starting_price, closed->name);
    }
}

static void item_detail(int client, const Room *room, int64_t id)
{
    const Item *item = room->first;
    while (item != NULL && item->id != id)
        item = item->next;
    if (item == NULL) {
        reply(client, "ERR ITEM_NOT_FOUND");
        return;
    }
    size_t place = room->current != NULL && item->position >= room->current->position ?
                   item->position - room->current->position + 1 : 0;
    reply(client, "OK ITEM %d %zu %" PRId64 " %s %zu %" PRId64 " %" PRId64
          " %" PRId64 " %s %s | %s | %s", room->id, item->position, item->id,
          item_status(room, item), place, item->starting_price, item->buy_now, item->sold_price,
          item->seller->username, item->buyer != NULL ? item->buyer->username : "-",
          item->name, item->description);
}

static void sell_item(int client, Room *room, char *args)
{
    int64_t start_price = positive_number(next_word(&args));
    int64_t buy_now = positive_number(next_word(&args));
    char *separator = strchr(args, '|');
    if (separator == NULL) {
        reply(client, "ERR USAGE SELL <start> <buy-now> <name>|<description>");
        return;
    }

    *separator = '\0';
    const char *name = trim_spaces(args);
    const char *description = trim_spaces(separator + 1);
    if (!valid_text(name, ITEM_NAME_SIZE) ||
        !valid_text(description, ITEM_DESCRIPTION_SIZE)) {
        reply(client, "ERR INVALID_ITEM_TEXT");
        return;
    }
    if (start_price == 0 || buy_now < start_price) {
        reply(client, "ERR INVALID_PRICE");
        return;
    }
    Item *item = enqueue_item(room, sessions[client].account, name, description,
                              start_price, buy_now);
    if (item == NULL) {
        reply(client, "ERR ITEM_LIMIT");
        return;
    }
    reply(client, "OK SELL %" PRId64 " %zu", item->id, room->count - 1);
    if (room->count == 1)
        open_item(room);
}

static void bid_or_buy(int client, Room *room, char *args, bool buy)
{
    int64_t id = positive_number(next_word(&args));
    int64_t price = buy ? 0 : positive_number(next_word(&args));
    if (id == 0 || (!buy && price == 0) || *args != '\0') {
        reply(client, "ERR USAGE %s", buy ? "BUY <item-id>" : "BID <item-id> <price>");
        return;
    }

    Item *item = active_item(room);
    if (item == NULL || item->id != id) {
        reply(client, "ERR ITEM_NOT_ACTIVE");
        return;
    }

    const Account *buyer = sessions[client].account;
    if (buyer == item->seller) {
        reply(client, "ERR OWN_ITEM");
        return;
    }
    if (buy) {
        reply(client, "OK BUY %" PRId64, id);
        finish_item(room, buyer, item->buy_now, "BUY_NOW");
        return;
    }
    if (price <= item->price || price - item->price < AUCTION_BID_INCREMENT) {
        reply(client, "ERR BID_TOO_LOW");
        return;
    }
    if (price >= item->buy_now) {
        reply(client, "ERR USE_BUY_NOW");
        return;
    }

    item->price = price;
    item->leader = buyer;
    reset_timer(room);
    reply(client, "OK BID %" PRId64, id);
    broadcast(room, "EVENT BID_UPDATED %d %" PRId64 " %" PRId64 " %s",
              room->id, id, price, buyer->username);
}

bool auction_command(int client, char *line)
{
    // Resolve due deadlines even when poll was woken by incoming commands.
    auction_tick();

    char *args = trim_spaces(line);
    const char *command = next_word(&args);
    Session *session = &sessions[client];

    if (strcmp(command, "QUIT") == 0 && *args == '\0') {
        reply(client, "OK BYE");
        return false;
    }
    if (strcmp(command, "LOGIN") == 0) {
        login(client, args);
    } else if (session->account == NULL) {
        reply(client, "ERR LOGIN_REQUIRED");
    } else if (strcmp(command, "LOGOUT") == 0 && *args == '\0') {
        auction_disconnect(client);
        reply(client, "OK LOGOUT");
    } else if (strcmp(command, "ROOMS") == 0 && *args == '\0') {
        reply(client, "OK ROOMS %zu", room_count);
        for (size_t i = 0; i < room_count; i++)
            reply(client, "ROOM %d | %s", rooms[i].id, rooms[i].name);
    } else if (strcmp(command, "CREATE") == 0) {
        enter_room(client, args, true);
    } else if (strcmp(command, "JOIN") == 0) {
        enter_room(client, args, false);
    } else if (strcmp(command, "LOBBY") == 0 && *args == '\0') {
        lobby(client);
    } else if (session->room == NULL) {
        reply(client, "ERR JOIN_ROOM_FIRST");
    } else if (strcmp(command, "LEAVE") == 0 && *args == '\0') {
        session->room = NULL;
        reply(client, "OK LEAVE");
    } else if (strcmp(command, "STATUS") == 0 && *args == '\0') {
        room_status(client, session->room);
    } else if (strcmp(command, "QUEUE") == 0 && *args == '\0') {
        list_items(client, session->room, true, 0);
    } else if (strcmp(command, "ITEMS") == 0) {
        size_t offset = 0;
        if (strcmp(args, "0") != 0) {
            int64_t parsed = positive_number(args);
            if (parsed == 0 || (uintmax_t)parsed > SIZE_MAX) {
                reply(client, "ERR USAGE ITEMS <offset>");
                return true;
            }
            offset = (size_t)parsed;
        }
        list_items(client, session->room, false, offset);
    } else if (strcmp(command, "ITEM") == 0) {
        item_detail(client, session->room, positive_number(args));
    } else if (strcmp(command, "SELL") == 0) {
        sell_item(client, session->room, args);
    } else if (strcmp(command, "BID") == 0 || strcmp(command, "BUY") == 0) {
        bid_or_buy(client, session->room, args, strcmp(command, "BUY") == 0);
    } else {
        reply(client, "ERR UNKNOWN_COMMAND");
    }
    return true;
}

void auction_cleanup(void)
{
    for (size_t i = 0; i < room_count; i++) {
        Item *item = rooms[i].first;
        while (item != NULL) {
            Item *next = item->next;
            free(item);
            item = next;
        }
    }
}
