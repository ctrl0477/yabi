FRAMEWORK_PATH = -F/System/Library/PrivateFrameworks
FRAMEWORK      = -framework Carbon -framework Cocoa -framework CoreServices -framework SkyLight
CLI_FLAGS      =
COMMON_FLAGS   = -std=c11 -Wall -Wextra -Wshadow -fvisibility=hidden -mmacosx-version-min=15.0 -fno-objc-arc -arch arm64 -sectcreate __TEXT __info_plist $(INFO_PLIST)
BUILD_FLAGS    = $(COMMON_FLAGS) -g -O0
BUILD_PATH     = ./bin
DOC_PATH       = ./doc
SCRIPT_PATH    = ./scripts
ASSET_PATH     = ./assets
SMP_PATH       = ./examples
ARCH_PATH      = ./archive
YABI_SRC       = ./src/manifest.m
YABI_DEPS      = $(wildcard src/*.c src/*.m src/*.h src/misc/*.h) $(INFO_PLIST)
INFO_PLIST     = $(ASSET_PATH)/Info.plist
BINS           = $(BUILD_PATH)/yabi

.PHONY: all asan tsan install test man icon archive publish sign clean-build clean

all: $(BINS)

asan: BUILD_FLAGS=$(COMMON_FLAGS) -g -O0 -fsanitize=address,undefined
asan: clean-build
	$(MAKE) BUILD_FLAGS="$(BUILD_FLAGS)" $(BINS)

tsan: BUILD_FLAGS=$(COMMON_FLAGS) -g -O0 -fsanitize=thread,undefined
tsan: clean-build
	$(MAKE) BUILD_FLAGS="$(BUILD_FLAGS)" $(BINS)

install: BUILD_FLAGS=$(COMMON_FLAGS) -DNDEBUG -O3
install: clean-build
	$(MAKE) BUILD_FLAGS="$(BUILD_FLAGS)" $(BINS)

test:
	$(MAKE) -C tests

man:
	asciidoctor -b manpage $(DOC_PATH)/yabi.asciidoc -o $(DOC_PATH)/yabi.1

icon:
	python3 $(SCRIPT_PATH)/seticon.py $(ASSET_PATH)/icon/2x/icon-512px@2x.png $(BUILD_PATH)/yabi

publish:
	@ver="$$($(BUILD_PATH)/yabi --version)"; \
	ver_num="$${ver#*-v}"; \
	hash="$$(shasum -a 256 "$(BUILD_PATH)/$${ver}.tar.gz" | cut -d " " -f 1)"; \
	sed -i '' "/^VERSION=/s/.*/VERSION=\"$${ver_num}\"/" $(SCRIPT_PATH)/install.sh; \
	sed -i '' "/^EXPECTED_HASH=/s/.*/EXPECTED_HASH=\"$${hash}\"/" $(SCRIPT_PATH)/install.sh

archive:
	$(MAKE) man
	$(MAKE) install
	$(MAKE) sign
	$(MAKE) icon
	rm -rf $(ARCH_PATH)
	mkdir -p $(ARCH_PATH)
	cp -r $(BUILD_PATH) $(ARCH_PATH)/
	cp -r $(DOC_PATH) $(ARCH_PATH)/
	cp -r $(SMP_PATH) $(ARCH_PATH)/
	tar -cvzf "$(BUILD_PATH)/$$($(BUILD_PATH)/yabi --version).tar.gz" $(ARCH_PATH)
	rm -rf $(ARCH_PATH)

sign:
	@cert="$(CODESIGN_CERT)"; \
	if [ -z "$$cert" ]; then \
		if security find-identity -v -p codesigning 2>/dev/null | grep -q '"yabi-cert"'; then \
			cert="yabi-cert"; \
		else \
			cert="-"; \
		fi; \
	fi; \
	codesign -fs "$$cert" $(BUILD_PATH)/yabi

clean-build:
	rm -rf $(BUILD_PATH)

clean: clean-build

$(BUILD_PATH)/yabi: $(YABI_SRC) $(YABI_DEPS)
	mkdir -p $(BUILD_PATH)
	xcrun clang $(YABI_SRC) $(BUILD_FLAGS) $(CLI_FLAGS) $(FRAMEWORK_PATH) $(FRAMEWORK) -o $@
	codesign -fs - $@
