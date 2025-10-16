CC	= clang
CFLAGS	= -Wall \
	  -std=c99   \
	  -Wpedantic \
	  -Wextra    \
	  -Wno-unused-parameter \
	  -ggdb

all: main

main: main.c
	$(CC) $(CFLAGS) $< -o $@

.PHONY: clean

clean:
	rm -fr *.o *~ main *.swp
