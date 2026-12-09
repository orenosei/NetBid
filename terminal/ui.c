#include "ui.h"

#include <curses.h>
#include <inttypes.h>
#include <locale.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>

enum { HEADER = 1, ACCENT, GOOD, WARN, ERROR, SELECTED };

typedef struct {
    const char *title;
    int count;
    const char *labels[4];
    size_t limits[4];
} FormInfo;

static const FormInfo forms[] = {
    [ACTION_LOGIN] = {"ĐĂNG NHẬP", 2, {"Tài khoản", "Mật khẩu"}, {31, 63}},
    [ACTION_CREATE] = {"TẠO PHÒNG", 1, {"Tên phòng"}, {64}},
    [ACTION_SELL] = {"ĐĂNG BÁN", 4, {"Tên vật phẩm", "Mô tả", "Giá khởi điểm (đ)", "Giá mua ngay (đ)"}, {80, 240, 19, 19}},
    [ACTION_BID] = {"ĐẶT GIÁ", 1, {"Giá mới (đ)"}, {19}},
    [ACTION_BUY] = {"XÁC NHẬN MUA NGAY", 0, {NULL}, {0}}
};

static bool colors;
static SCREEN *screen;
static struct termios terminal_settings;

bool terminal_available(void)
{
    const char *term = getenv("TERM");
    return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO) &&
           term != NULL && *term != '\0' && strcmp(term, "dumb") != 0;
}

bool terminal_start(void)
{
    if (setlocale(LC_ALL, "") == NULL || MB_CUR_MAX == 1)
        setlocale(LC_ALL, "en_US.UTF-8");
    if (tcgetattr(STDIN_FILENO, &terminal_settings) != 0)
        return false;
    screen = newterm(NULL, stdout, stdin);
    if (screen == NULL)
        return false;

    cbreak();
    noecho();
    keypad(stdscr, true);
    nodelay(stdscr, true);
    set_escdelay(25);
    curs_set(0);

    colors = has_colors() && start_color() == OK;
    if (colors) {
        use_default_colors();
        init_pair(HEADER, COLOR_WHITE, COLOR_BLUE);
        init_pair(ACCENT, COLOR_CYAN, -1);
        init_pair(GOOD, COLOR_GREEN, -1);
        init_pair(WARN, COLOR_YELLOW, -1);
        init_pair(ERROR, COLOR_RED, -1);
        init_pair(SELECTED, COLOR_BLACK, COLOR_CYAN);
    }
    return true;
}

void terminal_stop(void)
{
    endwin();
    delscreen(screen);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &terminal_settings);
}

static void style(int pair, int attributes)
{
    if (!colors && pair == SELECTED)
        attributes |= A_REVERSE;
    attrset(attributes | (colors && pair != 0 ? COLOR_PAIR(pair) : 0));
}

static void text_at(int row, int col, int width, int pair, int attributes,
                    const char *format, ...)
{
    if (row < 0 || row >= LINES || col >= COLS - 1 || width <= 0)
        return;
    if (width > COLS - col - 1)
        width = COLS - col - 1;

    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    wchar_t clipped[512];
    mbstate_t conversion = {0};
    const char *next = text;
    int count = 0, cells = 0;
    while (*next != '\0') {
        wchar_t letter;
        size_t bytes = mbrtowc(&letter, next, MB_CUR_MAX, &conversion);
        if (bytes == (size_t)-1 || bytes == (size_t)-2) {
            letter = L'?';
            bytes = 1;
            conversion = (mbstate_t){0};
        }
        int columns = wcwidth(letter);
        if (columns < 0) {
            columns = 1;
            letter = L'?';
        }
        if (cells + columns > width)
            break;
        clipped[count++] = letter;
        cells += columns;
        next += bytes;
    }
    style(pair, attributes);
    if (count > 0)
        mvaddnwstr(row, col, clipped, count);
}

static void rule(int row)
{
    style(ACCENT, A_DIM);
    mvhline(row, 2, ACS_HLINE, COLS - 4);
}

static void open_form(TerminalUI *ui, Action form, const ClientState *state)
{
    ui->form = form;
    ui->field = 0;
    ui->submitted = false;
    memset(ui->values, 0, sizeof(ui->values));
    ui->target = state->item.id;
}

static void sync_form(TerminalUI *ui, ClientState *state)
{
    if (ui->submitted && state->pending == ACTION_NONE) {
        ui->submitted = false;
        if (state->last_action_ok)
            open_form(ui, ACTION_NONE, state);
        else if (ui->form == ACTION_LOGIN) {
            memset(ui->values[1], 0, sizeof(ui->values[1]));
            ui->field = 1;
        }
    }
    if (state->username[0] == '\0' && ui->form != ACTION_LOGIN)
        open_form(ui, ACTION_LOGIN, state);
    if (!ui->submitted && (ui->form == ACTION_BID || ui->form == ACTION_BUY) &&
        ui->target != state->item.id) {
        open_form(ui, ACTION_NONE, state);
        client_notice(state, NOTICE_ERROR, "Vật phẩm đã thay đổi. Hãy chọn thao tác cho vật phẩm đang bán.");
    }
    if (state->item.id == 0 || ui->target != state->item.id)
        ui->show_details = false;
    if (ui->selected_room >= state->room_count)
        ui->selected_room = state->room_count > 0 ? state->room_count - 1 : 0;
}

static void draw_rooms(const TerminalUI *ui, const ClientState *state)
{
    text_at(3, 2, COLS - 4, ACCENT, A_BOLD, "PHÒNG ĐẤU GIÁ");
    text_at(4, 2, COLS - 4, 0, A_DIM, "%d phòng trên máy chủ", state->room_count);
    rule(5);
    if (state->room_count == 0) {
        text_at(7, 2, COLS - 4, 0, A_BOLD, "Chưa có phòng đấu giá.");
        text_at(8, 2, COLS - 4, 0, 0, "Nhấn C để tạo phòng đầu tiên.");
        return;
    }
    int visible = LINES - 12;
    int first = ui->selected_room < visible ? 0 : ui->selected_room - visible + 1;
    for (int i = first; i < state->room_count && i < first + visible; i++) {
        bool selected = i == ui->selected_room;
        int row = 7 + i - first;
        int pair = selected ? SELECTED : 0;
        style(pair, 0);
        if (selected)
            mvhline(row, 2, ' ', COLS - 4);
        text_at(row, 3, COLS - 6, pair, selected ? A_BOLD : 0, "%s  #%02d   %s",
                selected ? "›" : " ", state->rooms[i].id, state->rooms[i].name);
    }
    if (state->room_count > visible)
        text_at(LINES - 5, 3, COLS - 6, 0, A_DIM, "%d / %d",
                ui->selected_room + 1, state->room_count);
}

static void draw_countdown(const ClientState *state, int row)
{
    int seconds = client_seconds_left(state);
    if (seconds < 0) {
        text_at(row, 2, COLS - 4, WARN, A_BOLD, "Đang đồng bộ thời gian…");
        return;
    }
    text_at(row, 2, COLS - 4, WARN, A_BOLD, "Cảnh báo %d/3   ·   %s %02d:%02d",
            state->item.warnings, state->item.warnings >= 2 ? "Chốt sau" : "Nhắc sau",
            seconds / 60, seconds % 60);
}

static const char *line_end(const char *line, int limit)
{
    const char *end = line;
    const char *space = NULL;
    int columns = 0, space_column = 0;
    mbstate_t conversion = {0};
    while (*end != '\0') {
        wchar_t letter;
        size_t bytes = mbrtowc(&letter, end, MB_CUR_MAX, &conversion);
        if (bytes == (size_t)-1 || bytes == (size_t)-2) {
            letter = L'?';
            bytes = 1;
            conversion = (mbstate_t){0};
        }
        int width = wcwidth(letter);
        columns += width >= 0 ? width : 1;
        if (columns > limit)
            break;
        if (letter == L' ' && end > line) {
            space = end;
            space_column = columns;
        }
        end += bytes;
    }
    return *end != '\0' && space != NULL && space_column > limit - 10 ? space : end;
}

static int draw_queue(const ItemInfo *item)
{
    if (item->next_name[0] == '\0') {
        text_at(10, 2, COLS - 4, 0, 0, "Chờ bán %d", item->waiting);
        return 11;
    }

    char summary[120];
    snprintf(summary, sizeof(summary), "Chờ %d · Tiếp: %s", item->waiting, item->next_name);
    const char *split = line_end(summary, COLS - 4);
    text_at(10, 2, COLS - 4, 0, 0, "%.*s", (int)(split - summary), summary);
    if (*split == '\0')
        return 11;
    text_at(11, 2, COLS - 4, 0, 0, "%s", split + strspn(split, " "));
    return 12;
}

static void draw_personal_update(const ClientState *state)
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
    } else if (state->item.id != 0 && state->item.leader[0] != '\0' &&
               strcmp(state->item.leader, "-") != 0) {
        text_at(2, 2, COLS - 4, 0, 0, "Dẫn đầu  %s", state->item.leader);
    }
}

static void draw_room(const ClientState *state)
{
    const ItemInfo *item = &state->item;
    text_at(3, 2, COLS - 4, ACCENT, A_BOLD, "PHÒNG #%d  /  %s",
            state->room.id, state->room.name);
    rule(4);
    int countdown_row = 11;
    if (item->id != 0) {
        char current[32], buy[32];
        client_price_text(current, item->price);
        client_price_text(buy, item->buy_now);
        text_at(5, 2, COLS - 4, 0, A_BOLD, "#%" PRId64 "  %s", item->id, item->name);
        text_at(6, 2, COLS - 4, 0, 0, "%s", item->description);
        text_at(7, 2, COLS - 4, 0, A_DIM, "Người bán  %s", item->seller);
        if (COLS >= 76) {
            text_at(8, 2, COLS / 2 - 2, GOOD, A_BOLD, "GIÁ HIỆN TẠI   %s", current);
            text_at(8, COLS / 2, COLS / 2 - 2, ACCENT, A_BOLD, "MUA NGAY   %s", buy);
        } else {
            text_at(8, 2, COLS - 4, GOOD, A_BOLD, "Giá hiện tại  %s", current);
            text_at(9, 2, COLS - 4, ACCENT, A_BOLD, "Mua ngay      %s", buy);
        }
        countdown_row = draw_queue(item);
        draw_countdown(state, countdown_row);
    } else {
        text_at(6, 2, COLS - 4, 0, A_BOLD, "Chưa có vật phẩm đang bán.");
        text_at(7, 2, COLS - 4, 0, 0, "Nhấn S để đăng một vật phẩm.");
    }
    if (countdown_row < 12)
        rule(12);
    text_at(13, 2, COLS - 4, ACCENT, A_BOLD, "DIỄN BIẾN");
    if (state->activity_count == 0)
        text_at(14, 2, COLS - 4, 0, A_DIM, "Chưa có lượt đặt giá.");
    int available = LINES - 18;
    for (int i = 0; i < state->activity_count && i < available; i++) {
        int index = (state->activity_next - 1 - i + CLIENT_LOG_LIMIT) % CLIENT_LOG_LIMIT;
        const Activity *entry = &state->activity[index];
        int pair = entry->kind == ACTIVITY_WARNING ? WARN :
                   entry->kind == ACTIVITY_RESULT ? ACCENT : GOOD;
        text_at(14 + i, 2, COLS - 4, pair, i == 0 ? A_BOLD : 0,
                "·  %s", entry->text);
    }
}

static void draw_details(const ItemInfo *item)
{
    text_at(3, 2, COLS - 4, ACCENT, A_BOLD, "CHI TIẾT VẬT PHẨM");
    rule(4);
    char title[112];
    snprintf(title, sizeof(title), "#%" PRId64 "  %s", item->id, item->name);
    const char *line = title;
    int row = 5;
    while (*line != '\0' && row < 8) {
        const char *end = line_end(line, COLS - 4);
        text_at(row++, 2, COLS - 4, 0, A_BOLD, "%.*s", (int)(end - line), line);
        line = end + strspn(end, " ");
    }
    text_at(row, 2, COLS - 4, 0, A_DIM, "Người bán  %s", item->seller);

    line = item->description;
    for (row += 2; *line != '\0' && row < LINES - 4; row++) {
        const char *end = line_end(line, COLS - 4);
        text_at(row, 2, COLS - 4, 0, 0, "%.*s", (int)(end - line), line);
        line = end + strspn(end, " ");
    }
}

static const char *visible_input(const char *input, size_t keep)
{
    size_t length = strlen(input);
    size_t start = length > keep ? length - keep : 0;
    while (start > 0 && ((unsigned char)input[start] & 0xc0) == 0x80)
        start++;
    return input + start;
}

static void draw_transaction(const ClientState *state, bool bid)
{
    const ItemInfo *item = &state->item;
    char current[32], buy[32];
    client_price_text(current, item->price);
    client_price_text(buy, item->buy_now);
    text_at(5, 2, COLS - 4, 0, A_BOLD, "#%" PRId64 "  %s", item->id, item->name);
    text_at(7, 2, COLS - 4, bid ? ACCENT : 0, A_BOLD, "Giá hiện tại  %s", current);
    text_at(8, 2, COLS - 4, bid ? 0 : GOOD, A_BOLD, "Giá mua ngay  %s", buy);

    if (bid) {
        int64_t minimum = client_min_bid(item);
        if (minimum > 0) {
            char price[32];
            client_price_text(price, minimum);
            text_at(9, 2, COLS - 4, GOOD, A_BOLD, "Giá đặt tối thiểu  %s", price);
        } else {
            text_at(9, 2, COLS - 4, WARN, A_BOLD, "Chỉ còn lựa chọn mua ngay.");
        }
    }
    draw_countdown(state, 10);
}

static void draw_form(const TerminalUI *ui, const ClientState *state)
{
    const FormInfo *form = &forms[ui->form];
    text_at(3, 2, COLS - 4, ACCENT, A_BOLD, "%s", form->title);
    rule(4);

    if (ui->form == ACTION_LOGIN)
        text_at(5, 2, COLS - 4, 0, 0, "Nhập thông tin tài khoản để xem các phòng đấu giá.");
    if (ui->form == ACTION_BUY || ui->form == ACTION_BID)
        draw_transaction(state, ui->form == ACTION_BID);

    for (int i = 0; i < form->count; i++) {
        int row = (ui->form == ACTION_BID ? 12 : 7) + i * 2;
        bool focused = i == ui->field;
        char hidden[64];
        const char *value = ui->values[i];
        if (ui->form == ACTION_LOGIN && i == 1) {
            size_t length = strlen(value);
            memset(hidden, '*', length);
            hidden[length] = '\0';
            value = hidden;
        }
        text_at(row, 2, COLS - 4, focused ? ACCENT : 0, focused ? A_BOLD : 0,
                "%s %s", focused ? "›" : " ", form->labels[i]);
        int width = COLS - 8;
        style(focused ? SELECTED : 0, focused ? A_BOLD : A_DIM);
        mvhline(row + 1, 4, ' ', width + 2);
        text_at(row + 1, 5, width, focused ? SELECTED : 0, focused ? A_BOLD : 0,
                "%s%s", visible_input(value, (size_t)width - 3), focused ? "▏" : "");
    }
}

void terminal_draw(TerminalUI *ui, ClientState *state, const char *host, const char *port)
{
    sync_form(ui, state);
    erase();
    if (LINES < 21 || COLS < 48) {
        text_at(0, 0, COLS - 1, WARN, A_BOLD, "Mở rộng terminal đến ít nhất 48 × 21.");
        text_at(1, 0, COLS - 1, 0, 0, "Ctrl+X để thoát");
        refresh();
        return;
    }

    style(HEADER, A_BOLD);
    mvhline(0, 0, ' ', COLS - 1);
    text_at(0, 2, COLS - 4, HEADER, A_BOLD, "NETBID   /   ĐẤU GIÁ TRỰC TUYẾN");
    text_at(1, 2, COLS - 4, 0, A_DIM, "%s:%s   /   %s", host, port,
            state->username[0] == '\0' ? "Chưa đăng nhập" : state->username);
    draw_personal_update(state);

    if (ui->form != ACTION_NONE)
        draw_form(ui, state);
    else if (ui->show_details)
        draw_details(&state->item);
    else if (state->room.id == 0)
        draw_rooms(ui, state);
    else
        draw_room(state);

    int pair = state->notice_kind == NOTICE_ERROR ? ERROR :
               state->notice_kind == NOTICE_OK ? GOOD : ACCENT;
    const char *split = line_end(state->notice, COLS - 4);
    if (*split == '\0') {
        rule(LINES - 4);
        text_at(LINES - 3, 2, COLS - 4, pair, A_BOLD, "%s", state->notice);
    } else {
        text_at(LINES - 4, 2, COLS - 4, pair, A_BOLD, "%.*s",
                (int)(split - state->notice), state->notice);
        text_at(LINES - 3, 2, COLS - 4, pair, A_BOLD, "%s", split + strspn(split, " "));
    }
    const char *keys;
    const char *more = "Ctrl+X  Thoát";
    if (ui->form == ACTION_LOGIN) {
        keys = "Tab Đổi ô   Enter Tiếp / Đăng nhập";
    } else if (ui->form == ACTION_BUY) {
        keys = "Enter Xác nhận   Esc Hủy";
    } else if (ui->form == ACTION_BID) {
        keys = "Enter Gửi giá   Esc Hủy";
        if (client_min_bid(&state->item) > 0)
            more = "Tab Điền giá tối thiểu   Ctrl+X Thoát";
    } else if (ui->form != ACTION_NONE) {
        keys = "Tab Đổi ô   Enter Tiếp / Gửi   Esc Hủy";
    } else if (ui->show_details) {
        keys = "Esc Quay lại phòng";
    } else if (state->room.id == 0) {
        keys = "↑↓ Chọn   Enter Vào   C Tạo phòng";
        more = "R Làm mới   L Đăng xuất   Ctrl+X Thoát";
    } else if (state->item.id == 0) {
        keys = "S Đăng bán";
        more = "Esc Rời phòng   Ctrl+X Thoát";
    } else if (strcmp(state->item.seller, state->username) == 0) {
        keys = "S Đăng bán   D Chi tiết";
        more = "Esc Rời phòng   Ctrl+X Thoát";
    } else {
        keys = client_min_bid(&state->item) > 0 ? "B Đặt giá   M Mua ngay   S Đăng bán"
                                               : "M Mua ngay   S Đăng bán";
        more = "D Chi tiết   Esc Rời phòng   Ctrl+X Thoát";
    }
    text_at(LINES - 2, 2, COLS - 4, 0, A_BOLD, "%s", keys);
    text_at(LINES - 1, 2, COLS - 4, 0, A_DIM, "%s", more);
    refresh();
}

static void edit_field(char *value, size_t limit, int key)
{
    size_t length = strlen(value);
    if (key == -KEY_BACKSPACE || key == 127 || key == '\b') {
        if (length > 0) {
            do {
                length--;
            } while (length > 0 && ((unsigned char)value[length] & 0xc0) == 0x80);
            value[length] = '\0';
        }
    } else if (key >= 0 && iswprint((wint_t)key)) {
        char bytes[MB_LEN_MAX];
        mbstate_t conversion = {0};
        size_t count = wcrtomb(bytes, (wchar_t)key, &conversion);
        if (count != (size_t)-1 && length + count <= limit) {
            memcpy(value + length, bytes, count);
            value[length + count] = '\0';
        }
    }
}

static void form_key(TerminalUI *ui, ClientState *state, int key, int type)
{
    const FormInfo *form = &forms[ui->form];
    if (ui->submitted)
        return;
    if (key == 27 && ui->form != ACTION_LOGIN) {
        open_form(ui, ACTION_NONE, state);
        client_notice(state, NOTICE_INFO, "");
        return;
    }
    if (ui->form == ACTION_BID && key == '\t') {
        int64_t minimum = client_min_bid(&state->item);
        if (minimum > 0) {
            snprintf(ui->values[0], sizeof(ui->values[0]), "%" PRId64, minimum);
            client_notice(state, NOTICE_INFO, "");
        }
        return;
    }
    if (form->count > 0 && (key == '\t' || key == -KEY_DOWN || key == -KEY_UP || key == -KEY_BTAB)) {
        int step = key == -KEY_UP || key == -KEY_BTAB ? form->count - 1 : 1;
        ui->field = (ui->field + step) % form->count;
    } else if (key == '\n' || key == '\r' || key == -KEY_ENTER) {
        if (ui->field + 1 < form->count) {
            ui->field++;
        } else {
            if (ui->form == ACTION_BID && client_min_bid(&state->item) == 0) {
                client_notice(state, NOTICE_ERROR, "Chỉ còn giá mua ngay. Nhấn Esc để quay lại.");
                return;
            }
            const char *values[] = {ui->values[0], ui->values[1], ui->values[2], ui->values[3]};
            ui->submitted = client_request(state, ui->form, ui->target, values);
            if (ui->submitted && ui->form == ACTION_LOGIN)
                memset(ui->values[1], 0, sizeof(ui->values[1]));
        }
    } else if (form->count > 0 && (type != KEY_CODE_YES || key == -KEY_BACKSPACE)) {
        edit_field(ui->values[ui->field], form->limits[ui->field], key);
    }
}

static void start_form(TerminalUI *ui, ClientState *state, Action form)
{
    open_form(ui, form, state);
    client_notice(state, NOTICE_INFO, "");
}

static void room_key(TerminalUI *ui, ClientState *state, int key)
{
    if (state->room.id == 0) {
        if (key == -KEY_UP && ui->selected_room > 0)
            ui->selected_room--;
        else if (key == -KEY_DOWN && ui->selected_room + 1 < state->room_count)
            ui->selected_room++;
        else if ((key == '\n' || key == '\r' || key == -KEY_ENTER) && state->room_count > 0)
            client_request(state, ACTION_JOIN, state->rooms[ui->selected_room].id, NULL);
        else if (key == 'c' || key == 'C')
            start_form(ui, state, ACTION_CREATE);
        else if (key == 'r' || key == 'R')
            client_request(state, ACTION_ROOMS, 0, NULL);
        else if (key == 'l' || key == 'L')
            client_request(state, ACTION_LOGOUT, 0, NULL);
    } else if (ui->show_details) {
        if (key == 27 || key == 'd' || key == 'D')
            ui->show_details = false;
    } else if ((key == 'd' || key == 'D') && state->item.id != 0) {
        ui->target = state->item.id;
        ui->show_details = true;
    } else if (key == 27) {
        client_request(state, ACTION_LEAVE, 0, NULL);
    } else if (key == 's' || key == 'S') {
        start_form(ui, state, ACTION_SELL);
    } else if (key == 'r' || key == 'R') {
        client_refresh(state);
    } else if (state->item.id != 0 && strcmp(state->item.seller, state->username) != 0) {
        if (key == 'b' || key == 'B') {
            if (client_min_bid(&state->item) > 0)
                start_form(ui, state, ACTION_BID);
            else
                client_notice(state, NOTICE_INFO, "Chỉ còn lựa chọn mua ngay.");
        } else if (key == 'm' || key == 'M')
            start_form(ui, state, ACTION_BUY);
    }
}

bool terminal_keys(TerminalUI *ui, ClientState *state)
{
    sync_form(ui, state);
    for (int i = 0; i < 64; i++) {
        wint_t input;
        int type = get_wch(&input);
        if (type == ERR)
            break;
        int key = type == KEY_CODE_YES ? -(int)input : (int)input;
        if (type != KEY_CODE_YES && key == 24)
            return false;
        if (key == -KEY_RESIZE || LINES < 21 || COLS < 48)
            continue;
        if (ui->form != ACTION_NONE)
            form_key(ui, state, key, type);
        else if (state->pending == ACTION_NONE)
            room_key(ui, state, key);
    }
    return true;
}

void terminal_plain_help(void)
{
    puts("LOGIN <user> <password>     Dang nhap");
    puts("ROOMS / STATUS              Xem phong / vat pham dang ban");
    puts("CREATE <ten> / JOIN <id>    Tao phong / tham gia");
    puts("SELL <khoi diem> <mua ngay> <ten>|<mo ta>");
    puts("BID <id> <gia> / BUY <id>   Dat gia / mua ngay");
    puts("LEAVE / LOGOUT / QUIT       Roi phong / dang xuat / thoat");
    fflush(stdout);
}
