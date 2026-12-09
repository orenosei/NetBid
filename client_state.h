#ifndef CLIENT_STATE_H
#define CLIENT_STATE_H

#include "io.h"

#include <stdint.h>

#define CLIENT_ROOM_LIMIT  32
#define CLIENT_LOG_LIMIT   12

typedef enum {
    ACTION_NONE, ACTION_LOGIN, ACTION_ROOMS, ACTION_CREATE, ACTION_JOIN,
    ACTION_LEAVE, ACTION_LOGOUT, ACTION_SELL, ACTION_BID, ACTION_BUY
} Action;

typedef enum { NOTICE_INFO, NOTICE_OK, NOTICE_ERROR } NoticeKind;
typedef enum { ACTIVITY_BID, ACTIVITY_WARNING, ACTIVITY_RESULT } ActivityKind;
typedef enum { PERSONAL_NONE, PERSONAL_OUTBID, PERSONAL_WON, PERSONAL_BOUGHT } PersonalKind;

typedef struct {
    ActivityKind kind;
    char text[160];
} Activity;

typedef struct {
    PersonalKind kind;
    int64_t item_id, price;
} PersonalUpdate;

typedef struct {
    int id;
    char name[65];
} RoomInfo;

typedef struct {
    int64_t id, price, buy_now;
    int waiting, warnings;
    int64_t deadline_ms;
    char name[81], description[241], next_name[81], seller[32], leader[32];
} ItemInfo;

typedef struct {
    OutputBuffer *outgoing;
    char username[32];
    RoomInfo room, rooms[CLIENT_ROOM_LIMIT];
    int room_count;
    ItemInfo item;
    int64_t next_status_ms;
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
int64_t client_min_bid(const ItemInfo *item);
void client_price_text(char output[32], int64_t price);
int client_seconds_left(const ClientState *state);

#endif
