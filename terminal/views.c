#include "views.h"

#include <curses.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const char *item_label(ItemStatus status)
{
    switch (status) {
    case ITEM_ACTIVE: return "Đang đấu giá";
    case ITEM_NEXT: return "Tiếp theo";
    case ITEM_WAIT: return "Chờ";
    case ITEM_SOLD: return "Đã bán";
    case ITEM_UNSOLD: return "Chưa bán";
    default: return "Không có phiên";
    }
}

static int item_color(ItemStatus status)
{
    switch (status) {
    case ITEM_ACTIVE: return GOOD;
    case ITEM_NEXT: return ACCENT;
    case ITEM_SOLD: return PURPLE;
    default: return 0;
    }
}

static void selected_line(int row, int col, int width)
{
    style(SELECTED, A_BOLD);
    mvhline(row, col, ' ', width);
}

static void price_at(int row, int col, int width, int pair, const char *label, int64_t price)
{
    char amount[32];
    client_price_text(amount, price);
    text_at(row, col, width, pair, A_BOLD, "%s  %s", label, amount);
}

static const char *leader_name(const ClientState *state)
{
    if (state->item.leader[0] == '\0' || strcmp(state->item.leader, "-") == 0)
        return "Chưa có";
    if (strcmp(state->item.leader, state->username) == 0)
        return "Bạn";
    return state->item.leader;
}

void draw_personal_update(const ClientState *state)
{
    if (state->room.id == 0)
        return;

    const PersonalUpdate *update = &state->personal;
    if (update->kind == PERSONAL_WON || update->kind == PERSONAL_BOUGHT) {
        char amount[32];
        client_price_text(amount, update->price);
        text_at(2, 2, COLS - 4, GOOD, A_BOLD, "%s #%" PRId64 " · %s",
                update->kind == PERSONAL_WON ? "Bạn đã thắng" : "Bạn đã mua ngay",
                update->item_id, amount);
    } else if (state->item.id != 0 && strcmp(state->item.leader, state->username) == 0) {
        text_at(2, 2, COLS - 4, GOOD, A_BOLD, "Bạn đang dẫn đầu");
    } else if (update->kind == PERSONAL_OUTBID && update->item_id == state->item.id) {
        text_at(2, 2, COLS - 4, WARN, A_BOLD, "Bạn vừa bị vượt giá");
    }
}

void draw_rooms(const TerminalUI *ui, const ClientState *state)
{
    text_at(3, 2, COLS - 4, ACCENT, A_BOLD, "PHÒNG ĐẤU GIÁ");
    text_at(4, 2, COLS - 4, 0, A_DIM, "%d phòng trên máy chủ", state->room_count);
    rule(5);
    if (state->room_count == 0) {
        text_at(7, 2, COLS - 4, 0, A_BOLD, "Chưa có phòng đấu giá.");
        text_at(8, 2, COLS - 4, 0, 0, "Nhấn C để tạo phòng đầu tiên.");
        return;
    }

    int visible = (LINES - 10) / 2;
    int first = ui->selected_room < visible ? 0 : ui->selected_room - visible + 1;
    for (int i = first; i < state->room_count && i < first + visible; i++) {
        const RoomInfo *room = &state->rooms[i];
        bool selected = i == ui->selected_room;
        int row = 6 + 2 * (i - first);
        int status_col = COLS >= 72 ? COLS - 31 : COLS - 17;
        if (selected)
            selected_line(row, 2, status_col - 3);
        text_at(row, 3, status_col - 4, selected ? SELECTED : 0, A_BOLD, "%s #%02d  %s",
                selected ? "›" : " ", room->id, room->name);
        text_at(row, status_col, COLS - status_col - 1, item_color(room->status),
                room->status == ITEM_ACTIVE ? A_BOLD : A_DIM, "%s", item_label(room->status));

        if (room->active_name[0] != '\0')
            text_at(row + 1, 5, COLS - 18, 0, A_DIM, "%s", room->active_name);
        text_at(row + 1, COLS - 12, 11, 0, A_DIM, "%d người", room->people);
    }
}

void draw_countdown(const ClientState *state, int row, int col, int width)
{
    int seconds = client_seconds_left(state);
    if (seconds < 0) {
        text_at(row, col, width, WARN, A_BOLD, "Đang đồng bộ thời gian…");
        return;
    }

    const char *stage = state->item.warnings == 0 ? "Chờ cảnh báo" :
                        state->item.warnings == 2 ? "Cảnh báo cuối / chốt" : "Cảnh báo tiếp";
    text_at(row, col, width, WARN, A_BOLD, "%s  %02d:%02d  ·  %d/3",
            stage, seconds / 60, seconds % 60, state->item.warnings);
}

static void queue_preview(const ClientState *state, int col)
{
    int width = COLS - col - 2;
    text_at(5, col, width, ACCENT, A_BOLD, "HÀNG ĐỢI · %d chờ", state->item.waiting);
    if (state->queue_count == 0)
        text_at(7, col, width, 0, A_DIM, "Hàng đợi trống");

    size_t visible = state->queue_count;
    if (LINES < 28 && visible > 3)
        visible = 3;
    for (size_t i = 0; i < visible; i++) {
        const ItemSummary *item = &state->queue[i];
        int row = 7 + (int)i * 2;
        if (item->status == ITEM_ACTIVE)
            selected_line(row, col, width);
        text_at(row, col, width, item->status == ITEM_ACTIVE ? SELECTED : 0,
                item->status == ITEM_ACTIVE ? A_BOLD : 0,
                "%s#%02zu %s", item->status == ITEM_ACTIVE ? "●" : " ", item->position, item->name);
        text_at(row + 1, col + 3, width - 3, item_color(item->status),
                item->status == ITEM_WAIT ? A_DIM : 0, "%s", item_label(item->status));
    }
    if (state->last_closed.id != 0) {
        const ItemSummary *item = &state->last_closed;
        int row = visible == 0 ? 9 : 7 + (int)visible * 2;
        text_at(row, col, width, item_color(item->status), A_DIM,
                "%s #%02zu · %s", item_label(item->status), item->position, item->name);
    }
}

static int room_section(int row, int width, const char *title)
{
    style(ACCENT, A_DIM);
    mvhline(row, 2, ACS_HLINE, width);
    text_at(row, 2, width, ACCENT, A_BOLD, "%s  ", title);
    return row + 1;
}

static void draw_activity(const ClientState *state, int row, int width)
{
    row = room_section(row, width, "DIỄN BIẾN ĐẤU GIÁ");
    if (state->activity_count == 0)
        text_at(row, 2, width, 0, A_DIM, "Chưa có sự kiện.");
    for (int i = 0; i < state->activity_count && row < LINES - 4; i++, row++) {
        int index = (state->activity_next - 1 - i + CLIENT_LOG_LIMIT) % CLIENT_LOG_LIMIT;
        const Activity *entry = &state->activity[index];
        int pair = ACCENT;
        switch (entry->kind) {
        case ACTIVITY_BID: pair = GOOD; break;
        case ACTIVITY_OUTBID: case ACTIVITY_WARNING: pair = WARN; break;
        case ACTIVITY_BOUGHT: case ACTIVITY_WON: pair = PURPLE; break;
        case ACTIVITY_UNSOLD: pair = 0; break;
        case ACTIVITY_OPEN: break;
        }

        char clock[16] = "";
        struct tm local;
        if (localtime_r(&entry->timestamp, &local) != NULL)
            strftime(clock, sizeof(clock), "%H:%M:%S", &local);
        text_at(row, 2, 9, 0, A_DIM, "%s", clock);
        const char *end = line_end(entry->text, width - 10);
        text_at(row, 12, width - 10, pair, i == 0 ? A_BOLD : 0,
                "%.*s", (int)(end - entry->text), entry->text);
        if (*end != '\0' && row + 1 < LINES - 4) {
            row++;
            text_at(row, 12, width - 10, pair, 0, "%s", end + strspn(end, " "));
        }
    }
}

enum { PRICE_COLUMN_GAP = 2 };

typedef struct {
    const char *label;
    int color;
    char value[32];
} RoomPrice;

static void draw_room_prices(int row, int width, const RoomPrice prices[4],
                             bool grid, bool inline_grid, bool spacious)
{
    int column_width = (width - PRICE_COLUMN_GAP) / 2;
    for (int i = 0; i < 4; i++) {
        const RoomPrice *price = &prices[i];
        if (!grid) {
            text_at(row + i, 2, width, price->color, A_BOLD, "%s  %s", price->label, price->value);
            continue;
        }
        int col = 2 + (i % 2) * (column_width + PRICE_COLUMN_GAP);
        int price_row = row + (i / 2) * (inline_grid ? 1 : spacious ? 3 : 2);
        if (inline_grid) {
            text_at(price_row, col, column_width, price->color, A_BOLD,
                    "%s %s", price->label, price->value);
        } else {
            text_at(price_row, col, column_width, 0, A_DIM, "%s", price->label);
            text_at(price_row + 1, col, column_width, price->color, A_BOLD, "%s", price->value);
        }
    }
}

static int draw_item_information(const ItemInfo *item, int width, int description_rows)
{
    int row = room_section(5, width, "THÔNG TIN VẬT PHẨM");
    text_at(row++, 2, width, 0, A_BOLD, "#%" PRId64 "  %s", item->id, item->name);
    text_at(row++, 2, width, 0, 0, "Người bán  %s", item->seller);
    const char *description = item->description;
    for (int i = 0; i < description_rows && *description != '\0'; i++) {
        bool last = i + 1 == description_rows;
        const char *end = line_end(description, last ? width - 1 : width);
        text_at(row++, 2, width, 0, A_DIM, "%.*s%s", (int)(end - description), description,
                last && *end != '\0' ? "…" : "");
        description = end + strspn(end, " ");
    }
    return row;
}

static int draw_room_status(const ClientState *state, int row, int width, bool tight)
{
    row = room_section(row, width, "TRẠNG THÁI ĐẤU GIÁ");
    const char *leader = leader_name(state);
    bool my_lead = state->username[0] != '\0' &&
                   strcmp(state->item.leader, state->username) == 0;
    if (tight) {
        int seconds = client_seconds_left(state);
        if (seconds >= 0)
            text_at(row - 1, 2 + width - 13, 13, WARN, A_BOLD, "%02d:%02d · %d/3",
                    seconds / 60, seconds % 60, state->item.warnings);
        else
            text_at(row - 1, 2 + width - 13, 13, WARN, 0, "Đang đồng bộ");
    }
    text_at(row++, 2, width, my_lead ? GOOD : 0, A_BOLD, "Dẫn đầu  %s", leader);
    if (!tight)
        draw_countdown(state, row++, 2, width);
    return row;
}

void draw_room(const ClientState *state)
{
    const ItemInfo *item = &state->item;
    const bool wide = COLS >= 76 && LINES >= 23;
    const bool compact = LINES < 24;
    const bool prefer_inline = LINES <= 24;
    const bool spacious = LINES >= 32;
    int queue_col = wide ? COLS * 57 / 100 : COLS;
    if (queue_col < 46)
        queue_col = 46;
    const int width = queue_col - 4;

    text_at(3, 2, COLS - 4, ACCENT, A_BOLD, "PHÒNG #%02d · %s", state->room.id, state->room.name);
    rule(4);
    if (wide)
        queue_preview(state, queue_col);

    if (item->id == 0) {
        room_section(5, width, "THÔNG TIN VẬT PHẨM");
        text_at(6, 2, width, 0, A_BOLD, "Chưa có vật phẩm đang bán.");
        text_at(7, 2, width, 0, 0, "S Đăng bán   Q Xem danh mục");
        draw_activity(state, 9, width);
        return;
    }

    RoomPrice prices[4] = {
        {.label = "Khởi điểm", .value = "—"},
        {.label = "Hiện tại", .color = GOOD},
        {.label = "Mua ngay", .color = PURPLE},
        {.label = prefer_inline ? "Tối thiểu" : "Đặt tối thiểu", .color = ACCENT, .value = "—"}
    };
    if (state->queue_count > 0 && state->queue[0].id == item->id)
        client_price_text(prices[0].value, state->queue[0].starting_price);
    client_price_text(prices[1].value, item->price);
    client_price_text(prices[2].value, item->buy_now);
    if (item->price <= INT64_MAX - AUCTION_BID_INCREMENT)
        client_price_text(prices[3].value, item->price + AUCTION_BID_INCREMENT);

    bool grid = true;
    bool inline_grid = prefer_inline;
    int column_width = (width - PRICE_COLUMN_GAP) / 2;
    for (size_t i = 0; i < sizeof(prices) / sizeof(prices[0]); i++) {
        const RoomPrice *price = &prices[i];
        char inline_price[64];
        snprintf(inline_price, sizeof(inline_price), "%s %s", price->label, price->value);
        if (*line_end(inline_price, column_width) != '\0')
            inline_grid = false;
        if (*line_end(price->value, column_width) != '\0')
            grid = false;
    }

    bool tight = compact && !inline_grid;
    int row = draw_item_information(item, width, spacious ? 3 : tight ? 0 : 1);
    int price_rows = inline_grid ? 2 : grid && spacious ? 5 : 4;
    int status_rows = tight ? 2 : 3;

    // Reserve the footer and leave space for the activity heading and one entry.
    int gap_rows = LINES - 6 - (row + 1 + price_rows + status_rows);
    int max_gap_rows = spacious ? 6 : 3;
    if (gap_rows < 0)
        gap_rows = 0;
    else if (gap_rows > max_gap_rows)
        gap_rows = max_gap_rows;

    row = room_section(row + (gap_rows + 2) / 3, width, "THÔNG TIN GIÁ");
    draw_room_prices(row, width, prices, grid, inline_grid, spacious);
    row = draw_room_status(state, row + price_rows + (gap_rows + 1) / 3, width, tight);
    draw_activity(state, row + gap_rows / 3, width);
}

void draw_catalog(const TerminalUI *ui, const ClientState *state)
{
    const int status_col = COLS - 17;
    text_at(3, 2, COLS - 4, ACCENT, A_BOLD, "DANH SÁCH VẬT PHẨM");
    text_at(4, 2, COLS - 4, 0, 0, "PHÒNG #%02d · %s", state->room.id, state->room.name);
    text_at(6, 2, status_col - 3, 0, A_DIM, "  #     VẬT PHẨM");
    text_at(6, status_col, 16, 0, A_DIM, "TRẠNG THÁI");
    rule(7);
    if (state->catalog_total == 0) {
        text_at(9, 2, COLS - 4, 0, A_DIM, "Phòng chưa có vật phẩm.");
        return;
    }

    size_t offset = (ui->selected_item / AUCTION_PAGE_SIZE) * AUCTION_PAGE_SIZE;
    if (offset != state->catalog_offset || state->catalog_count == 0) {
        text_at(9, 2, COLS - 4, 0, A_DIM, "Đang tải danh sách…");
        return;
    }

    size_t visible = (size_t)(LINES - 13);
    size_t selected = ui->selected_item - offset;
    size_t first = selected < visible ? 0 : selected - visible + 1;
    for (size_t i = first; i < state->catalog_count && i < first + visible; i++) {
        const ItemSummary *item = &state->catalog[i];
        bool focus = i == selected;
        int row = 8 + (int)(i - first);
        if (focus)
            selected_line(row, 2, status_col - 3);
        text_at(row, 3, status_col - 4, focus ? SELECTED : 0, focus ? A_BOLD : 0,
                "%s #%02zu   %s", focus ? "›" : " ", item->position, item->name);
        text_at(row, status_col, 16, item_color(item->status),
                item->status == ITEM_WAIT ? A_DIM : 0, "%s", item_label(item->status));
    }
    text_at(4, COLS - 16, 14, 0, A_DIM, "%zu / %zu", ui->selected_item + 1, state->catalog_total);
}

static void detail_line(int *row, int scroll, int pair, int attributes, const char *label,
                        const char *value)
{
    int display_row = (*row)++ - scroll;
    if (scroll >= 0 && display_row >= 5 && display_row < LINES - 4)
        text_at(display_row, 2, COLS - 4, pair, attributes, "%s%s", label, value);
}

static void detail_wrap(int *row, int scroll, int pair, int attributes, const char *value)
{
    while (*value != '\0') {
        const char *end = line_end(value, COLS - 4);
        char line[256];
        snprintf(line, sizeof(line), "%.*s", (int)(end - value), value);
        detail_line(row, scroll, pair, attributes, "", line);
        value = end + strspn(end, " ");
    }
}

int detail_body(const ItemDetail *detail, int scroll)
{
    const ItemSummary *item = &detail->item;
    char value[64];
    int row = 5;
    detail_wrap(&row, scroll, ACCENT, A_BOLD, item->name);
    detail_line(&row, scroll, item_color(item->status), A_BOLD, "", item_label(item->status));
    detail_line(&row, scroll, 0, 0, "Người bán  ", detail->seller);
    if (detail->queue_position > 0) {
        snprintf(value, sizeof(value), "%zu", detail->queue_position);
        detail_line(&row, scroll, 0, 0, "Vị trí hàng đợi  ", value);
    }
    client_price_text(value, item->starting_price);
    detail_line(&row, scroll, 0, 0, "Giá khởi điểm  ", value);
    client_price_text(value, detail->buy_now);
    detail_line(&row, scroll, ACCENT, 0, "Giá mua ngay  ", value);
    if (item->status == ITEM_SOLD) {
        client_price_text(value, detail->sold_price);
        detail_line(&row, scroll, GOOD, A_BOLD, "Giá chốt  ", value);
        detail_line(&row, scroll, GOOD, A_BOLD, "Người mua  ", detail->buyer);
    }
    row++;
    detail_wrap(&row, scroll, 0, 0, detail->description);
    return row;
}

void draw_item_detail(const TerminalUI *ui, const ClientState *state)
{
    text_at(3, 2, COLS - 4, ACCENT, A_BOLD, "CHI TIẾT VẬT PHẨM #%" PRId64, ui->detail_id);
    rule(4);
    if (state->detail.item.id != ui->detail_id) {
        text_at(6, 2, COLS - 4, 0, A_DIM, "Đang tải thông tin…");
        return;
    }
    detail_body(&state->detail, ui->detail_scroll);
}

void draw_result(const ClientState *state)
{
    const AuctionResult *result = &state->result;
    bool sold = result->kind != RESULT_UNSOLD;
    int width = COLS > 68 ? 62 : COLS - 6;
    int left = (COLS - width) / 2;
    int pair = sold ? PURPLE : WARN;
    style(pair, A_BOLD);
    mvhline(5, left + 1, ACS_HLINE, width - 2);
    mvhline(13, left + 1, ACS_HLINE, width - 2);
    mvvline(6, left, ACS_VLINE, 7);
    mvvline(6, left + width - 1, ACS_VLINE, 7);
    mvaddch(5, left, ACS_ULCORNER);
    mvaddch(5, left + width - 1, ACS_URCORNER);
    mvaddch(13, left, ACS_LLCORNER);
    mvaddch(13, left + width - 1, ACS_LRCORNER);

    const char *title = result->kind == RESULT_BUY_NOW ? "ĐÃ MUA NGAY" :
                        sold ? "ĐẤU GIÁ KẾT THÚC" : "KẾT THÚC · CHƯA BÁN";
    text_at(6, left + 3, width - 6, pair, A_BOLD, "%s", title);
    char label[112];
    snprintf(label, sizeof(label), "#%" PRId64 "  %s", result->id, result->name);
    const char *split = line_end(label, width - 6);
    text_at(7, left + 3, width - 6, 0, A_BOLD, "%.*s", (int)(split - label), label);
    if (*split != '\0')
        text_at(8, left + 3, width - 6, 0, A_BOLD, "%s", split + strspn(split, " "));
    if (sold) {
        text_at(9, left + 3, width - 6, GOOD, A_BOLD, "%s  %s",
                result->kind == RESULT_BUY_NOW ? "Người mua" : "Người thắng", result->buyer);
        price_at(10, left + 3, width - 6, GOOD,
                 result->kind == RESULT_BUY_NOW ? "Giá mua ngay" : "Giá thắng", result->price);
    } else {
        text_at(9, left + 3, width - 6, 0, 0, "Phiên kết thúc khi chưa có lượt đặt giá.");
    }
    if (result->kind != RESULT_BUY_NOW)
        text_at(12, left + 3, width - 6, WARN, 0, "Cảnh báo  3/3");

    if (state->item.id != 0 && state->item.id != result->id)
        text_at(15, 2, COLS - 4, ACCENT, A_BOLD, "Đã mở món tiếp theo · %s", state->item.name);
    else if (state->item.id == 0)
        text_at(15, 2, COLS - 4, 0, A_DIM, "Hàng đợi đã hết.");
}
