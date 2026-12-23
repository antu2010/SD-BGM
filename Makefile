# Self-contained SD-BGM workspace. AudioBridge is vendored in ./audiobridge.
.PHONY: all module sdk plugin package test clean check-env

DIST := $(CURDIR)/dist/sd
AROMA := $(DIST)/wiiu/environments/aroma

all: module sdk plugin

module:
	$(MAKE) -C audiobridge/module

sdk:
	$(MAKE) -C audiobridge/sdk

plugin: sdk
	$(MAKE) -C sd-bgm

package: all
	mkdir -p $(AROMA)/modules $(AROMA)/plugins
	cp audiobridge/module/homebrew_audiobridge.wms $(AROMA)/modules/
	cp sd-bgm/sd_background_music.wps $(AROMA)/plugins/
	@echo "Copy $(DIST)/* onto the SD-card root."

test:
	$(MAKE) -C audiobridge host-tests
	bash sd-bgm/tests/run_tests.sh

check-env:
	bash tools/verify-toolchain.sh

clean:
	$(MAKE) -C audiobridge clean
	$(MAKE) -C sd-bgm clean
	rm -rf dist
