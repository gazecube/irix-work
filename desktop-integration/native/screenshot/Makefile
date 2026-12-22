CC ?= cc
screenshot: screenshot.c
	$(CC) -O2 -Wall -Wextra -o $@ $< -lX11 -lXext -lpng
clean:
	rm -f screenshot
