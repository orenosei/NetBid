#ifndef CLIENT_STATE_H
#define CLIENT_STATE_H

#include "io.h"
#include "auction.h"

#include <stdint.h>
#include <time.h>

#define CLIENT_ROOM_LIMIT  32
#define CLIENT_LOG_LIMIT   24

typedef enum {
    ACTION_NONE, ACTION_LOGIN, ACTION_ROOMS, ACTION_CREATE, ACTION_JOIN,
    ACTION_LEAVE, ACTION_LOGOUT, ACTION_SELL, ACTION_BID, ACTION_BUY
} Action;

typedef enum { NOTICE_INFO, NOTICE_OK, NOTICE_ERROR } NoticeKind;
typedef enum {
    ACTIVITY_BID, ACTIVITY_OUTBID, ACTIVITY_WARNING, ACTIVITY_OPEN,
    ACTIVITY_WON, ACTIVITY_BOUGHT, ACTIVITY_UNSOLD
} ActivityKind;
typedef enum { ITEM_UNKNOWN, ITEM_ACTIVE, ITEM_NEXT, ITEM_WAIT, ITEM_SOLD, ITEM_UNSOLD } ItemStatus;
typedef enum { RESULT_NONE, RESULT_AUCTION, RESULT_BUY_NOW, RESULT_UNSOLD } ResultKind;
typedef enum { PERSONAL_NONE, PERSONAL_OUTBID, PERSONAL_WON, PERSONAL_BOUGHT } PersonalKind;

typedef struct {
    ActivityKind kind;
    time_t timestamp;
    char text[160];
} Activity;

typedef struct {
    PersonalKind kind;
    int64_t item_id, price;
} PersonalUpdate;

typedef struct {
    int id, people;
    ItemStatus status;
    char name[65], active_name[81];
} RoomInfo;

typedef struct {
    int64_t id, price, buy_now;
    int waiting, warnings;
    int64_t deadline_ms;
    char name[81], description[241], seller[32], leader[32];
} ItemInfo;

typedef struct {
    size_t position;
    int64_t id, starting_price;
    ItemStatus status;
    char name[81];
} ItemSummary;

typedef struct {
    ItemSummary item;
    size_t queue_position;
    int64_t buy_now, sold_price;
    char description[241], seller[32], buyer[32];
} ItemDetail;

typedef struct {
    ResultKind kind;
    int64_t id, price;
    char name[81], buyer[32];
} AuctionResult;

typedef struct {
    OutputBuffer *outgoing;
    char username[32];
    RoomInfo room, rooms[CLIENT_ROOM_LIMIT];
    int room_count;
    RoomInfo lobby_buffer[CLIENT_ROOM_LIMIT];
    size_t lobby_count, lobby_expected;
    bool connected;
    ItemInfo item;
    int64_t next_status_ms;
    ItemSummary queue[AUCTION_PREVIEW_SIZE], catalog[AUCTION_PAGE_SIZE], last_closed;
    size_t queue_count, catalog_count, catalog_offset, catalog_total, catalog_expected;
    bool catalog_loading;
    int64_t next_catalog_ms, next_detail_ms, requested_detail;
    ItemDetail detail;
    AuctionResult result;
    Activity activity[CLIENT_LOG_LIMIT];
    PersonalUpdate personal;
    int activity_count, activity_next;
    Action pending;
    bool last_action_ok;
    NoticeKind notice_kind;
    char notice[192];
} ClientState;

void client_notice(ClientState *state, NoticeKind kind, const char *text);
bool client_request(ClientState *state, Action action, int64_t id,
                    const char *const fields[]);
bool client_receive(void *context, char *line);
void client_refresh(ClientState *state);
void client_tick(ClientState *state);
void client_catalog_page(ClientState *state, size_t offset);
void client_item_detail(ClientState *state, int64_t id);
int64_t client_min_bid(const ItemInfo *item);
void client_price_text(char output[32], int64_t price);
int client_seconds_left(const ClientState *state);

#endif
