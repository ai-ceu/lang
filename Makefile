CFLAGS ?= -O2 -Wall -Wextra

ceu: src/ceu.c
	$(CC) $(CFLAGS) -DCEU_DIR='"$(CURDIR)/src"' $< -o $@

test: ceu
	sh tst/run.sh

clean:
	rm -f ceu

.PHONY: test clean
