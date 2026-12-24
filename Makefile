# make test                 packet tests, no dongle or signing needed
# make check                compile everything without signing
# make TEAM=ABCDE12345      build Dongle360.app with your Apple developer team
# make install              copy it to /Applications and open it

TEAM ?=
BUNDLE_ID ?= io.github.jero237.dongle360
BUILD = xcodebuild -project Dongle360.xcodeproj -scheme Dongle360 -configuration Release \
        -derivedDataPath build -quiet BUNDLE_ID=$(BUNDLE_ID)
APP = build/Build/Products/Release/Dongle360.app

app:
	@test -n "$(TEAM)" || { echo "Usage: make TEAM=<your Apple developer team ID>"; exit 1; }
	$(BUILD) -allowProvisioningUpdates DEVELOPMENT_TEAM=$(TEAM)

check:
	$(BUILD) CODE_SIGNING_ALLOWED=NO

test:
	@mkdir -p build
	@clang++ -std=c++17 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined Tests/protocol_test.cpp -o build/protocol_test
	@build/protocol_test

install:
	rm -rf /Applications/Dongle360.app
	cp -R $(APP) /Applications/
	open /Applications/Dongle360.app

clean:
	rm -rf build

.PHONY: app check test install clean
