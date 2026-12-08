SDCC ?= sdcc
SDAZ80 ?= sdasz80
MAKEBIN ?= makebin
OUT = build
CFLAGS = -mz80 --sdcccall 1 -I src
LINKFLAGS = -mz80 --sdcccall 1 --code-loc 0x0100 --data-loc 0x8000 --no-std-crt0
CSRC = msxdos_startup main dos2_api dos2_call zip_format zip_reader zip_path vfat_lfn shortname crc32 inflate fat16_lfn zip_extract
COBJ = $(addprefix $(OUT)/,$(addsuffix .rel,$(CSRC)))

all: $(OUT)/UNZIPLFN.COM

$(OUT):
	mkdir -p $(OUT)

$(OUT)/%.rel: src/%.c | $(OUT)
	$(SDCC) $(CFLAGS) -c -o $@ $<

$(OUT)/UNZIPLFN.ihx: $(COBJ)
	$(SDCC) $(LINKFLAGS) -o $@ $(COBJ)

$(OUT)/UNZIPLFN.COM: $(OUT)/UNZIPLFN.ihx
	$(MAKEBIN) -p -o 256 $< $@

clean:
	rm -rf $(OUT)

.PHONY: all clean
