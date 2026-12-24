# Builds into $(O); nothing is written inside the source tree
O ?= /tmp/hx-archguard-homed-build
CC ?= cc
CLANG ?= clang
CFLAGS ?= -O2 -g
CFLAGS += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -fstack-protector-strong \
	-D_FORTIFY_SOURCE=2 -Isrc
LIBS = $(shell pkg-config --libs libbpf libsystemd)
BPF_CFLAGS = -O2 -g -target bpf -D__TARGET_ARCH_x86 -Wall -Werror -Isrc

CORE = src/util.c src/json.c src/config.c src/rules.c src/failsafe.c
DAEMON = $(CORE) src/events.c src/bpfctl.c src/bus.c src/bus_agent.c src/main.c

FAKE = $(CORE) src/events.c tests/fake_bpfctl.c src/bus.c src/bus_agent.c src/main.c

.PHONY: all test fake clean format install
all: $(O)/hx-archguard-homed $(O)/hx-archguard

$(O)/homed.bpf.o: bpf/homed.bpf.c bpf/vmlinux_min.h src/homed_abi.h
	@mkdir -p $(O)
	$(CLANG) $(BPF_CFLAGS) -c $< -o $@

$(O)/embed.o: src/embed.S $(O)/homed.bpf.o
	$(CC) -c -DHG_BPF_OBJ='"$(O)/homed.bpf.o"' $< -o $@

$(O)/hx-archguard-homed: $(DAEMON) $(O)/embed.o $(wildcard src/*.h)
	$(CC) $(CFLAGS) $(DAEMON) $(O)/embed.o -o $@ $(LIBS)

$(O)/hx-archguard: src/cli.c src/config.c src/util.c $(wildcard src/*.h)
	@mkdir -p $(O)
	$(CC) $(CFLAGS) src/cli.c src/config.c src/util.c -o $@ $(shell pkg-config --libs libsystemd)

$(O)/test_homed: tests/test_homed.c $(CORE) $(wildcard src/*.h) ../data/homed-whitelist.json
	@mkdir -p $(O)
	$(CC) $(CFLAGS) -DHG_WHITELIST='"$(CURDIR)/../data/homed-whitelist.json"' -fsanitize=address,undefined tests/test_homed.c $(CORE) -o $@

# Daemon without BPF or root for the D-Bus tests; events come from a fifo
$(O)/hx-archguard-homed-fake: $(FAKE) $(wildcard src/*.h)
	@mkdir -p $(O)
	$(CC) $(CFLAGS) -DHG_FAKE_BPF $(FAKE) -o $@ $(shell pkg-config --libs libsystemd)

fake: $(O)/hx-archguard-homed-fake $(O)/hx-archguard

test: $(O)/test_homed
	$(O)/test_homed

format:
	clang-format -i src/*.c src/*.h bpf/*.c bpf/*.h tests/*.c

clean:
	rm -rf $(O)

# Used by scripts/homed-install.sh
DESTDIR ?=
install: all
	install -Dm755 $(O)/hx-archguard-homed $(DESTDIR)/usr/lib/hx-archguard/hx-archguard-homed
	install -Dm755 $(O)/hx-archguard $(DESTDIR)/usr/local/bin/hx-archguard
