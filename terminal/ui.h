#ifndef TERMINAL_UI_H
#define TERMINAL_UI_H

#include "../client_state.h"

typedef struct {
    Action form;
    int field, selected_room;
    bool submitted, show_details;
    int64_t target;
    char target_name[81];
    int64_t target_price;
    char values[4][241];
} TerminalUI;

bool terminal_available(void);
bool terminal_start(void);
void terminal_stop(void);
bool terminal_keys(TerminalUI *ui, ClientState *state);
void terminal_draw(TerminalUI *ui, ClientState *state, const char *host, const char *port);
void terminal_plain_help(void);

#endif
