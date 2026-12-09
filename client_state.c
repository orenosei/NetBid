#include "client_state.h"
#include "auction.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static int64_t now_ms(void)
{
    struct timespec now = {0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

void client_notice(ClientState *state, NoticeKind kind, const char *text)
{
    state->notice_kind = kind;
    snprintf(state->notice, sizeof(state->notice), "%s", text);
}

void client_price_text(char output[32], int64_t price)
{
    char digits[24];
    snprintf(digits, sizeof(digits), "%" PRId64, price);
    size_t length = strlen(digits);
    char *next = output;
    for (size_t i = 0; i < length; i++) {
        if (i > 0 && (length - i) % 3 == 0)
            *next++ = '.';
        *next++ = digits[i];
    }
    strcpy(next, " đ");
}

static void record(ClientState *state, ActivityKind kind, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    Activity *entry = &state->activity[state->activity_next];
    entry->kind = kind;
    vsnprintf(entry->text, sizeof(entry->text), format, args);
    va_end(args);
    state->activity_next = (state->activity_next + 1) % CLIENT_LOG_LIMIT;
    if (state->activity_count < CLIENT_LOG_LIMIT)
        state->activity_count++;
}

static bool valid_field(const char *text, size_t limit, const char *forbidden)
{
    return text[0] != '\0' && text[strspn(text, " ")] != '\0' &&
           strlen(text) <= limit && strpbrk(text, forbidden) == NULL;
}

static bool digits(const char *text)
{
    return text[0] != '\0' && text[strspn(text, "0123456789")] == '\0';
}

bool client_request(ClientState *state, Action action, int64_t id,
                    const char *const fields[])
{
    if (state->pending != ACTION_NONE)
        return false;

    char line[MAX_LINE];
    switch (action) {
    case ACTION_LOGIN:
        if (!valid_field(fields[0], 31, " |") || !valid_field(fields[1], 63, " |")) {
            client_notice(state, NOTICE_ERROR, "Nhập tài khoản và mật khẩu, không dùng dấu cách.");
            return false;
        }
        snprintf(line, sizeof(line), "LOGIN %s %s", fields[0], fields[1]);
        break;
    case ACTION_CREATE:
        if (!valid_field(fields[0], 64, "|")) {
            client_notice(state, NOTICE_ERROR, "Nhập tên phòng hợp lệ (tối đa 64 byte).");
            return false;
        }
        snprintf(line, sizeof(line), "CREATE %s", fields[0]);
        break;
    case ACTION_SELL:
        if (!valid_field(fields[0], 80, "|") || !valid_field(fields[1], 240, "|") ||
            !digits(fields[2]) || !digits(fields[3])) {
            client_notice(state, NOTICE_ERROR, "Nhập đủ tên, mô tả và hai mức giá bằng chữ số.");
            return false;
        }
        snprintf(line, sizeof(line), "SELL %s %s %s|%s",
                 fields[2], fields[3], fields[0], fields[1]);
        break;
    case ACTION_BID:
        if (!digits(fields[0])) {
            client_notice(state, NOTICE_ERROR, "Nhập giá bằng chữ số, ví dụ 110000.");
            return false;
        }
        snprintf(line, sizeof(line), "BID %" PRId64 " %s", id, fields[0]);
        break;
    case ACTION_BUY:    snprintf(line, sizeof(line), "BUY %" PRId64, id); break;
    case ACTION_JOIN:   snprintf(line, sizeof(line), "JOIN %" PRId64, id); break;
    case ACTION_ROOMS:  strcpy(line, "ROOMS"); break;
    case ACTION_LEAVE:  strcpy(line, "LEAVE"); break;
    case ACTION_LOGOUT: strcpy(line, "LOGOUT"); break;
    default: return false;
    }

    if (!queue_line(state->outgoing, line)) {
        client_notice(state, NOTICE_ERROR, "Hàng đợi gửi đang đầy.");
        return false;
    }
    state->pending = action;
    client_notice(state, NOTICE_INFO, "Đang chờ phản hồi từ máy chủ…");
    return true;
}

void client_refresh(ClientState *state)
{
    state->next_status_ms = 0;
}

void client_tick(ClientState *state)
{
    int64_t now = now_ms();
    if (state->room.id != 0 && state->pending == ACTION_NONE &&
        now >= state->next_status_ms && queue_line(state->outgoing, "STATUS"))
        state->next_status_ms = now + 2000;
}

int64_t client_min_bid(const ItemInfo *item)
{
    if (item->price <= 0 || item->buy_now <= item->price ||
        item->buy_now - item->price <= AUCTION_BID_INCREMENT)
        return 0;
    return item->price + AUCTION_BID_INCREMENT;
}

int client_seconds_left(const ClientState *state)
{
    if (state->item.deadline_ms == 0)
        return -1;
    int64_t remaining = state->item.deadline_ms - now_ms();
    return remaining > 0 ? (int)((remaining + 999) / 1000) : 0;
}

static void reset_room(ClientState *state)
{
    state->room = (RoomInfo){0};
    state->item = (ItemInfo){0};
    state->activity_count = state->activity_next = 0;
    state->personal = (PersonalUpdate){0};
}

static void receive_status(ClientState *state, const char *args)
{
    RoomInfo room = {0};
    ItemInfo item = {0};
    if (sscanf(args, "%d", &room.id) != 1 || room.id != state->room.id)
        return;
    int64_t seconds;
    int text_position = 0;
    if (sscanf(args, "%d %" SCNd64 " %" SCNd64 " %" SCNd64
               " %31s %31s %d %d %" SCNd64 " | %n",
               &room.id, &item.id, &item.price, &item.buy_now, item.seller,
               item.leader, &item.waiting, &item.warnings, &seconds, &text_position) != 9 ||
        text_position == 0) {
        char word[16];
        if (sscanf(args, "%*d %15s", word) == 1 && strcmp(word, "EMPTY") == 0)
            state->item = (ItemInfo){0};
        return;
    }

    const char *name = args + text_position;
    const char *separator = strstr(name, " | ");
    if (separator == NULL || seconds < 0 || seconds > 180)
        return;
    snprintf(item.name, sizeof(item.name), "%.*s", (int)(separator - name), name);
    const char *description = separator + 3;
    const char *next = strstr(description, " | ");
    if (next != NULL) {
        snprintf(item.description, sizeof(item.description), "%.*s",
                 (int)(next - description), description);
        snprintf(item.next_name, sizeof(item.next_name), "%s", next + 3);
    } else {
        snprintf(item.description, sizeof(item.description), "%s", description);
    }

    // STATUS rounds up to seconds. Keep an existing estimate while it fits
    // the next response so the visible countdown does not jump every refresh.
    int64_t now = now_ms();
    item.deadline_ms = now + seconds * 1000;
    if (item.id == state->item.id && item.price == state->item.price &&
        item.warnings == state->item.warnings && state->item.deadline_ms != 0 &&
        (seconds == 0 || state->item.deadline_ms >= item.deadline_ms - 1000) &&
        state->item.deadline_ms <= item.deadline_ms)
        item.deadline_ms = state->item.deadline_ms;
    state->item = item;
}

static void receive_event(ClientState *state, const char *event, const char *args)
{
    int room;
    int64_t id;
    int text_position = 0;
    if (sscanf(args, "%d %" SCNd64 " %n", &room, &id, &text_position) != 2 ||
        room != state->room.id)
        return;
    args += text_position;

    int64_t price;
    int warning;
    char user[32], method[16], amount[32];
    if (strcmp(event, "ITEM_OPEN") == 0) {
        client_refresh(state);
        return;
    }
    if (strcmp(event, "BID_UPDATED") == 0 &&
        sscanf(args, "%" SCNd64 " %31s", &price, user) == 2) {
        bool my_bid = strcmp(user, state->username) == 0;
        if (my_bid)
            state->personal = (PersonalUpdate){0};
        if (state->item.id == id) {
            if (!my_bid && strcmp(state->item.leader, state->username) == 0)
                state->personal = (PersonalUpdate){PERSONAL_OUTBID, id, price};
            state->item.price = price;
            state->item.warnings = 0;
            state->item.deadline_ms = 0;
            strcpy(state->item.leader, user);
        }
        client_price_text(amount, price);
        record(state, ACTIVITY_BID, "%s đặt %s", my_bid ? "Bạn" : user, amount);
    } else if (strcmp(event, "WARNING") == 0 &&
               sscanf(args, "%d", &warning) == 1) {
        if (state->item.id == id) {
            state->item.warnings = warning;
            state->item.deadline_ms = 0;
        }
        if (warning == 2)
            record(state, ACTIVITY_WARNING, "Sắp chốt vật phẩm #%" PRId64 ".", id);
    } else if (strcmp(event, "SOLD") == 0 &&
               sscanf(args, "%31s %" SCNd64 " %15s", user, &price, method) == 3) {
        bool buy_now = strcmp(method, "BUY_NOW") == 0;
        if (strcmp(user, state->username) == 0)
            state->personal = (PersonalUpdate){buy_now ? PERSONAL_BOUGHT : PERSONAL_WON,
                                              id, price};
        else if (state->personal.kind == PERSONAL_OUTBID && state->personal.item_id == id)
            state->personal = (PersonalUpdate){0};

        state->item = (ItemInfo){0};
        client_price_text(amount, price);
        record(state, ACTIVITY_RESULT, "%s %s #%" PRId64 " · %s",
               user, buy_now ? "mua ngay" : "thắng", id, amount);
    } else if (strcmp(event, "UNSOLD") == 0) {
        state->item = (ItemInfo){0};
        record(state, ACTIVITY_RESULT, "#%" PRId64 " hết giờ, chưa bán.", id);
    } else {
        return;
    }
    client_refresh(state);
}

static void receive_error(ClientState *state, const char *code)
{
    static const struct { const char *code, *text; } errors[] = {
        {"INVALID_LOGIN", "Sai tài khoản hoặc mật khẩu."},
        {"ACCOUNT_IN_USE", "Tài khoản đang dùng ở một kết nối khác."},
        {"ROOM_NOT_FOUND", "Phòng này không còn trong danh sách."},
        {"ROOM_LIMIT", "Máy chủ đã đạt giới hạn số phòng."},
        {"LEAVE_CURRENT_ROOM_FIRST", "Hãy rời phòng hiện tại trước."},
        {"ITEM_NOT_ACTIVE", "Vật phẩm này đã kết thúc hoặc chưa mở bán."},
        {"BID_TOO_LOW", "Giá đặt phải cao hơn giá hiện tại ít nhất 10.000 đ."},
        {"USE_BUY_NOW", "Giá này đã đạt giá mua ngay. Hãy chọn Mua ngay."},
        {"OWN_ITEM", "Bạn là người bán của vật phẩm này."},
        {"ITEM_LIMIT", "Hàng đợi vật phẩm đã đầy."},
        {"INVALID_PRICE", "Giá phải dương. Giá mua ngay phải từ giá khởi điểm trở lên."},
        {"INVALID_ITEM_TEXT", "Kiểm tra lại tên và mô tả vật phẩm."},
        {"USAGE", "Kiểm tra lại các trường vừa nhập."},
        {"SERVER_FULL", "Máy chủ đã hết chỗ."}
    };
    state->pending = ACTION_NONE;
    state->last_action_ok = false;
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); i++) {
        if (strcmp(code, errors[i].code) == 0) {
            client_notice(state, NOTICE_ERROR, errors[i].text);
            return;
        }
    }
    client_notice(state, NOTICE_ERROR, code);
}

static void receive_ok(ClientState *state, const char *command, const char *args)
{
    if (strcmp(command, "STATUS") == 0) {
        receive_status(state, args);
        return;
    }

    static const char *const commands[] = {
        [ACTION_LOGIN] = "LOGIN", [ACTION_ROOMS] = "ROOMS",
        [ACTION_CREATE] = "CREATE", [ACTION_JOIN] = "JOIN",
        [ACTION_LEAVE] = "LEAVE", [ACTION_LOGOUT] = "LOGOUT",
        [ACTION_SELL] = "SELL", [ACTION_BID] = "BID", [ACTION_BUY] = "BUY"
    };
    if (state->pending != ACTION_NONE && strcmp(command, commands[state->pending]) == 0) {
        state->pending = ACTION_NONE;
        state->last_action_ok = true;
        client_notice(state, NOTICE_INFO, "");
    }
    if (strcmp(command, "LOGIN") == 0) {
        snprintf(state->username, sizeof(state->username), "%.31s", args);
        client_notice(state, NOTICE_OK, "Đăng nhập thành công.");
        queue_line(state->outgoing, "ROOMS");
    } else if (strcmp(command, "ROOMS") == 0) {
        state->room_count = 0;
        if (state->pending == ACTION_NONE)
            client_notice(state, NOTICE_INFO, "Chọn một phòng hoặc tạo phòng mới.");
    } else if (strcmp(command, "CREATE") == 0 || strcmp(command, "JOIN") == 0) {
        reset_room(state);
        sscanf(args, "%d | %64[^\n]", &state->room.id, state->room.name);
        client_refresh(state);
    } else if (strcmp(command, "LEAVE") == 0) {
        reset_room(state);
        queue_line(state->outgoing, "ROOMS");
    } else if (strcmp(command, "LOGOUT") == 0) {
        reset_room(state);
        state->room_count = 0;
        state->username[0] = '\0';
        client_notice(state, NOTICE_OK, "Đã đăng xuất.");
    } else if (strcmp(command, "SELL") == 0) {
        int64_t id;
        int waiting;
        if (sscanf(args, "%" SCNd64 " %d", &id, &waiting) == 2 && waiting > 0)
            client_notice(state, NOTICE_OK, "Đã thêm vào hàng chờ bán.");
        client_refresh(state);
    }
}

bool client_receive(void *context, char *line)
{
    ClientState *state = context;
    char type[16], command[32];
    int position = 0;
    if (strncmp(line, "ROOM ", 5) == 0 && state->room_count < CLIENT_ROOM_LIMIT) {
        RoomInfo room;
        if (sscanf(line + 5, "%d | %64[^\n]", &room.id, room.name) == 2)
            state->rooms[state->room_count++] = room;
    } else if (sscanf(line, "%15s %31s %n", type, command, &position) == 2 && position > 0) {
        if (strcmp(type, "OK") == 0)
            receive_ok(state, command, line + position);
        else if (strcmp(type, "ERR") == 0)
            receive_error(state, command);
        else if (strcmp(type, "EVENT") == 0)
            receive_event(state, command, line + position);
    }
    return true;
}
