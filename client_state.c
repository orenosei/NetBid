#include "client_state.h"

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
    entry->timestamp = time(NULL);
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
    case ACTION_ROOMS:  strcpy(line, "LOBBY"); break;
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
    if (!state->connected || state->username[0] == '\0' ||
        state->pending != ACTION_NONE || now < state->next_status_ms)
        return;

    if (state->room.id != 0) {
        if (queue_line(state->outgoing, "STATUS") && queue_line(state->outgoing, "QUEUE"))
            state->next_status_ms = now + 2000;
    } else if (queue_line(state->outgoing, "LOBBY")) {
        state->next_status_ms = now + 3000;
    }
}

void client_catalog_page(ClientState *state, size_t offset)
{
    int64_t now = now_ms();
    if (!state->connected || state->catalog_loading || state->room.id == 0 ||
        (offset == state->catalog_offset && now < state->next_catalog_ms))
        return;

    char command[48];
    snprintf(command, sizeof(command), "ITEMS %zu", offset);
    if (queue_line(state->outgoing, command)) {
        state->catalog_loading = true;
        state->next_catalog_ms = now + 2000;
    }
}

void client_item_detail(ClientState *state, int64_t id)
{
    int64_t now = now_ms();
    if (!state->connected || id <= 0 || (id == state->requested_detail && now < state->next_detail_ms))
        return;

    char command[48];
    snprintf(command, sizeof(command), "ITEM %" PRId64, id);
    if (queue_line(state->outgoing, command)) {
        state->requested_detail = id;
        state->next_detail_ms = now + 2000;
    }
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
    state->result = (AuctionResult){0};
    state->queue_count = state->catalog_count = state->catalog_total = 0;
    state->catalog_expected = state->catalog_offset = 0;
    state->catalog_loading = false;
    state->next_catalog_ms = state->next_detail_ms = 0;
    state->requested_detail = 0;
    state->detail = (ItemDetail){0};
    state->last_closed = (ItemSummary){0};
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
        ItemInfo item = {.id = id};
        int position = 0;
        if (sscanf(args, "%" SCNd64 " %" SCNd64 " %31s | %n",
                   &item.price, &item.buy_now, item.seller, &position) == 3 && position > 0) {
            const char *name = args + position;
            const char *separator = strstr(name, " | ");
            if (separator != NULL) {
                snprintf(item.name, sizeof(item.name), "%.*s", (int)(separator - name), name);
                snprintf(item.description, sizeof(item.description), "%s", separator + 3);
                strcpy(item.leader, "-");
                state->item = item;
                client_price_text(amount, item.price);
                record(state, ACTIVITY_OPEN, "Mở #%" PRId64 " · %s · %s", id, amount, item.name);
            }
        }
        client_refresh(state);
        state->next_catalog_ms = state->next_detail_ms = 0;
        return;
    }
    if (strcmp(event, "BID_UPDATED") == 0 &&
        sscanf(args, "%" SCNd64 " %31s", &price, user) == 2) {
        bool my_bid = strcmp(user, state->username) == 0;
        bool outbid = !my_bid && state->item.id == id &&
                      strcmp(state->item.leader, state->username) == 0;
        if (my_bid)
            state->personal = (PersonalUpdate){0};
        if (state->item.id == id) {
            if (outbid)
                state->personal = (PersonalUpdate){PERSONAL_OUTBID, id, price};
            state->item.price = price;
            state->item.warnings = 0;
            state->item.deadline_ms = 0;
            strcpy(state->item.leader, user);
        }
        client_price_text(amount, price);
        record(state, outbid ? ACTIVITY_OUTBID : ACTIVITY_BID,
               "%s đặt %s%s", my_bid ? "Bạn" : user, amount,
               outbid ? " · Vượt giá của bạn" : "");
    } else if (strcmp(event, "WARNING") == 0 &&
               sscanf(args, "%d %" SCNd64 " %31s", &warning, &price, user) == 3) {
        if (state->item.id == id) {
            state->item.warnings = warning;
            state->item.deadline_ms = 0;
        }
        if (warning == 2) {
            if (strcmp(user, "-") != 0) {
                client_price_text(amount, price);
                record(state, ACTIVITY_WARNING, "Sắp chốt #%" PRId64 " · %s dẫn đầu · %s",
                       id, user, amount);
            } else {
                record(state, ACTIVITY_WARNING, "Sắp chốt #%" PRId64 " · Chưa có lượt đặt", id);
            }
        }
    } else if (strcmp(event, "SOLD") == 0 &&
               sscanf(args, "%31s %" SCNd64 " %15s", user, &price, method) == 3) {
        bool buy_now = strcmp(method, "BUY_NOW") == 0;
        if (strcmp(user, state->username) == 0)
            state->personal = (PersonalUpdate){buy_now ? PERSONAL_BOUGHT : PERSONAL_WON,
                                              id, price};
        else if (state->personal.kind == PERSONAL_OUTBID && state->personal.item_id == id)
            state->personal = (PersonalUpdate){0};

        const char *name = strstr(args, " | ");
        state->result = (AuctionResult){.kind = buy_now ? RESULT_BUY_NOW : RESULT_AUCTION,
                                        .id = id, .price = price};
        strcpy(state->result.buyer, user);
        snprintf(state->result.name, sizeof(state->result.name), "%s",
                 name != NULL ? name + 3 : state->item.id == id ? state->item.name : "");
        state->item = (ItemInfo){0};
        client_price_text(amount, price);
        record(state, buy_now ? ACTIVITY_BOUGHT : ACTIVITY_WON, "%s %s #%" PRId64 " · %s",
               user, buy_now ? "mua ngay" : "thắng", id, amount);
    } else if (strcmp(event, "UNSOLD") == 0) {
        const char *name = strstr(args, " | ");
        state->result = (AuctionResult){.kind = RESULT_UNSOLD, .id = id};
        snprintf(state->result.name, sizeof(state->result.name), "%s",
                 name != NULL ? name + 3 : state->item.id == id ? state->item.name : "");
        state->item = (ItemInfo){0};
        record(state, ACTIVITY_UNSOLD, "#%" PRId64 " hết giờ, chưa bán.", id);
    } else {
        return;
    }
    client_refresh(state);
    state->next_catalog_ms = state->next_detail_ms = 0;
}

static void receive_error(ClientState *state, const char *code)
{
    static const struct { const char *code, *text; } errors[] = {
        {"INVALID_LOGIN", "Sai tài khoản hoặc mật khẩu."},
        {"ACCOUNT_IN_USE", "Tài khoản đang dùng ở một kết nối khác."},
        {"ROOM_NOT_FOUND", "Phòng này không còn trong danh sách."},
        {"ROOM_LIMIT", "Máy chủ đã đạt giới hạn số phòng."},
        {"LEAVE_CURRENT_ROOM_FIRST", "Hãy rời phòng hiện tại trước."},
        {"ITEM_NOT_FOUND", "Không tìm thấy vật phẩm trong phòng."},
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

static ItemStatus parse_item_status(const char *value)
{
    if (strcmp(value, "ACTIVE") == 0) return ITEM_ACTIVE;
    if (strcmp(value, "NEXT") == 0) return ITEM_NEXT;
    if (strcmp(value, "WAIT") == 0) return ITEM_WAIT;
    if (strcmp(value, "SOLD") == 0) return ITEM_SOLD;
    if (strcmp(value, "UNSOLD") == 0) return ITEM_UNSOLD;
    return ITEM_UNKNOWN;
}

static void receive_lobby(ClientState *state, const char *args)
{
    if (state->lobby_count >= state->lobby_expected)
        return;

    RoomInfo room = {0};
    char status[12];
    int position = 0;
    if (sscanf(args, "%d %d %11s | %n", &room.id, &room.people, status, &position) != 3 ||
        position == 0)
        return;
    const char *name = args + position;
    const char *separator = strstr(name, " | ");
    if (separator == NULL) {
        // The empty active name leaves the trailing separator at the end.
        separator = strstr(name, " |");
        if (separator == NULL)
            return;
    } else {
        snprintf(room.active_name, sizeof(room.active_name), "%s", separator + 3);
    }
    snprintf(room.name, sizeof(room.name), "%.*s", (int)(separator - name), name);
    room.status = parse_item_status(status);
    state->lobby_buffer[state->lobby_count++] = room;
    if (state->lobby_count == state->lobby_expected) {
        memcpy(state->rooms, state->lobby_buffer, state->lobby_count * sizeof(RoomInfo));
        state->room_count = (int)state->lobby_count;
    }
}

static void receive_list_header(ClientState *state, const char *args, bool preview)
{
    int room;
    size_t offset, total, count;
    if (sscanf(args, "%d %zu %zu %zu", &room, &offset, &total, &count) != 4 ||
        room != state->room.id)
        return;
    state->catalog_total = total;
    if (preview) {
        state->queue_count = 0;
    } else {
        state->catalog_offset = offset;
        state->catalog_count = 0;
        state->catalog_expected = count;
        state->catalog_loading = count > 0;
    }
}

static void receive_list_item(ClientState *state, const char *args, const char *list)
{
    int room, name_position = 0;
    char status[12];
    ItemSummary row = {0};
    if (sscanf(args, "%d %zu %" SCNd64 " %11s %" SCNd64 " | %n",
               &room, &row.position, &row.id, status, &row.starting_price, &name_position) != 5 ||
        name_position == 0 || room != state->room.id)
        return;
    row.status = parse_item_status(status);
    snprintf(row.name, sizeof(row.name), "%s", args + name_position);
    if (strcmp(list, "RECENT") == 0) {
        state->last_closed = row;
    } else if (strcmp(list, "QUEUE") == 0) {
        if (state->queue_count < AUCTION_PREVIEW_SIZE)
            state->queue[state->queue_count++] = row;
    } else if (state->catalog_count < AUCTION_PAGE_SIZE) {
        state->catalog[state->catalog_count++] = row;
        if (state->catalog_count >= state->catalog_expected)
            state->catalog_loading = false;
    }
}

static void receive_detail(ClientState *state, const char *args)
{
    ItemDetail detail = {0};
    int room, name_position = 0;
    char status[12];
    if (sscanf(args, "%d %zu %" SCNd64 " %11s %zu %" SCNd64 " %" SCNd64
               " %" SCNd64 " %31s %31s | %n", &room, &detail.item.position, &detail.item.id,
               status, &detail.queue_position, &detail.item.starting_price,
               &detail.buy_now, &detail.sold_price, detail.seller, detail.buyer, &name_position) != 10 ||
        room != state->room.id || name_position == 0)
        return;
    const char *name = args + name_position;
    const char *separator = strstr(name, " | ");
    if (separator == NULL)
        return;
    detail.item.status = parse_item_status(status);
    snprintf(detail.item.name, sizeof(detail.item.name), "%.*s", (int)(separator - name), name);
    snprintf(detail.description, sizeof(detail.description), "%s", separator + 3);
    state->detail = detail;
}

static void receive_ok(ClientState *state, const char *command, const char *args)
{
    if (strcmp(command, "STATUS") == 0) {
        receive_status(state, args);
        return;
    }

    static const char *const commands[] = {
        [ACTION_LOGIN] = "LOGIN", [ACTION_ROOMS] = "LOBBY",
        [ACTION_CREATE] = "CREATE", [ACTION_JOIN] = "JOIN",
        [ACTION_LEAVE] = "LEAVE", [ACTION_LOGOUT] = "LOGOUT",
        [ACTION_SELL] = "SELL", [ACTION_BID] = "BID", [ACTION_BUY] = "BUY"
    };
    if (state->pending != ACTION_NONE && strcmp(command, commands[state->pending]) == 0) {
        state->pending = ACTION_NONE;
        state->last_action_ok = true;
        client_notice(state, NOTICE_INFO, "");
    }
    if (strcmp(command, "LOBBY") == 0) {
        size_t count;
        if (sscanf(args, "%zu", &count) == 1 && count <= CLIENT_ROOM_LIMIT) {
            state->lobby_count = 0;
            state->lobby_expected = count;
            if (count == 0)
                state->room_count = 0;
        }
    } else if (strcmp(command, "QUEUE") == 0 || strcmp(command, "ITEMS") == 0) {
        receive_list_header(state, args, strcmp(command, "QUEUE") == 0);
    } else if (strcmp(command, "ITEM") == 0) {
        receive_detail(state, args);
    } else if (strcmp(command, "LOGIN") == 0) {
        snprintf(state->username, sizeof(state->username), "%.31s", args);
        client_notice(state, NOTICE_OK, "Đăng nhập thành công.");
        client_refresh(state);
    } else if (strcmp(command, "CREATE") == 0 || strcmp(command, "JOIN") == 0) {
        reset_room(state);
        sscanf(args, "%d | %64[^\n]", &state->room.id, state->room.name);
        client_refresh(state);
    } else if (strcmp(command, "LEAVE") == 0) {
        reset_room(state);
        client_refresh(state);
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
    if (strncmp(line, "LOBBY ", 6) == 0) {
        receive_lobby(state, line + 6);
    } else if (strncmp(line, "QUEUE ", 6) == 0) {
        receive_list_item(state, line + 6, "QUEUE");
    } else if (strncmp(line, "ITEMS ", 6) == 0) {
        receive_list_item(state, line + 6, "ITEMS");
    } else if (strncmp(line, "RECENT ", 7) == 0) {
        receive_list_item(state, line + 7, "RECENT");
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
