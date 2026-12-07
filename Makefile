CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2
CPPFLAGS += -D_POSIX_C_SOURCE=200809L

.PHONY: all clean

all: server client

server: server.o auction.o io.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

client: client.o io.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

server.o: server.c auction.h io.h
auction.o: auction.c auction.h io.h
client.o: client.c io.h
io.o: io.c io.h

clean:
	rm -f server client *.o
