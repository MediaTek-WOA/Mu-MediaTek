# Build Windows 11 ARM64 native kernel drivers (.sys) for MT6895 (yuechu / pearl)
# Uses host clang + lld-link + ARM64 import libs extracted from Windows 11 boot.wim.

CC      := clang
LD      := lld-link
LIBDIR  ?= /home/mytiantian/Mu-Silicium-backups/windrv-tools/libs
OUTDIR  := build

CFLAGS  := --target=aarch64-pc-windows-msvc \
           -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-microsoft-anon-tag \
           -ffreestanding -fno-stack-protector -fno-builtin \
           -mno-red-zone -fms-extensions -fms-compatibility \
           -Iinclude

LDFLAGS := /machine:arm64 /subsystem:native,10.00 /osversion:10.00 /driver:wdm \
           /entry:DriverEntry /nodefaultlib /tsaware:no /fixed:no /dynamicbase \
           /base:0x140000000 /opt:ref /opt:icf /incremental:no /integritycheck:no

all: $(OUTDIR)/mtkufs.sys $(OUTDIR)/syna3907.sys $(OUTDIR)/mtkbat.sys $(OUTDIR)/mtkkeys.sys

$(OUTDIR):
	mkdir -p $(OUTDIR)

$(OUTDIR)/mtkufs.obj: mtkufs/mtkufs.c include/win_wdm.h | $(OUTDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUTDIR)/mtkufs.sys: $(OUTDIR)/mtkufs.obj
	$(LD) $(LDFLAGS) $< $(LIBDIR)/storport.lib $(LIBDIR)/ntoskrnl.lib /out:$@

$(OUTDIR)/syna3907.obj: syna3907/syna3907.c include/win_wdm.h | $(OUTDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUTDIR)/syna3907.sys: $(OUTDIR)/syna3907.obj
	$(LD) $(LDFLAGS) $< $(LIBDIR)/hidclass.lib $(LIBDIR)/ntoskrnl.lib /out:$@

$(OUTDIR)/mtkbat.obj: mtkbat/mtkbat.c include/win_wdm.h | $(OUTDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUTDIR)/mtkbat.sys: $(OUTDIR)/mtkbat.obj
	$(LD) $(LDFLAGS) $< $(LIBDIR)/battc.lib $(LIBDIR)/ntoskrnl.lib /out:$@

$(OUTDIR)/mtkkeys.obj: mtkkeys/mtkkeys.c include/win_wdm.h | $(OUTDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUTDIR)/mtkkeys.sys: $(OUTDIR)/mtkkeys.obj
	$(LD) $(LDFLAGS) $< $(LIBDIR)/hidclass.lib $(LIBDIR)/ntoskrnl.lib /out:$@

clean:
	rm -rf $(OUTDIR)

.PHONY: all clean
