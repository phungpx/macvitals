PREFIX  ?= $(HOME)/.local
APPDIR  ?= $(HOME)/Applications
MACOS   := 14.0
CFLAGS  ?= -O2 -Wall -Wextra
CC      := clang
B       := build
APP     := $(B)/MacVitals.app
CORE    := $(B)/vitals.o $(B)/smc.o $(B)/ports.o $(B)/battery.o $(B)/accessories.o
HEADERS := $(wildcard Sources/Core/*.h)
SWIFT   := $(wildcard Sources/App/*.swift Sources/App/*/*.swift)
WORDS   := Resources/vi.lproj/Localizable.strings
BRIDGE  := Sources/App/Bridging-Header.h
LIBS    := -framework IOKit -framework CoreFoundation

# Some Command Line Tools updates leave an old module.modulemap next to bridging.modulemap, and
# every Swift build then fails with "redefinition of module 'SwiftBridging'". Hide the stale file
# from the compiler instead of asking for root to delete it.
SWIFTINC := $(shell xcode-select -p)/usr/include/swift
ifneq ($(and $(wildcard $(SWIFTINC)/module.modulemap),$(wildcard $(SWIFTINC)/bridging.modulemap)),)
OVERLAY  := $(B)/overlay.yaml
VFS      := -vfsoverlay $(OVERLAY) -Xcc -ivfsoverlay -Xcc $(OVERLAY)
endif

all: cli app
cli: $(B)/macvitals
app: $(APP)/Contents/_CodeSignature

vpath %.c Sources/Core Sources/CLI

$(B)/%.o: %.c $(HEADERS)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -mmacosx-version-min=$(MACOS) -ISources/Core -c $< -o $@

$(B)/macvitals: $(B)/tui.o $(CORE)
	$(CC) -mmacosx-version-min=$(MACOS) $^ -o $@ $(LIBS) -Wl,-weak-lIOReport

$(B)/overlay.yaml:
	@mkdir -p $(B) && : > $(B)/empty.modulemap
	@printf '{"version":0,"case-sensitive":"false","roots":[{"name":"%s","type":"directory","contents":[{"name":"module.modulemap","type":"file","external-contents":"%s"}]}]}\n' '$(SWIFTINC)' '$(abspath $(B)/empty.modulemap)' > $@

$(B)/app.bin: $(SWIFT) $(CORE) $(HEADERS) $(BRIDGE) $(OVERLAY)
	swiftc -O -wmo -parse-as-library -module-name MacVitals -target arm64-apple-macos$(MACOS) $(VFS) \
		-ISources/Core -import-objc-header $(BRIDGE) $(filter %.swift %.o,$^) -o $@ $(LIBS) -Xlinker -weak-lIOReport

NOTICES := LICENSE THIRD_PARTY_NOTICES.md

$(APP)/Contents/_CodeSignature: $(B)/app.bin Resources/Info.plist Resources/AppIcon.icns $(WORDS) $(NOTICES)
	mkdir -p $(APP)/Contents/MacOS $(APP)/Contents/Resources
	cp $(B)/app.bin $(APP)/Contents/MacOS/MacVitals
	# Without symbols the app is less than half the size. app.bin keeps them for debugging.
	strip -rSTx $(APP)/Contents/MacOS/MacVitals
	cp Resources/Info.plist $(APP)/Contents/
	cp Resources/AppIcon.icns $(NOTICES) $(APP)/Contents/Resources/
	cp -R Resources/vi.lproj $(APP)/Contents/Resources/
	# An ad-hoc signature identifies an app by the hash of one build. A fixed identity stays the same across updates.
	codesign --force --sign - --requirements '=designated => identifier "io.github.greenearth2003.macvitals"' $(APP)
	@touch $@

test: $(B)/battery_test $(B)/ports_test $(B)/accessories_test $(B)/heat_alarm_test $(B)/mac_shape_test $(B)/translation_test
	$(B)/battery_test
	$(B)/ports_test
	$(B)/accessories_test
	$(B)/heat_alarm_test
	$(B)/mac_shape_test
	$(B)/translation_test Sources/App $(WORDS)

# These include the file that they test, so its own object is left out.
$(B)/%_test: Tests/%_test.c Sources/Core/%.c $(CORE) $(HEADERS)
	$(CC) $(CFLAGS) -mmacosx-version-min=$(MACOS) -ISources/Core $< $(filter-out $(B)/$*.o,$(filter %.o,$^)) -o $@ $(LIBS) -Wl,-weak-lIOReport

$(B)/heat_alarm_test: Tests/heat_alarm_test.swift Sources/App/Model/HeatAlarm.swift $(OVERLAY)
	@mkdir -p $(B)
	swiftc -parse-as-library -target arm64-apple-macos$(MACOS) $(VFS) $(filter %.swift,$^) -o $@

$(B)/mac_shape_test: Tests/mac_shape_test.swift Sources/App/Model/MacShape.swift $(OVERLAY)
	@mkdir -p $(B)
	swiftc -parse-as-library -target arm64-apple-macos$(MACOS) $(VFS) $(filter %.swift,$^) -o $@

$(B)/translation_test: Tests/translation_test.swift $(OVERLAY)
	@mkdir -p $(B)
	swiftc -parse-as-library -target arm64-apple-macos$(MACOS) $(VFS) $< -o $@

install: all
	mkdir -p "$(PREFIX)/bin" "$(APPDIR)"
	install -m 755 $(B)/macvitals "$(PREFIX)/bin/macvitals"
	ditto $(APP) "$(APPDIR)/MacVitals.app"

uninstall:
	rm -f "$(PREFIX)/bin/macvitals"
	rm -r "$(APPDIR)/MacVitals.app"

dist: all
	mkdir -p $(B)/dist
	ditto -c -k --norsrc --noextattr --keepParent $(APP) $(B)/dist/MacVitals-arm64.zip
	tar --no-xattrs --no-mac-metadata --uid 0 --gid 0 --uname root --gname wheel \
		-czf $(B)/dist/macvitals-cli-arm64.tar.gz $(NOTICES) -C $(B) macvitals
	cd $(B)/dist && shasum -a 256 MacVitals-arm64.zip macvitals-cli-arm64.tar.gz > SHA256SUMS

icon: $(OVERLAY)
	mkdir -p $(B)/AppIcon.iconset
	swiftc $(VFS) Scripts/make_icon.swift -o $(B)/icon && $(B)/icon $(B)/AppIcon.iconset
	iconutil -c icns $(B)/AppIcon.iconset -o Resources/AppIcon.icns

clean:
	rm -r $(B)

.PHONY: all cli app test install uninstall dist icon clean
