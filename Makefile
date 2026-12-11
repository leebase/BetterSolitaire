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
CATALOG_HDR := $(BUILD_DIR)/bs_games_catalog.h
APP_OBJ_DIR := $(BUILD_DIR)/app_obj
APP_BUNDLE := $(BUILD_DIR)/BetterSolitaire.app
APP_BIN := $(APP_BUNDLE)/Contents/MacOS/BetterSolitaire
APP_RES := $(APP_BUNDLE)/Contents/Resources
DECK_STAMP := $(BUILD_DIR)/decks/.stamp
ICON_FILE := $(BUILD_DIR)/AppIcon.icns

WIN32_DIST := $(BUILD_DIR)/win32-dist/BetterSolitaire
WIN32_ZIP := $(BUILD_DIR)/BetterSolitaire-win64.zip
WIN32_ICO := $(BUILD_DIR)/BetterSolitaire.ico

LINUX_X64_DIR := $(BUILD_DIR)/linux_x64
LINUX_MAC_DIR := $(BUILD_DIR)/linux_mac
LINUX_NATIVE_DIR := $(BUILD_DIR)/linux_native
LINUX_DIST := $(BUILD_DIR)/linux-dist/BetterSolitaire
LINUX_TAR := $(BUILD_DIR)/BetterSolitaire-linux-x86_64.tar.gz
LINUX_PNG_ICON := $(BUILD_DIR)/BetterSolitaire.png

.PHONY: all clean decks test-layout app test-app test-invariants test-oracle test-asan test-leaks test-gc-stress test-win32-pe test-manifest test-all win32 test-win32-core test-win32 test-png test-linux-ui linux test-linux linux-native

all: $(BUILD_DIR)/libbettersolitaire.a $(BUILD_DIR)/test_host_invariants $(BUILD_DIR)/bs_oracle_runner

$(BUILD_DIR) $(WIN32_DIR) $(ASAN_DIR) $(LEAKS_DIR) $(APP_OBJ_DIR):
	@mkdir -p $@

$(SHIM_HDR): $(SHIM_SRC) | $(BUILD_DIR)
	@$(PYTHON) -B -c 'import json,sys; data=open(sys.argv[1],"rb").read().decode("utf-8"); open(sys.argv[2],"w").write("static const char BS_EMBEDDED_SHIM_SRC[] = " + json.dumps(data) + ";\n")' $(SHIM_SRC) $@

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
	$(WIN32_CC) $(CFLAGS_PROJECT) -Ithird_party/s7 -I$(BUILD_DIR) -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1 -c $< -o $@

$(WIN32_DIR)/bs_backend_guile_stub.o: src/engine/bs_backend_guile.c include/bs_engine.h src/engine/bs_engine_internal.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -DBS_ENABLE_GUILE=0 -c $< -o $@

$(WIN32_DIR)/libbettersolitaire.a: $(WIN32_DIR)/bs_rng.o $(WIN32_DIR)/bs_engine.o $(WIN32_DIR)/bs_backend_s7.o $(WIN32_DIR)/bs_backend_guile_stub.o $(WIN32_DIR)/s7.o
	$(WIN32_AR) rcs $@ $^

$(WIN32_DIR)/bs_win32_consumer.exe: tests/win32_pe_consumer.c $(WIN32_DIR)/libbettersolitaire.a
	$(WIN32_CC) $(CFLAGS_PROJECT) tests/win32_pe_consumer.c $(WIN32_DIR)/libbettersolitaire.a -lm -o $@

test-win32-pe: $(WIN32_DIR)/bs_win32_consumer.exe
	$(PYTHON) -B tests/check_win32_pe.py $(WIN32_DIR)/bs_win32_consumer.exe

test-all: test-manifest test-invariants test-oracle test-gc-stress test-asan test-leaks test-win32-pe

$(CATALOG_HDR): upstream/aisleriot/games/meson.build scripts/gen_catalog.py | $(BUILD_DIR)
	$(PYTHON) -B scripts/gen_catalog.py --meson $< --header $@

$(DECK_STAMP): scripts/build_decks.py \
	upstream/aisleriot/cards/anglo_poker.svg \
	upstream/aisleriot/cards/simplistic.svg \
	upstream/aisleriot/cards/tango_nuevo.svg \
	upstream/aisleriot/cards/minimum.svg \
	upstream/aisleriot/cards/minimum_dark.svg \
	upstream/aisleriot/cards/neoclassical.svg \
	upstream/aisleriot/cards/neoclassical_4_color.svg | $(BUILD_DIR)
	$(PYTHON) -B scripts/build_decks.py --out-dir $(BUILD_DIR)/decks
	@touch $@

$(ICON_FILE): $(DECK_STAMP) scripts/build_icon.py
	$(PYTHON) -B scripts/build_icon.py --spade-ace $(BUILD_DIR)/decks/anglo_poker/spade_1.png --out-icns $@

decks: $(DECK_STAMP) $(ICON_FILE)

$(BUILD_DIR)/bs_catalog.o: src/ui_core/bs_catalog.c include/bs_catalog.h $(CATALOG_HDR) | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) -I$(BUILD_DIR) -c $< -o $@

$(BUILD_DIR)/bs_layout.o: src/ui_core/bs_layout.c include/bs_layout.h include/bs_engine.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) -c $< -o $@

$(BUILD_DIR)/test_layout: tests/test_layout.c $(BUILD_DIR)/bs_layout.o $(BUILD_DIR)/bs_catalog.o $(BUILD_DIR)/libbettersolitaire.a
	$(CC) $(CFLAGS_PROJECT) -I$(BUILD_DIR) -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" tests/test_layout.c $(BUILD_DIR)/bs_layout.o $(BUILD_DIR)/bs_catalog.o $(BUILD_DIR)/libbettersolitaire.a -lm -o $@

$(ASAN_DIR)/test_layout: tests/test_layout.c src/ui_core/bs_layout.c src/ui_core/bs_catalog.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o $(SHIM_HDR) $(CATALOG_HDR) | $(ASAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror $(ASAN_FLAGS) -Iinclude -Isrc/engine -Ithird_party/s7 -I$(BUILD_DIR) -DBS_ENABLE_GUILE=0 -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1 -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" tests/test_layout.c src/ui_core/bs_layout.c src/ui_core/bs_catalog.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o -lm -o $@

test-layout: $(BUILD_DIR)/test_layout $(ASAN_DIR)/test_layout
	./$(BUILD_DIR)/test_layout
	./$(ASAN_DIR)/test_layout

# Self-contained app archive (s7-only, forced embedded shim, no checkout paths)
$(APP_OBJ_DIR)/bs_backend_s7.o: src/engine/bs_backend_s7.c include/bs_engine.h src/engine/bs_engine_internal.h $(SHIM_HDR) third_party/s7/s7.h | $(APP_OBJ_DIR)
	$(CC) $(CFLAGS_PROJECT) -Ithird_party/s7 -I$(BUILD_DIR) -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1 -c $< -o $@

$(APP_OBJ_DIR)/libbettersolitaire_app.a: $(BUILD_DIR)/bs_rng.o $(BUILD_DIR)/bs_engine.o $(APP_OBJ_DIR)/bs_backend_s7.o $(BUILD_DIR)/bs_backend_guile_stub.o $(BUILD_DIR)/s7.o $(BUILD_DIR)/bs_layout.o $(BUILD_DIR)/bs_catalog.o | $(APP_OBJ_DIR)
	$(AR) rcs $@ $^

OBJC_FLAGS := -fobjc-arc -Wall -Wextra -Werror -O2 -Iinclude -I$(BUILD_DIR)
MACOS_SRCS := src/macos/BSDeckCache.m src/macos/BSStatsStore.m src/macos/BSSoundEngine.m src/macos/BSBoardView.m src/macos/BSGamePickerController.m src/macos/BSStatsWindowController.m src/macos/BSGameController.m src/macos/BSAppDelegate.m src/macos/main.m
MACOS_HDRS := src/macos/BSDeckCache.h src/macos/BSStatsStore.h src/macos/BSSoundEngine.h src/macos/BSBoardView.h src/macos/BSGamePickerController.h src/macos/BSStatsWindowController.h src/macos/BSGameController.h src/macos/BSAppDelegate.h

$(APP_BIN): $(MACOS_SRCS) $(MACOS_HDRS) $(APP_OBJ_DIR)/libbettersolitaire_app.a $(CATALOG_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(OBJC_FLAGS) $(MACOS_SRCS) $(APP_OBJ_DIR)/libbettersolitaire_app.a -framework Cocoa -framework CoreGraphics -framework QuartzCore -lm -o $@

app: $(APP_BIN) $(DECK_STAMP) $(ICON_FILE) scripts/gen_catalog.py
	@rm -rf $(APP_RES)
	@mkdir -p $(APP_BUNDLE)/Contents/MacOS $(APP_RES)/games $(APP_RES)/decks $(APP_RES)/Licenses
	@cp $(ICON_FILE) $(APP_RES)/AppIcon.icns
	@cp upstream/aisleriot/games/api.scm $(APP_RES)/games/
	@for g in $$($(PYTHON) -B scripts/gen_catalog.py --list); do cp "upstream/aisleriot/games/$${g}.scm" "$(APP_RES)/games/"; done
	@for d in anglo_poker simplistic tango_nuevo minimum minimum_dark neoclassical neoclassical_4_color; do \
		mkdir -p "$(APP_RES)/decks/$${d}"; \
		cp $(BUILD_DIR)/decks/$${d}/*.png "$(APP_RES)/decks/$${d}/"; \
		rm -f "$(APP_RES)/decks/$${d}/contact_sheet.png"; \
		cp $(BUILD_DIR)/decks/$${d}/deck.json "$(APP_RES)/decks/$${d}/"; \
	done
	@cp LICENSE $(APP_RES)/Licenses/LICENSE
	@cp upstream/aisleriot/AUTHORS $(APP_RES)/Licenses/AUTHORS
	@cp upstream/aisleriot/COPYING.GPL3 $(APP_RES)/Licenses/COPYING.GPL3
	@cp upstream/aisleriot/COPYING.LGPL3 $(APP_RES)/Licenses/COPYING.LGPL3
	@cp upstream/aisleriot/COPYING.CC0 $(APP_RES)/Licenses/COPYING.CC0
	@cp upstream/aisleriot/COPYING.CC-BY-4.0 $(APP_RES)/Licenses/COPYING.CC-BY-4.0
	@cp upstream/aisleriot/COPYING.OFL1.1 $(APP_RES)/Licenses/COPYING.OFL1.1
	@cp upstream/aisleriot/COPYING.README $(APP_RES)/Licenses/COPYING.README
	@cp upstream/aisleriot/cards/README.anglo_poker $(APP_RES)/Licenses/README.anglo_poker
	@cp upstream/aisleriot/cards/README.simplistic $(APP_RES)/Licenses/README.simplistic
	@cp upstream/aisleriot/cards/README.tango_nuevo $(APP_RES)/Licenses/README.tango_nuevo
	@cp upstream/aisleriot/cards/README.minimum $(APP_RES)/Licenses/README.minimum
	@cp upstream/aisleriot/cards/README.neoclassical $(APP_RES)/Licenses/README.neoclassical
	@cp third_party/s7/LICENSE $(APP_RES)/Licenses/s7-LICENSE
	@printf '<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\n<plist version="1.0">\n<dict>\n\t<key>CFBundleDevelopmentRegion</key>\n\t<string>en</string>\n\t<key>CFBundleExecutable</key>\n\t<string>BetterSolitaire</string>\n\t<key>CFBundleIconFile</key>\n\t<string>AppIcon</string>\n\t<key>CFBundleIdentifier</key>\n\t<string>com.bettersolitaire.app</string>\n\t<key>CFBundleInfoDictionaryVersion</key>\n\t<string>6.0</string>\n\t<key>CFBundleName</key>\n\t<string>BetterSolitaire</string>\n\t<key>CFBundlePackageType</key>\n\t<string>APPL</string>\n\t<key>CFBundleShortVersionString</key>\n\t<string>1.0</string>\n\t<key>CFBundleVersion</key>\n\t<string>1</string>\n\t<key>LSMinimumSystemVersion</key>\n\t<string>13.0</string>\n\t<key>NSHighResolutionCapable</key>\n\t<true/>\n</dict>\n</plist>\n' > $(APP_BUNDLE)/Contents/Info.plist
	@codesign --force --sign - $(APP_BUNDLE) 2>/dev/null || true
	@echo "APP BUNDLE OK: $(APP_BUNDLE)"

test-app: app
	@echo "=== 1. Checking otool -L for non-system dylibs ==="
	@otool -L $(APP_BIN)
	@if otool -L $(APP_BIN) | tail -n +2 | grep -vE '^\t(/System/Library/Frameworks/|/usr/lib/)'; then \
		echo "FAIL: Found non-system dylib dependency!"; exit 1; \
	fi
	@echo "=== 2. Verifying bundle contents ==="
	@test -f $(APP_BUNDLE)/Contents/Info.plist
	@test -f $(APP_RES)/AppIcon.icns
	@test -f $(APP_RES)/games/api.scm
	@test $$(ls -1 $(APP_RES)/games/*.scm | wc -l) -eq 92
	@for d in anglo_poker simplistic tango_nuevo minimum minimum_dark neoclassical neoclassical_4_color; do \
		test $$(ls -1 $(APP_RES)/decks/$${d}/*.png | wc -l) -eq 55 || exit 1; \
		test -f $(APP_RES)/decks/$${d}/deck.json || exit 1; \
	done
	@test -f $(APP_RES)/Licenses/README.neoclassical
	@test -f $(APP_RES)/Licenses/COPYING.CC-BY-4.0
	@test -f $(APP_RES)/Licenses/README.minimum
	@test $$(ls -1 $(APP_RES)/Licenses | wc -l) -eq 14
	@echo "=== 3. Verifying isolated /tmp execution (--verify-bundle-game athena) ==="
	@TMP_ISOLATED=$$(mktemp -d /tmp/bs_isolated.XXXXXX); \
	cp -R $(APP_BUNDLE) "$$TMP_ISOLATED/BetterSolitaire.app"; \
	(cd /tmp && "$$TMP_ISOLATED/BetterSolitaire.app/Contents/MacOS/BetterSolitaire" --verify-bundle-game athena); \
	RC=$$?; rm -rf "$$TMP_ISOLATED"; exit $$RC
	@echo "=== 4. Running live AppKit smoke test ==="
	@rm -rf $(BUILD_DIR)/smoke
	./$(APP_BIN) --smoke-test $(CURDIR)/$(BUILD_DIR)/smoke
	@test -s $(BUILD_DIR)/smoke/klondike.png
	@test -s $(BUILD_DIR)/smoke/freecell.png
	@test -s $(BUILD_DIR)/smoke/spider.png
	@test -s $(BUILD_DIR)/smoke/specials.png
	@test -s $(BUILD_DIR)/smoke/klondike_4color.png
	@test -s $(BUILD_DIR)/smoke/freecell_dark.png
	@echo "ALL APP BUNDLE CHECKS PASSED"

# Phase 3: Shared Win32 Controller Core + Native Win32/GDI+ Frontend
$(BUILD_DIR)/bs_controller_core.o: src/ui_core/bs_controller_core.c include/bs_controller_core.h include/bs_layout.h include/bs_catalog.h include/bs_engine.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) -c $< -o $@

$(BUILD_DIR)/test_win32_core: tests/test_win32_core.c $(BUILD_DIR)/bs_controller_core.o $(BUILD_DIR)/bs_layout.o $(BUILD_DIR)/bs_catalog.o $(APP_OBJ_DIR)/bs_backend_s7.o $(BUILD_DIR)/bs_rng.o $(BUILD_DIR)/bs_engine.o $(BUILD_DIR)/bs_backend_guile_stub.o $(BUILD_DIR)/s7.o
	$(CC) $(CFLAGS_PROJECT) -I$(BUILD_DIR) -DBS_FORCE_EMBEDDED_SHIM=1 -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" $^ -lm -o $@

$(ASAN_DIR)/test_win32_core: tests/test_win32_core.c src/ui_core/bs_controller_core.c src/ui_core/bs_layout.c src/ui_core/bs_catalog.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o $(SHIM_HDR) $(CATALOG_HDR) | $(ASAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror $(ASAN_FLAGS) -Iinclude -Isrc/engine -Ithird_party/s7 -I$(BUILD_DIR) -DBS_ENABLE_GUILE=0 -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1 -DUPSTREAM_GAMES_DIR=\"$(CURDIR)/upstream/aisleriot/games\" tests/test_win32_core.c src/ui_core/bs_controller_core.c src/ui_core/bs_layout.c src/ui_core/bs_catalog.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o -lm -o $@

test-win32-core: $(BUILD_DIR)/test_win32_core $(ASAN_DIR)/test_win32_core
	./$(BUILD_DIR)/test_win32_core
	./$(ASAN_DIR)/test_win32_core

$(WIN32_DIR)/bs_catalog.o: src/ui_core/bs_catalog.c include/bs_catalog.h $(CATALOG_HDR) | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -I$(BUILD_DIR) -c $< -o $@

$(WIN32_DIR)/bs_layout.o: src/ui_core/bs_layout.c include/bs_layout.h include/bs_engine.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(WIN32_DIR)/bs_controller_core.o: src/ui_core/bs_controller_core.c include/bs_controller_core.h include/bs_layout.h include/bs_catalog.h include/bs_engine.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(WIN32_DIR)/bs_win32_decks.o: src/win32/bs_win32_decks.c src/win32/bs_win32_decks.h include/bs_engine.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(WIN32_DIR)/bs_win32_dialogs.o: src/win32/bs_win32_dialogs.c src/win32/bs_win32_dialogs.h include/bs_controller_core.h include/bs_catalog.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(WIN32_DIR)/bs_win32_main.o: src/win32/bs_win32_main.c src/win32/bs_win32_decks.h src/win32/bs_win32_dialogs.h include/bs_controller_core.h include/bs_catalog.h | $(WIN32_DIR)
	$(WIN32_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(WIN32_DIR)/BetterSolitaire.exe: $(WIN32_DIR)/bs_win32_main.o $(WIN32_DIR)/bs_win32_dialogs.o $(WIN32_DIR)/bs_win32_decks.o $(WIN32_DIR)/bs_controller_core.o $(WIN32_DIR)/bs_layout.o $(WIN32_DIR)/bs_catalog.o $(WIN32_DIR)/libbettersolitaire.a
	$(WIN32_CC) $(CFLAGS_PROJECT) $^ -lgdi32 -luser32 -lcomctl32 -lgdiplus -lshell32 -lole32 -lm -Wl,--subsystem,windows -o $@

$(WIN32_ICO): $(DECK_STAMP) scripts/build_win32_ico.py
	$(PYTHON) -B scripts/build_win32_ico.py --spade-ace $(BUILD_DIR)/decks/anglo_poker/spade_1.png --out-ico $@

win32: $(WIN32_DIR)/BetterSolitaire.exe $(WIN32_ICO) $(DECK_STAMP) scripts/gen_catalog.py src/win32/README-WINDOWS.txt
	@rm -rf $(WIN32_DIST) $(WIN32_ZIP)
	@mkdir -p $(WIN32_DIST)/games $(WIN32_DIST)/decks $(WIN32_DIST)/Licenses
	@cp $(WIN32_DIR)/BetterSolitaire.exe $(WIN32_DIST)/BetterSolitaire.exe
	@cp $(WIN32_ICO) $(WIN32_DIST)/BetterSolitaire.ico
	@cp src/win32/README-WINDOWS.txt $(WIN32_DIST)/README-WINDOWS.txt
	@cp upstream/aisleriot/games/api.scm $(WIN32_DIST)/games/
	@for g in $$($(PYTHON) -B scripts/gen_catalog.py --list); do cp "upstream/aisleriot/games/$${g}.scm" "$(WIN32_DIST)/games/"; done
	@for d in anglo_poker simplistic tango_nuevo minimum minimum_dark neoclassical neoclassical_4_color; do \
		mkdir -p "$(WIN32_DIST)/decks/$${d}"; \
		cp $(BUILD_DIR)/decks/$${d}/*.png "$(WIN32_DIST)/decks/$${d}/"; \
		rm -f "$(WIN32_DIST)/decks/$${d}/contact_sheet.png"; \
		cp $(BUILD_DIR)/decks/$${d}/deck.json "$(WIN32_DIST)/decks/$${d}/"; \
	done
	@cp LICENSE $(WIN32_DIST)/Licenses/LICENSE
	@cp upstream/aisleriot/AUTHORS $(WIN32_DIST)/Licenses/AUTHORS
	@cp upstream/aisleriot/COPYING.GPL3 $(WIN32_DIST)/Licenses/COPYING.GPL3
	@cp upstream/aisleriot/COPYING.LGPL3 $(WIN32_DIST)/Licenses/COPYING.LGPL3
	@cp upstream/aisleriot/COPYING.CC0 $(WIN32_DIST)/Licenses/COPYING.CC0
	@cp upstream/aisleriot/COPYING.CC-BY-4.0 $(WIN32_DIST)/Licenses/COPYING.CC-BY-4.0
	@cp upstream/aisleriot/COPYING.OFL1.1 $(WIN32_DIST)/Licenses/COPYING.OFL1.1
	@cp upstream/aisleriot/COPYING.README $(WIN32_DIST)/Licenses/COPYING.README
	@cp upstream/aisleriot/cards/README.anglo_poker $(WIN32_DIST)/Licenses/README.anglo_poker
	@cp upstream/aisleriot/cards/README.simplistic $(WIN32_DIST)/Licenses/README.simplistic
	@cp upstream/aisleriot/cards/README.tango_nuevo $(WIN32_DIST)/Licenses/README.tango_nuevo
	@cp upstream/aisleriot/cards/README.minimum $(WIN32_DIST)/Licenses/README.minimum
	@cp upstream/aisleriot/cards/README.neoclassical $(WIN32_DIST)/Licenses/README.neoclassical
	@cp third_party/s7/LICENSE $(WIN32_DIST)/Licenses/s7-LICENSE
	@$(PYTHON) -B -c 'import pathlib, zipfile, sys; root=pathlib.Path(sys.argv[1]); zpath=pathlib.Path(sys.argv[2]); files=sorted(p for p in root.rglob("*") if p.is_file()); zf=zipfile.ZipFile(zpath,"w",compression=zipfile.ZIP_DEFLATED); [zf.write(p, (pathlib.Path("BetterSolitaire")/p.relative_to(root)).as_posix()) for p in files]; zf.close(); print(f"WIN32 DIST & ZIP OK: {zpath} ({len(files)} files, {zpath.stat().st_size} bytes)")' $(WIN32_DIST) $(WIN32_ZIP)

test-win32: win32
	@echo "=== 1. PE32+ GUI / Imports / Delay-load / Path Leak Audit ==="
	@$(PYTHON) -B tests/check_win32_pe.py --gui --checkout-dir $(CURDIR) $(WIN32_DIST)/BetterSolitaire.exe
	@echo "=== 2. Verifying exact dist directory and ZIP member parity ==="
	@$(PYTHON) -B -c 'import pathlib, subprocess, sys, zipfile; \
dist=pathlib.Path(sys.argv[1]); zpath=pathlib.Path(sys.argv[2]); \
dist_set={p.relative_to(dist).as_posix() for p in dist.rglob("*") if p.is_file()}; \
zf=zipfile.ZipFile(zpath); \
zip_raw=[n for n in zf.namelist() if not n.endswith("/")]; \
assert len(zip_raw)==len(set(zip_raw)), "Duplicate ZIP entries"; \
assert all(n.startswith("BetterSolitaire/") for n in zip_raw), "ZIP entries must live under BetterSolitaire/"; \
zip_set={n[len("BetterSolitaire/"):] for n in zip_raw}; \
assert dist_set==zip_set, f"Dist vs ZIP mismatch: {dist_set^zip_set}"; \
games=subprocess.check_output([sys.executable,"-B","scripts/gen_catalog.py","--list"],text=True).splitlines(); \
assert len(games)==91; \
decks=["anglo_poker","simplistic","tango_nuevo","minimum","minimum_dark","neoclassical","neoclassical_4_color"]; \
suits=["club","diamond","heart","spade"]; \
ranks=["1","2","3","4","5","6","7","8","9","10","jack","queen","king"]; \
keys=[f"{s}_{r}" for s in suits for r in ranks]+["joker_black","joker_red","back"]; \
licenses=["LICENSE","AUTHORS","COPYING.GPL3","COPYING.LGPL3","COPYING.CC0","COPYING.CC-BY-4.0","COPYING.OFL1.1","COPYING.README","README.anglo_poker","README.simplistic","README.tango_nuevo","README.minimum","README.neoclassical","s7-LICENSE"]; \
expected={"BetterSolitaire.exe","BetterSolitaire.ico","README-WINDOWS.txt","games/api.scm"}; \
expected|={f"games/{g}.scm" for g in games}; \
expected|={f"decks/{d}/{k}.png" for d in decks for k in keys}; \
expected|={f"decks/{d}/deck.json" for d in decks}; \
expected|={f"Licenses/{l}" for l in licenses}; \
assert dist_set==expected, f"Unexpected member set diff: {dist_set^expected}"; \
print(f"WIN32 PACKAGE AUDIT PASSED: {len(expected)} exact files verified in dir & ZIP (92 .scm, 385 PNGs, 7 deck.json, 14 Licenses).")' $(WIN32_DIST) $(WIN32_ZIP)

# Phase 4: Pure-C PNG Decoder, ABI-Pinned SDL 2.0.14 Loader, 90's Devuan/Lunduke Linux Frontend
$(LINUX_X64_DIR) $(LINUX_MAC_DIR) $(LINUX_NATIVE_DIR):
	@mkdir -p $@

$(BUILD_DIR)/bs_png.o: src/ui_core/bs_png.c include/bs_png.h | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) -c $< -o $@

$(BUILD_DIR)/test_png: tests/test_png.c $(BUILD_DIR)/bs_png.o | $(BUILD_DIR)
	$(CC) $(CFLAGS_PROJECT) $^ -o $@

$(ASAN_DIR)/test_png: tests/test_png.c src/ui_core/bs_png.c include/bs_png.h | $(ASAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror $(ASAN_FLAGS) -Iinclude tests/test_png.c src/ui_core/bs_png.c -o $@

test-png: $(BUILD_DIR)/test_png $(ASAN_DIR)/test_png $(DECK_STAMP)
	@$(PYTHON) -B -c 'import pathlib, struct, sys; from scripts.build_decks import decode_png_rgba; decks=["anglo_poker","simplistic","tango_nuevo","minimum","minimum_dark","neoclassical","neoclassical_4_color"]; suits=["club","diamond","heart","spade"]; ranks=["1","2","3","4","5","6","7","8","9","10","jack","queen","king"]; keys=[f"{s}_{r}" for s in suits for r in ranks]+["joker_black","joker_red","back"]; out=open(sys.argv[1],"wb"); [out.write(struct.pack("<II", *decode_png_rgba(pathlib.Path(f"build/decks/{d}/{k}.png").read_bytes())[:2]) + decode_png_rgba(pathlib.Path(f"build/decks/{d}/{k}.png").read_bytes())[2]) for d in decks for k in keys]; out.close()' $(BUILD_DIR)/png_ref_385.bin
	./$(BUILD_DIR)/test_png $(BUILD_DIR)/decks $(BUILD_DIR)/png_ref_385.bin
	./$(ASAN_DIR)/test_png $(BUILD_DIR)/decks $(BUILD_DIR)/png_ref_385.bin
	@rm -f $(BUILD_DIR)/png_ref_385.bin

SDL2_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null || echo -I/opt/homebrew/include)

$(LINUX_MAC_DIR)/bs_sdl2_loader.o: src/linux/bs_sdl2_loader.c src/linux/bs_sdl2_loader.h | $(LINUX_MAC_DIR)
	$(CC) $(CFLAGS_PROJECT) -Isrc/linux -DBS_SDL2_DYNAMIC=1 -c $< -o $@

$(LINUX_MAC_DIR)/bs_retro_ui.o: src/linux/bs_retro_ui.c src/linux/bs_retro_ui.h src/linux/bs_font8x16.h src/linux/bs_sdl2_loader.h include/bs_controller_core.h include/bs_catalog.h include/bs_png.h | $(LINUX_MAC_DIR)
	$(CC) $(CFLAGS_PROJECT) -Isrc/linux -c $< -o $@

$(LINUX_MAC_DIR)/bs_linux_main.o: src/linux/bs_linux_main.c src/linux/bs_retro_ui.h src/linux/bs_sdl2_loader.h include/bs_controller_core.h include/bs_catalog.h include/bs_png.h | $(LINUX_MAC_DIR)
	$(CC) $(CFLAGS_PROJECT) -Isrc/linux -c $< -o $@

$(LINUX_MAC_DIR)/test_sdl2_abi: tests/test_sdl2_abi.c $(LINUX_MAC_DIR)/bs_sdl2_loader.o | $(LINUX_MAC_DIR)
	$(CC) $(CFLAGS_PROJECT) $(SDL2_CFLAGS) -Isrc/linux -DBS_SDL2_DYNAMIC=1 $^ -ldl -o $@

$(LINUX_MAC_DIR)/BetterSolitaire: $(LINUX_MAC_DIR)/bs_linux_main.o $(LINUX_MAC_DIR)/bs_retro_ui.o $(LINUX_MAC_DIR)/bs_sdl2_loader.o $(BUILD_DIR)/bs_png.o $(BUILD_DIR)/bs_controller_core.o $(BUILD_DIR)/bs_layout.o $(BUILD_DIR)/bs_catalog.o $(APP_OBJ_DIR)/libbettersolitaire_app.a
	$(CC) $(CFLAGS_PROJECT) $^ -ldl -lm -o $@

$(ASAN_DIR)/BetterSolitaire_linux_ui: src/linux/bs_linux_main.c src/linux/bs_retro_ui.c src/linux/bs_sdl2_loader.c src/ui_core/bs_png.c src/ui_core/bs_controller_core.c src/ui_core/bs_layout.c src/ui_core/bs_catalog.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o $(SHIM_HDR) $(CATALOG_HDR) | $(ASAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -Werror $(ASAN_FLAGS) -Iinclude -Isrc/engine -Isrc/linux -Ithird_party/s7 -I$(BUILD_DIR) -DBS_SDL2_DYNAMIC=1 -DBS_ENABLE_GUILE=0 -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1 src/linux/bs_linux_main.c src/linux/bs_retro_ui.c src/linux/bs_sdl2_loader.c src/ui_core/bs_png.c src/ui_core/bs_controller_core.c src/ui_core/bs_layout.c src/ui_core/bs_catalog.c src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_s7.c src/engine/bs_backend_guile.c $(ASAN_DIR)/s7.o -ldl -lm -o $@

test-linux-ui: $(LINUX_MAC_DIR)/test_sdl2_abi $(LINUX_MAC_DIR)/BetterSolitaire $(ASAN_DIR)/BetterSolitaire_linux_ui $(DECK_STAMP)
	./$(LINUX_MAC_DIR)/test_sdl2_abi
	@rm -rf $(BUILD_DIR)/smoke_linux
	./$(LINUX_MAC_DIR)/BetterSolitaire --games-dir upstream/aisleriot/games --decks-dir $(BUILD_DIR)/decks --smoke-test $(BUILD_DIR)/smoke_linux
	@test -s $(BUILD_DIR)/smoke_linux/klondike_90s.png
	@test -s $(BUILD_DIR)/smoke_linux/freecell_90s.png
	@test -s $(BUILD_DIR)/smoke_linux/picker_90s.png
	@test -s $(BUILD_DIR)/smoke_linux/klondike_teal_4color_90s.png
	@rm -rf $(BUILD_DIR)/smoke_linux_headless
	SDL_VIDEODRIVER=x11 ./$(LINUX_MAC_DIR)/BetterSolitaire --games-dir upstream/aisleriot/games --decks-dir $(BUILD_DIR)/decks --smoke-test $(BUILD_DIR)/smoke_linux_headless
	@test -s $(BUILD_DIR)/smoke_linux_headless/klondike_90s.png
	@rm -rf $(BUILD_DIR)/smoke_linux_headless
	@rm -rf $(BUILD_DIR)/smoke_linux_asan
	SDL_VIDEODRIVER=x11 ./$(ASAN_DIR)/BetterSolitaire_linux_ui --games-dir upstream/aisleriot/games --decks-dir $(BUILD_DIR)/decks --smoke-test $(BUILD_DIR)/smoke_linux_asan
	@test -s $(BUILD_DIR)/smoke_linux_asan/klondike_90s.png
	@rm -rf $(BUILD_DIR)/smoke_linux_asan

# Cross-compiled x86_64-linux-gnu.2.31 ELF + 502-file portable tarball
LINUX_CC := $(ZIG) cc -target x86_64-linux-gnu.2.31
LINUX_AR := $(ZIG) ar

$(LINUX_X64_DIR)/s7.o: third_party/s7/s7.c third_party/s7/s7.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_S7_TU) -c $< -o $@

$(LINUX_X64_DIR)/bs_rng.o: src/engine/bs_rng.c include/bs_engine.h src/engine/bs_engine_internal.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(LINUX_X64_DIR)/bs_engine.o: src/engine/bs_engine.c include/bs_engine.h src/engine/bs_engine_internal.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(LINUX_X64_DIR)/bs_backend_s7.o: src/engine/bs_backend_s7.c include/bs_engine.h src/engine/bs_engine_internal.h $(SHIM_HDR) third_party/s7/s7.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -Ithird_party/s7 -I$(BUILD_DIR) -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1 -c $< -o $@

$(LINUX_X64_DIR)/bs_backend_guile_stub.o: src/engine/bs_backend_guile.c include/bs_engine.h src/engine/bs_engine_internal.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -DBS_ENABLE_GUILE=0 -c $< -o $@

$(LINUX_X64_DIR)/libbettersolitaire.a: $(LINUX_X64_DIR)/bs_rng.o $(LINUX_X64_DIR)/bs_engine.o $(LINUX_X64_DIR)/bs_backend_s7.o $(LINUX_X64_DIR)/bs_backend_guile_stub.o $(LINUX_X64_DIR)/s7.o
	$(LINUX_AR) rcs $@ $^

$(LINUX_X64_DIR)/bs_catalog.o: src/ui_core/bs_catalog.c include/bs_catalog.h $(CATALOG_HDR) | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -I$(BUILD_DIR) -c $< -o $@

$(LINUX_X64_DIR)/bs_layout.o: src/ui_core/bs_layout.c include/bs_layout.h include/bs_engine.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(LINUX_X64_DIR)/bs_controller_core.o: src/ui_core/bs_controller_core.c include/bs_controller_core.h include/bs_layout.h include/bs_catalog.h include/bs_engine.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(LINUX_X64_DIR)/bs_png.o: src/ui_core/bs_png.c include/bs_png.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -c $< -o $@

$(LINUX_X64_DIR)/bs_sdl2_loader.o: src/linux/bs_sdl2_loader.c src/linux/bs_sdl2_loader.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -Isrc/linux -DBS_SDL2_DYNAMIC=1 -c $< -o $@

$(LINUX_X64_DIR)/bs_retro_ui.o: src/linux/bs_retro_ui.c src/linux/bs_retro_ui.h src/linux/bs_font8x16.h src/linux/bs_sdl2_loader.h include/bs_controller_core.h include/bs_catalog.h include/bs_png.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -Isrc/linux -c $< -o $@

$(LINUX_X64_DIR)/bs_linux_main.o: src/linux/bs_linux_main.c src/linux/bs_retro_ui.h src/linux/bs_sdl2_loader.h include/bs_controller_core.h include/bs_catalog.h include/bs_png.h | $(LINUX_X64_DIR)
	$(LINUX_CC) $(CFLAGS_PROJECT) -Isrc/linux -c $< -o $@

$(LINUX_X64_DIR)/BetterSolitaire: $(LINUX_X64_DIR)/bs_linux_main.o $(LINUX_X64_DIR)/bs_retro_ui.o $(LINUX_X64_DIR)/bs_sdl2_loader.o $(LINUX_X64_DIR)/bs_png.o $(LINUX_X64_DIR)/bs_controller_core.o $(LINUX_X64_DIR)/bs_layout.o $(LINUX_X64_DIR)/bs_catalog.o $(LINUX_X64_DIR)/libbettersolitaire.a
	$(LINUX_CC) $(CFLAGS_PROJECT) -Wl,--strip-all $^ -ldl -lm -lpthread -o $@

$(LINUX_PNG_ICON): $(DECK_STAMP) scripts/build_win32_ico.py
	$(PYTHON) -B scripts/build_win32_ico.py --spade-ace $(BUILD_DIR)/decks/anglo_poker/spade_1.png --out-png-256 $@

linux: $(LINUX_X64_DIR)/BetterSolitaire $(LINUX_PNG_ICON) $(DECK_STAMP) scripts/gen_catalog.py src/linux/README-DEVUAN.txt src/linux/BetterSolitaire.desktop
	@rm -rf $(LINUX_DIST) $(LINUX_TAR)
	@mkdir -p $(LINUX_DIST)/games $(LINUX_DIST)/decks $(LINUX_DIST)/Licenses
	@cp $(LINUX_X64_DIR)/BetterSolitaire $(LINUX_DIST)/BetterSolitaire
	@chmod 0755 $(LINUX_DIST)/BetterSolitaire
	@cp $(LINUX_PNG_ICON) $(LINUX_DIST)/BetterSolitaire.png
	@cp src/linux/BetterSolitaire.desktop $(LINUX_DIST)/BetterSolitaire.desktop
	@cp src/linux/README-DEVUAN.txt $(LINUX_DIST)/README-DEVUAN.txt
	@cp upstream/aisleriot/games/api.scm $(LINUX_DIST)/games/
	@for g in $$($(PYTHON) -B scripts/gen_catalog.py --list); do cp "upstream/aisleriot/games/$${g}.scm" "$(LINUX_DIST)/games/"; done
	@for d in anglo_poker simplistic tango_nuevo minimum minimum_dark neoclassical neoclassical_4_color; do \
		mkdir -p "$(LINUX_DIST)/decks/$${d}"; \
		cp $(BUILD_DIR)/decks/$${d}/*.png "$(LINUX_DIST)/decks/$${d}/"; \
		rm -f "$(LINUX_DIST)/decks/$${d}/contact_sheet.png"; \
		cp $(BUILD_DIR)/decks/$${d}/deck.json "$(LINUX_DIST)/decks/$${d}/"; \
	done
	@cp LICENSE $(LINUX_DIST)/Licenses/LICENSE
	@cp upstream/aisleriot/AUTHORS $(LINUX_DIST)/Licenses/AUTHORS
	@cp upstream/aisleriot/COPYING.GPL3 $(LINUX_DIST)/Licenses/COPYING.GPL3
	@cp upstream/aisleriot/COPYING.LGPL3 $(LINUX_DIST)/Licenses/COPYING.LGPL3
	@cp upstream/aisleriot/COPYING.CC0 $(LINUX_DIST)/Licenses/COPYING.CC0
	@cp upstream/aisleriot/COPYING.CC-BY-4.0 $(LINUX_DIST)/Licenses/COPYING.CC-BY-4.0
	@cp upstream/aisleriot/COPYING.OFL1.1 $(LINUX_DIST)/Licenses/COPYING.OFL1.1
	@cp upstream/aisleriot/COPYING.README $(LINUX_DIST)/Licenses/COPYING.README
	@cp upstream/aisleriot/cards/README.anglo_poker $(LINUX_DIST)/Licenses/README.anglo_poker
	@cp upstream/aisleriot/cards/README.simplistic $(LINUX_DIST)/Licenses/README.simplistic
	@cp upstream/aisleriot/cards/README.tango_nuevo $(LINUX_DIST)/Licenses/README.tango_nuevo
	@cp upstream/aisleriot/cards/README.minimum $(LINUX_DIST)/Licenses/README.minimum
	@cp upstream/aisleriot/cards/README.neoclassical $(LINUX_DIST)/Licenses/README.neoclassical
	@cp third_party/s7/LICENSE $(LINUX_DIST)/Licenses/s7-LICENSE
	@$(PYTHON) -B -c 'import gzip, pathlib, sys, tarfile; \
root=pathlib.Path(sys.argv[1]); tpath=pathlib.Path(sys.argv[2]); \
files=sorted(p for p in root.rglob("*") if p.is_file()); \
norm=lambda ti: (setattr(ti,"uid",0),setattr(ti,"gid",0),setattr(ti,"uname",""),setattr(ti,"gname",""),setattr(ti,"mtime",1700000000),ti)[-1]; \
raw_f=open(tpath,"wb"); gz=gzip.GzipFile(filename="",mode="wb",fileobj=raw_f,mtime=0); \
tf=tarfile.open(fileobj=gz,mode="w"); \
[tf.add(p, arcname=(pathlib.Path("BetterSolitaire")/p.relative_to(root)).as_posix(), filter=norm) for p in files]; \
tf.close(); gz.close(); raw_f.close(); \
print(f"LINUX DIST & TARBALL OK: {tpath} ({len(files)} files, {tpath.stat().st_size} bytes)")' $(LINUX_DIST) $(LINUX_TAR)

test-linux: linux
	@echo "=== 1. ELF64 x86-64 / PT_INTERP / DT_NEEDED / GLIBC <= 2.31 / Tarball Ownership / Path Leak Audit ==="
	@$(PYTHON) -B tests/check_linux_elf.py --checkout-dir $(CURDIR) --tarball $(LINUX_TAR) $(LINUX_DIST)/BetterSolitaire
	@echo "=== 2. Verifying build_decks.py Python 3.9 compatibility & syntax ==="
	@$(PYTHON) -B -c 'import pathlib; src=pathlib.Path("scripts/build_decks.py").read_text(encoding="utf-8"); assert "from __future__ import annotations" in src.splitlines()[:10], "Missing from __future__ import annotations in scripts/build_decks.py"; compile(src, "scripts/build_decks.py", "exec")'
	@echo "=== 3. Verifying exact 502-file dist directory & tarball parity ==="
	@$(PYTHON) -B -c 'import pathlib, subprocess, sys, tarfile; \
dist=pathlib.Path(sys.argv[1]); tpath=pathlib.Path(sys.argv[2]); \
dist_set={p.relative_to(dist).as_posix() for p in dist.rglob("*") if p.is_file()}; \
tf=tarfile.open(tpath,"r:gz"); \
members=[m for m in tf.getmembers() if m.isfile()]; \
tar_raw=[m.name for m in members]; \
assert len(tar_raw)==len(set(tar_raw)), "Duplicate tarball entries"; \
assert all(n.startswith("BetterSolitaire/") for n in tar_raw), "Tarball entries must live under BetterSolitaire/"; \
tar_set={n[len("BetterSolitaire/"):] for n in tar_raw}; \
assert dist_set==tar_set, f"Dist vs tarball mismatch: {dist_set^tar_set}"; \
exe_m=[m for m in members if m.name=="BetterSolitaire/BetterSolitaire"]; \
assert len(exe_m)==1 and (exe_m[0].mode & 0o755)==0o755, f"BetterSolitaire mode must include 0755, got {oct(exe_m[0].mode)}"; \
games=subprocess.check_output([sys.executable,"-B","scripts/gen_catalog.py","--list"],text=True).splitlines(); \
assert len(games)==91; \
decks=["anglo_poker","simplistic","tango_nuevo","minimum","minimum_dark","neoclassical","neoclassical_4_color"]; \
suits=["club","diamond","heart","spade"]; \
ranks=["1","2","3","4","5","6","7","8","9","10","jack","queen","king"]; \
keys=[f"{s}_{r}" for s in suits for r in ranks]+["joker_black","joker_red","back"]; \
licenses=["LICENSE","AUTHORS","COPYING.GPL3","COPYING.LGPL3","COPYING.CC0","COPYING.CC-BY-4.0","COPYING.OFL1.1","COPYING.README","README.anglo_poker","README.simplistic","README.tango_nuevo","README.minimum","README.neoclassical","s7-LICENSE"]; \
expected={"BetterSolitaire","BetterSolitaire.desktop","BetterSolitaire.png","README-DEVUAN.txt","games/api.scm"}; \
expected|={f"games/{g}.scm" for g in games}; \
expected|={f"decks/{d}/{k}.png" for d in decks for k in keys}; \
expected|={f"decks/{d}/deck.json" for d in decks}; \
expected|={f"Licenses/{l}" for l in licenses}; \
assert len(expected)==502, f"Expected 502, got {len(expected)}"; \
assert dist_set==expected, f"Unexpected member set diff: {dist_set^expected}"; \
print(f"LINUX PACKAGE AUDIT PASSED: {len(expected)} exact files verified in dir & tarball (92 .scm, 385 PNGs, 7 deck.json, 14 Licenses).")' $(LINUX_DIST) $(LINUX_TAR)

# Native Linux source build target (for Devuan / Lunduke OS hosts with build-essential + libsdl2-dev)
$(LINUX_NATIVE_DIR)/s7.o: third_party/s7/s7.c third_party/s7/s7.h | $(LINUX_NATIVE_DIR)
	$(CC) $(CFLAGS_S7_TU) -c $< -o $@

$(LINUX_NATIVE_DIR)/bs_backend_s7.o: src/engine/bs_backend_s7.c include/bs_engine.h src/engine/bs_engine_internal.h $(SHIM_HDR) third_party/s7/s7.h | $(LINUX_NATIVE_DIR)
	$(CC) $(CFLAGS_PROJECT) -Ithird_party/s7 -I$(BUILD_DIR) -DBS_HAVE_EMBEDDED_SHIM=1 -DBS_FORCE_EMBEDDED_SHIM=1 -c $< -o $@

linux-native: $(LINUX_NATIVE_DIR)/s7.o $(LINUX_NATIVE_DIR)/bs_backend_s7.o $(SHIM_HDR) $(CATALOG_HDR) | $(LINUX_NATIVE_DIR)
	$(CC) $(CFLAGS_PROJECT) -Isrc/linux -I$(BUILD_DIR) $(SDL2_CFLAGS) -DBS_SDL2_DYNAMIC=0 -DBS_ENABLE_GUILE=0 \
		src/linux/bs_linux_main.c src/linux/bs_retro_ui.c src/linux/bs_sdl2_loader.c \
		src/ui_core/bs_png.c src/ui_core/bs_controller_core.c src/ui_core/bs_layout.c src/ui_core/bs_catalog.c \
		src/engine/bs_rng.c src/engine/bs_engine.c src/engine/bs_backend_guile.c \
		$(LINUX_NATIVE_DIR)/bs_backend_s7.o $(LINUX_NATIVE_DIR)/s7.o \
		$$(pkg-config --libs sdl2) -lm -o $(LINUX_NATIVE_DIR)/BetterSolitaire
	@echo "NATIVE LINUX BUILD OK: $(LINUX_NATIVE_DIR)/BetterSolitaire"

clean:
	rm -rf $(BUILD_DIR)
