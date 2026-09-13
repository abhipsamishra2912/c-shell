CC = gcc

CFLAGS = -std=c23 \
         -D_POSIX_C_SOURCE=200809L \
         -D_XOPEN_SOURCE=700 \
         -Wall \
         -Wextra \
         -Werror \
         -Wno-unused-parameter \
         -fno-asm \
         -Iinclude

TARGET = shell.out

SRC = src/main.c \
      src/prompt.c \
      src/lexer.c \
      src/token.c \
      src/parser.c \
      src/hop.c \
      src/frecency.c \
      src/reveal.c \
      src/peek.c \
      src/locate.c \
      src/execute.c \
      src/sequence.c \
      src/jobs.c \
      src/dispatch.c \
      src/terminal.c \
      src/resume.c \
      src/ping.c \
      src/spy.c \
      src/snoop.c

OBJ = $(SRC:.c=.o)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) $(OBJ) -o $(TARGET)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJ) $(TARGET)