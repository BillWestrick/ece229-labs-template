CC      = gcc
CFLAGS  = -std=c99 -Wall -Wextra -g $(shell sdl2-config --cflags)
LDLIBS  = $(shell sdl2-config --libs) -lSDL2_image -lm

# .exe to match the rest of the course: every program you build here ends in .exe.
# "make" builds both demos; "make asteroids.exe" builds just the game.
all: example.exe asteroids.exe

example.exe: example.o canvas.o
	$(CC) -o $@ $^ $(LDLIBS)

asteroids.exe: asteroids.o canvas.o
	$(CC) -o $@ $^ $(LDLIBS)

example.o: example.c canvas.h
asteroids.o: asteroids.c canvas.h
canvas.o: canvas.c canvas.h

clean:
	rm -f example.exe asteroids.exe *.o

.PHONY: all clean
