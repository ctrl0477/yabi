FRAMEWORK_PATH = -F/System/Library/PrivateFrameworks
FRAMEWORK      = -framework Carbon -framework Cocoa -framework CoreServices -framework SkyLight
COMMON_FLAGS   = -std=c11 -Wall -Wextra -Wshadow -Wno-unused-function -g -O0 -fvisibility=hidden -mmacosx-version-min=15.0 -fno-objc-arc -arch arm64 -DTESTS

.PHONY: clean build asan run all

all:
	$(MAKE) clean
	$(MAKE) build
	$(MAKE) run

asan:
	$(MAKE) clean
	mkdir -p ./bin
	xcrun clang ./src/tests.m $(COMMON_FLAGS) -fsanitize=address,undefined $(FRAMEWORK_PATH) $(FRAMEWORK) -o ./bin/tests
	./bin/tests

clean:
	rm -rf ./bin

build:
	mkdir -p ./bin
	xcrun clang ./src/tests.m $(COMMON_FLAGS) $(FRAMEWORK_PATH) $(FRAMEWORK) -o ./bin/tests

run:
	./bin/tests
