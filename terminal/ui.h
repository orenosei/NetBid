#ifndef TERMINAL_UI_H
#define TERMINAL_UI_H

#include "../client_state.h"

typedef enum { VIEW_ROOM, VIEW_CATALOG, VIEW_DETAIL, VIEW_RESULT } TerminalView;

typedef struct {
    Action form;
    int field, selected_room;
    bool submitted;
    TerminalView view, detail_return;
    int detail_scroll;
    size_t selected_item;
    int64_t target, detail_id, seen_result;
    char values[4][241];
} TerminalUI;

bool terminal_available(void);
bool terminal_start(void);
void terminal_stop(void);
bool terminal_keys(TerminalUI *ui, ClientState *state);
void terminal_draw(TerminalUI *ui, ClientState *state, const char *host, const char *port);

#endif
