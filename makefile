CC ?= cc
CFLAGS ?= -O3 -Wall -Wextra -Werror=implicit-function-declaration
CURL_FLAGS := $(shell pkg-config --cflags --libs libcurl 2>/dev/null || echo -lcurl)
SRC = src/k2_repo.c src/k2_decode.c src/k2_search.c
NETSRC = src/k2_net.c
all: /tmp/opencode/k2bench /tmp/opencode/k2netbench /tmp/opencode/sigilo-cli
/tmp/opencode/sigilo-cli: $(SRC) $(NETSRC) src/cli.c src/k2.h src/k2_net.h
	$(CC) $(CFLAGS) -Isrc $(SRC) $(NETSRC) src/cli.c -o $@ $(CURL_FLAGS)
/tmp/opencode/k2bench: $(SRC) src/bench.c src/k2.h
	$(CC) $(CFLAGS) -Isrc $(SRC) src/bench.c -o $@
/tmp/opencode/k2netbench: $(SRC) $(NETSRC) src/netbench.c src/k2.h src/k2_net.h
	$(CC) $(CFLAGS) -Isrc $(SRC) $(NETSRC) src/netbench.c $(CURL_FLAGS) -o $@
test: $(SRC) $(NETSRC) tests/test_k2.c src/k2.h src/k2_net.h
	$(CC) $(CFLAGS) -Isrc $(SRC) tests/test_k2.c -o /tmp/opencode/k2test
	/tmp/opencode/k2test
	$(CC) $(CFLAGS) -Isrc $(SRC) $(NETSRC) tests/test_k2_net.c $(CURL_FLAGS) -o /tmp/opencode/k2nettest
	tests/net_test.sh
clean:
	rm -f /tmp/opencode/k2bench /tmp/opencode/k2netbench /tmp/opencode/k2test /tmp/opencode/k2nettest /tmp/opencode/sigilo-cli
.PHONY: all test clean
