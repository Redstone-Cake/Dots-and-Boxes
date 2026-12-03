CC      = gcc
CFLAGS  = -std=c11 -Wall -Wextra -Wpedantic -g -O1
LDFLAGS = -pthread
TARGET  = dots_and_boxes
OBJECTS = main.o game.o bot.o net.o ui.o

.PHONY: all clean test verify

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) -o $@ $(OBJECTS) $(LDFLAGS)

main.o: main.c game.h bot.h net.h ui.h
	$(CC) $(CFLAGS) -c main.c

game.o: game.c game.h
	$(CC) $(CFLAGS) -c game.c

bot.o: bot.c bot.h game.h
	$(CC) $(CFLAGS) -c bot.c

net.o: net.c net.h game.h ui.h
	$(CC) $(CFLAGS) -c net.c

ui.o: ui.c ui.h
	$(CC) $(CFLAGS) -c ui.c

selfplay: tests/selfplay.c game.o bot.o
	$(CC) $(CFLAGS) -I. -o selfplay tests/selfplay.c game.o bot.o

test: selfplay
	./selfplay

verify: tests/verify_solver.c game.o bot.c
	$(CC) -std=gnu11 -O2 -Wall -I. -o verify_solver tests/verify_solver.c game.o
	./verify_solver

clean:
	rm -f $(OBJECTS) $(TARGET) selfplay verify_solver
