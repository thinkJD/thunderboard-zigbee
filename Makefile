DEVICE := EFR32MG1P132F256GM48
SLC_HOME := $(CURDIR)/.deps/home
OPENOCD := openocd -f interface/jlink.cfg -c "transport select swd; adapter speed 400" -f target/efm32.cfg \
	-c "reset_config srst_only srst_nogate connect_deassert_srst"
IMAGE := build/build/debug/thunderboard.hex

.PHONY: all generate build flash restore monitor clean

all: build

generate:
	rm -rf build
	HOME=$(SLC_HOME) slc generate --trust-totality --with $(DEVICE) \
		--project-file $(CURDIR)/firmware/thunderboard.slcp --export-destination $(CURDIR)/build \
		--copy-proj-sources --new-project --toolchain toolchain_gcc --sdk "$(GSDK)" --output-type makefile \
		--tool-path=$(CURDIR)/.deps/python/python --tool-path=$(CURDIR)/.deps/zap \
		--toolchain-locations=gcc:$(ARM_GCC_DIR)
	HOME=$(SLC_HOME) .deps/zap/zap-cli generate --zcl $(CURDIR)/firmware/config/zcl/zcl-zap.json \
		--generationTemplate "$(GSDK)/protocol/zigbee/app/framework/gen-template/gen-templates.json" \
		--in $(CURDIR)/firmware/config/zcl/zcl_config.zap --out $(CURDIR)/build/autogen

build: generate
	$(MAKE) -C build -f thunderboard.Makefile -j8

flash:
	for try in 1 2 3 4 5 6 7 8 9 10; do $(OPENOCD) -c init -c halt -c "flash write_image erase $(IMAGE)" -c "verify_image $(IMAGE)" -c "reset run" -c shutdown && exit 0; done; exit 1

restore:
	for try in 1 2 3 4 5 6 7 8 9 10; do $(OPENOCD) -c init -c halt -c "flash write_image erase backup/factory-flash.bin 0x0" -c "verify_image backup/factory-flash.bin 0x0" -c "reset run" -c shutdown && exit 0; done; exit 1

monitor:
	python3 -m serial.tools.miniterm /dev/cu.usbmodem0004400841271 115200

clean:
	rm -rf build
