CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -std=c11
LDFLAGS ?=

PREFIX          ?= /usr/local
BINDIR          := $(PREFIX)/bin
CUPS_FILTER_DIR ?= $(shell if [ -d /usr/lib/cups/filter ]; then echo /usr/lib/cups/filter; elif [ -d /usr/libexec/cups/filter ]; then echo /usr/libexec/cups/filter; else echo /usr/lib/cups/filter; fi)
CUPS_PPD_DIR    ?= /usr/share/cups/model/Dell

BIN_DIR := bin
ENC_BIN := $(BIN_DIR)/dell1250c-hbpl
DEC_BIN := $(BIN_DIR)/dell1250c-decode

.PHONY: all clean test install uninstall

all: $(ENC_BIN) $(DEC_BIN)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(ENC_BIN): src/main.c src/hbpl1_enc.c src/hbpl1.h | $(BIN_DIR)
	$(CC) $(CFLAGS) -Isrc -o $@ src/main.c src/hbpl1_enc.c $(LDFLAGS)

$(DEC_BIN): src/hbpl1_dec.c | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ src/hbpl1_dec.c $(LDFLAGS)

test: all
	python3 tests/run_tests.py

install: all
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 $(ENC_BIN) $(DESTDIR)$(BINDIR)/dell1250c-hbpl
	install -m 755 $(DEC_BIN) $(DESTDIR)$(BINDIR)/dell1250c-decode
	install -d $(DESTDIR)$(CUPS_FILTER_DIR)
	tr -d '\r' < filter/dell1250c-filter > $(DESTDIR)$(CUPS_FILTER_DIR)/dell1250c-filter
	chmod 755 $(DESTDIR)$(CUPS_FILTER_DIR)/dell1250c-filter
	install -d $(DESTDIR)$(CUPS_PPD_DIR)
	tr -d '\r' < ppd/Dell-1250c.ppd > $(DESTDIR)$(CUPS_PPD_DIR)/Dell-1250c.ppd
	chmod 644 $(DESTDIR)$(CUPS_PPD_DIR)/Dell-1250c.ppd

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/dell1250c-hbpl
	rm -f $(DESTDIR)$(BINDIR)/dell1250c-decode
	rm -f $(DESTDIR)$(CUPS_FILTER_DIR)/dell1250c-filter
	rm -f $(DESTDIR)$(CUPS_PPD_DIR)/Dell-1250c.ppd

clean:
	rm -rf $(BIN_DIR)
