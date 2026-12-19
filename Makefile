SHELL := /bin/sh
export MACOSX_DEPLOYMENT_TARGET = 26.0
APP := Satto.app
MAC := $(APP)/Contents/MacOS
RES := $(APP)/Contents/Resources
BIN := $(MAC)/Satto
ICON := target/Satto.icns
SOURCES := $(wildcard src/*.rs mac/*.m mac/*.h native/*.h) build.rs Cargo.toml Cargo.lock

.PHONY: all check test smoke run verify
all: $(BIN)
$(ICON): tools/Icon.m
	mkdir -p target/Satto.iconset
	xcrun clang -O2 -fobjc-arc -framework AppKit -framework CoreGraphics -o target/icon tools/Icon.m
	target/icon target/Satto.iconset
	iconutil -c icns target/Satto.iconset -o $(ICON)

$(BIN): $(SOURCES) mac/Info.plist $(ICON) Makefile
	cargo build --release --locked
	mkdir -p "$(MAC)" "$(RES)"
	cp mac/Info.plist "$(APP)/Contents/Info.plist"
	cp $(ICON) "$(RES)/Satto.icns"
	cp target/release/satto target/SattoNew
	mv -f target/SattoNew "$(BIN)"
	codesign --force --sign - --identifier local.tiida.Satto "$(APP)"
	codesign --verify --strict "$(APP)"

test:
	cargo test --locked

check: test
	cargo fmt --check
	cargo clippy --locked --all-targets -- -D warnings
	xcrun clang -fsyntax-only -Wall -Wextra -Werror -Wno-unused-parameter -fobjc-arc mac/*.m

smoke: $(BIN)
	"$(BIN)" --smoke-test target/check

verify: check smoke
	plutil -lint "$(APP)/Contents/Info.plist"
	codesign --verify --strict "$(APP)"

run: $(BIN)
	open "$(APP)"
