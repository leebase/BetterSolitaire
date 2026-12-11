CC ?= clang
AR ?= ar
ZIG ?= zig
PYTHON ?= python3

BUILD_DIR := build
WIN32_DIR := $(BUILD_DIR)/win32
ASAN_DIR := $(BUILD_DIR)/asan
LEAKS_DIR := $(BUILD_DIR)/leaks

CFLAGS_PROJECT := -std=c11 -Wall -Wextra -Werror -O2 -Iinclude -Isrc/engine
CFLAGS_S7_TU := -std=c11 -O2 -DWITH_C_LOADER=0 -DWITH_SYSTEM_EXTRAS=0

GUILE_CFLAGS := $(shell pkg-config --cflags guile-3.0)
GUILE_LIBS := $(shell pkg-config --libs guile-3.0)

SHIM_SRC := src/scheme/s7_guile_shim.scm
SHIM_HDR := $(BUILD_DIR)/s7_guile_shim_embed.h

.PHONY: all clean test-invariants test-oracle test-asan test-leaks test-gc-stress test-win32-pe test-manifest test-all

all: $(BUILD_DIR)/libbettersolitaire.a $(BUILD_DIR)/test_host_invariants $(BUILD_DIR)/bs_oracle_runner

$(BUILD_DIR) $(WIN32_DIR) $(ASAN_DIR) $(LEAKS_DIR):
	@mkdir -p $@

$(SHIM_HDR): $(SHIM_SRC) | $(BUILD_DIR)
	@$(PYTHON) -c 'import json,sys; data=open(sys.argv[1],"rb").read().decode("utf-8"); open(sys.argv[2],"w").write("static const char BS_EMBEDDED_SHIM_SRC[] = " + json.dumps(data) + ";\n")' $(SHIM_SRC) $@

$(BUILD_DIR)/s7.o: third_party/s7/s7.c third_party/s7/s7.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_S7_TU) -c $< -o $@

$(BUILD_DIR)/bs_rng.o: src/engine/bs_rng.c include/bs_engine.h src/engine/bs_engine_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) -c $< -o $@

$(BUILD_DIR)/bs_engine.o: src/engine/bs_engine.c include/bs_engine.h src/engine/bs_engine_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) -c $< -o $@

$(BUILD_DIR)/bs_backend_s7.o: src/engine/bs_backend_s7.c include/bs_engine.h src/engine/bs_engine_internal.h $(SHIM_HDR) third_party/s7/s7.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) -Ithird_party/s7 -I$(BUILD_DIR) -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_SHIM_PATH=\"$(CURDIR)/$(SHIM_SRC)\" -c $< -o $@

$(BUILD_DIR)/bs_backend_guile.o: src/engine/bs_backend_guile.c include/bs_engine.h src/engine/bs_engine_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) $(GUILE_CFLAGS) -DBS_ENABLE_GUILE=1 -c $< -o $@

$(BUILD_DIR)/bs_backend_guile_stub.o: src/engine/bs_backend_guile.c include/bs_engine.h src/engine/bs_engine_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) -DBS_ENABLE_GUILE=0 -c $< -o $@

$(BUILD_DIR)/libbettersolitaire.a: $(BUILD_DIR)/bs_rng.o $(BUILD_DIR)/bs_engine.o $(BUILD_DIR)/bs_backend_s7.o $(BUILD_DIR)/bs_backend_guile_stub.o $(BUILD_DIR)/s7.o
	$(AR) rcs $@ $^

$(BUILD_DIR)/test_host_invariants: tests/test_host_invariants.c $(BUILD_DIR)/bs_rng.o $(BUILD_DIR)/bs_engine.o $(BUILD_DIR)/bs_backend_guile.o $(BUILD_DIR)/bs_backend_s7.o $(BUILD_DIR)/s7.o
	$(CC) $(CFLAGS_PROJECT) -DBS_ENABLE_GUILE=1 -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" $^ $(GUILE_LIBS) -lm -o $@

$(BUILD_DIR)/bs_oracle_runner: tests/bs_oracle_runner.c $(BUILD_DIR)/bs_rng.o $(BUILD_DIR)/bs_engine.o $(BUILD_DIR)/bs_backend_guile.o $(BUILD_DIR)/bs_backend_s7.o $(BUILD_DIR)/s7.o
	$(CC) $(CFLAGS_PROJECT) -DBS_ENABLE_GUILE=1 -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" $^ $(GUILE_LIBS) -lm -o $@

test-manifest:
	cd upstream/aisleriot && shasum -a 256 -c MANIFEST.sha256

test-invariants: $(BUILD_DIR)/test_host_invariants
	./$(BUILD_DIR)/test_host_invariants

test-oracle: $(BUILD_DIR)/bs_oracle_runner
	./$(BUILD_DIR)/bs_oracle_runner --oracle

test-gc-stress: $(BUILD_DIR)/bs_oracle_runner
	./$(BUILD_DIR)/bs_oracle_runner --gc-stress

# s7 ASan + UBSan build (Guile disabled so bdw-gc doesn't interfere with ASan)
ASAN_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer -g -O1
$(ASAN_DIR)/s7.o: third_party/s7/s7.c third_party/s7/s7.h | $(ASAN_DIR)
	$(CC) -std=c11 $(ASAN_FLAGS) -DWITH_C_LOADER=0 -DWITH_SYSTEM_EXTRAS=0 -c $< -o $@

$(ASAN_DIR)/test_host_invariants: tests/test_host_invariants.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o $(SHIM_HDR) | $(ASAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror $(ASAN_FLAGS) -Iinclude -Isrc/engine -Ithird_party/s7 -I$(BUILD_DIR) -DBS_ENABLE_GUILE=0 -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_SHIM_PATH=\"$(CURDIR)/$(SHIM_SRC)\" -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" tests/test_host_invariants.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o -lm -o $@

$(ASAN_DIR)/bs_oracle_runner: tests/bs_oracle_runner.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o $(SHIM_HDR) | $(ASAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror $(ASAN_FLAGS) -Iinclude -Isrc/engine -Ithird_party/s7 -I$(BUILD_DIR) -DBS_ENABLE_GUILE=0 -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_SHIM_PATH=\"$(CURDIR)/$(SHIM_SRC)\" -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" tests/bs_oracle_runner.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o -lm -o $@

test-asan: $(ASAN_DIR)/test_host_invariants $(ASAN_DIR)/bs_oracle_runner
	./$(ASAN_DIR)/test_host_invariants
	./$(ASAN_DIR)/bs_oracle_runner --s7-smoke
	./$(ASAN_DIR)/bs_oracle_runner --gc-stress

# macOS leaks check on s7 test suite
$(LEAKS_DIR)/test_host_invariants: tests/test_host_invariants.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(BUILD_DIR)/s7.o $(SHIM_HDR) | $(LEAKS_DIR)
	$(CC) $(CFLAGS_PROJECT) -g -Ithird_party/s7 -I$(BUILD_DIR) -DBS_ENABLE_GUILE=0 -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_SHIM_PATH=\"$(CURDIR)/$(SHIM_SRC)\" -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" tests/test_host_invariants.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(BUILD_DIR)/s7.o -lm -o $@

$(LEAKS_DIR)/bs_oracle_runner: tests/bs_oracle_runner.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(BUILD_DIR)/s7.o $(SHIM_HDR) | $(LEAKS_DIR)
	$(CC) $(CFLAGS_PROJECT) -g -Ithird_party/s7 -I$(BUILD_DIR) -DBS_ENABLE_GUILE=0 -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_SHIM_PATH=\"$(CURDIR)/$(SHIM_SRC)\" -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" tests/bs_oracle_runner.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(BUILD_DIR)/s7.o -lm -o $@

test-leaks: $(LEAKS_DIR)/test_host_invariants $(LEAKS_DIR)/bs_oracle_runner
	MallocStackLogging=1 leaks --atExit -- ./$(LEAKS_DIR)/test_host_invariants
	MallocStackLogging=1 leaks --atExit -- ./$(LEAKS_DIR)/bs_oracle_runner --s7-smoke

# Windows x86_64 PE cross-compilation & import table verification
WIN32_CC := $(ZIG) cc -target x86_64-windows-gnu
WIN32_AR := $(ZIG) ar

$(WIN32_DIR)/s7.o: third_party/s7/s7.c third_party/s7/s7.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_S7_TU) -DHAVE_COMPLEX_NUMBERS=0 -c $< -o $@

$(WIN32_DIR)/bs_rng.o: src/engine/bs_rng.c include/bs_engine.h src/engine/bs_engine_internal.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(WIN32_DIR)/bs_engine.o: src/engine/bs_engine.c include/bs_engine.h src/engine/bs_engine_internal.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(WIN32_DIR)/bs_backend_s7.o: src/engine/bs_backend_s7.c include/bs_engine.h src/engine/bs_engine_internal.h $(SHIM_HDR) third_party/s7/s7.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -Ithird_party/s7 -I$(BUILD_DIR) -DBS_HAVE_EMBEDDED_SHIM=1 -c $< -o $@

$(WIN32_DIR)/bs_backend_guile_stub.o: src/engine/bs_backend_guile.c include/bs_engine.h src/engine/bs_engine_internal.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -DBS_ENABLE_GUILE=0 -c $< -o $@

$(WIN32_DIR)/libbettersolitaire.a: $(WIN32_DIR)/bs_rng.o $(WIN32_DIR)/bs_engine.o $(WIN32_DIR)/bs_backend_s7.o $(WIN32_DIR)/bs_backend_guile_stub.o $(WIN32_DIR)/s7.o
	$(WIN32_AR) rcs $@ $^

$(WIN32_DIR)/bs_win32_consumer.exe: tests/win32_pe_consumer.c $(WIN32_DIR)/libbettersolitaire.a
	$(WIN32_CC) $(CFLAGS_PROJECT) tests/win32_pe_consumer.c $(WIN32_DIR)/libbettersolitaire.a -lm -o $@

test-win32-pe: $(WIN32_DIR)/bs_win32_consumer.exe
	$(PYTHON) tests/check_win32_pe.py $(WIN32_DIR)/bs_win32_consumer.exe

test-all: test-manifest test-invariants test-oracle test-gc-stress test-asan test-leaks test-win32-pe

clean:
	rm -rf $(BUILD_DIR)
