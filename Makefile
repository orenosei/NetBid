CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700
CURSES_CFLAGS ?= $(shell pkg-config --cflags-only-I ncursesw 2>/dev/null)
CURSES_LIBS ?= $(shell pkg-config --libs ncursesw 2>/dev/null || \
	if [ "$$(uname -s)" = "Darwin" ]; then echo -lncurses; else echo -lncursesw; fi)

.PHONY: all clean

all: server client

server: server.o auction.o io.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

client: client.o client_state.o terminal/ui.o terminal/views.o io.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS) $(CURSES_LIBS)

server.o: server.c auction.h io.h
auction.o: auction.c auction.h io.h sample_data.h
client.o: client.c client_state.h terminal/ui.h auction.h io.h
client_state.o: client_state.c client_state.h auction.h io.h
terminal/ui.o: terminal/ui.c terminal/views.h terminal/ui.h client_state.h auction.h io.h
terminal/views.o: terminal/views.c terminal/views.h terminal/ui.h client_state.h auction.h io.h
terminal/ui.o terminal/views.o: CPPFLAGS += $(CURSES_CFLAGS)
io.o: io.c io.h

clean:
	rm -f server client *.o terminal/*.o
