PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
INSTALL ?= install

CXXFLAGS ?= -O2 -Wall -Wextra
CFLAGS ?= -O2
CPPFLAGS += -Ivendor/include -Ivendor/src
OBJ := $(patsubst vendor/src/%.c,build/%.o,$(wildcard vendor/src/*.c))
LDLIBS += -lutil
ifeq ($(shell uname -s),Darwin)
LDLIBS += -framework Security -framework CoreFoundation
endif
orbit: shortcuts.hpp mouse.hpp help.hpp scrollback.hpp host_editor.hpp vault.hpp askpass.hpp main.cpp ui.hpp session.hpp probe.hpp files.hpp sftp.hpp actions.hpp tabs.hpp $(OBJ)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 main.cpp $(OBJ) $(LDLIBS) -o $@
build/%.o: vendor/src/%.c
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE -c $< -o $@
install: orbit
	$(INSTALL) -d "$(DESTDIR)$(BINDIR)"
	$(INSTALL) -m 755 orbit "$(DESTDIR)$(BINDIR)/orbit"
uninstall:
	$(RM) "$(DESTDIR)$(BINDIR)/orbit"
clean:
	rm -rf build orbit
.PHONY: install uninstall clean test
test: orbit
	./orbit --self-test

.PHONY: integration
integration: orbit
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -DORBIT_TEST_VAULT -std=c++17 main.cpp $(OBJ) $(LDLIBS) -o build/orbit-test
	python3 integration_test.py
