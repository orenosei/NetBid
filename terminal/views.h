#ifndef TERMINAL_VIEWS_H
#define TERMINAL_VIEWS_H

#include "ui.h"

enum { HEADER = 1, ACCENT, GOOD, WARN, ERROR, SELECTED, PURPLE };

void style(int pair, int attributes);
void text_at(int row, int col, int width, int pair, int attributes,
             const char *format, ...);
void rule(int row);
const char *line_end(const char *line, int limit);

void draw_rooms(const TerminalUI *ui, const ClientState *state);
void draw_room(const ClientState *state);
void draw_countdown(const ClientState *state, int row, int col, int width);
void draw_personal_update(const ClientState *state);
void draw_catalog(const TerminalUI *ui, const ClientState *state);
int detail_body(const ItemDetail *detail, int scroll);
void draw_item_detail(const TerminalUI *ui, const ClientState *state);
void draw_result(const ClientState *state);

#endif
