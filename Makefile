# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
# W98SB: W98SB.VXD (Open Watcom), the Win32 programs (MinGW), the DOS test
# programs (Open Watcom), the core's host tests (gcc) (docs/build.md).
#
#   make            VxD, helper, runner, DOS test programs -> build/win98/, build/dos/
#   make test       win98/tests on the host (no VM) and tools/check_version.py
#   make kit        the kit for users: build/kit/W98SBKIT/, build/w98sb-<version>.zip
#   make docker     make, make test and make kit in the build container
#   make clean
#
# Open Watcom V2 is taken from $(WATCOM) (default /opt/watcom), MinGW-w64 from
# PATH ($(MINGW)). The Windows 98 test VM runs are tools/qemu/ (docs/testing.md).
WATCOM ?= /opt/watcom
OUT    := build/win98
VOUT   := $(OUT)/vxd
WENV   := WATCOM=$(WATCOM) PATH=$(WATCOM)/binl64:$$PATH INCLUDE=$(WATCOM)/h
# VxD flags: flat model, no stack checks, no default library records,
# inline 387, 32-bit enums, C99
VCFLAGS := -q -wx -we -wcd=303 -fr -s -zl -zls -mf -fpi87 -ei -6s -fp6 -oeatxhn -d0 -zastd=c99 -bt=vxd \
           -Iwin98/include -Iwin98/core -Iwin98/vxd
MINGW  ?= i686-w64-mingw32-gcc
MCFLAGS := -O2 -march=i686 -mno-sse -mfpmath=387 -fno-asynchronous-unwind-tables -Wall -Wextra -Iwin98/include
MLDFLAGS := -nostartfiles -nodefaultlibs -Wl,-e,_start@0 -Wl,--disable-dynamicbase,--disable-nxcompat,--no-insert-timestamp -s

# The ADPCM decoder behind win98/core/adpcm.h: the one C file that implements
# it (docs/build.md "The ADPCM decoder"). The VxD, the core's host tests and
# SBTEST's block generator link this file and no other decoder.
ADPCM  ?= win98/core/sox/adpcm_sox.c
ADPCM_DEPS := $(wildcard $(dir $(ADPCM))*.c $(dir $(ADPCM))*.h)

VOBJS  := $(VOUT)/main.obj $(VOUT)/vmm.obj $(VOUT)/log.obj $(VOUT)/sbcore.obj $(VOUT)/adpcm.obj $(VOUT)/direct.obj $(VOUT)/timerfix.obj
VHDRS  := $(wildcard win98/vxd/*.h win98/core/*.h win98/include/*.h)

all: $(OUT)/W98SB.VXD $(OUT)/IRQHOG.VXD $(OUT)/W98RUN.EXE $(OUT)/WINFM.EXE $(OUT)/W98SBH.EXE $(OUT)/W98SBUI.DLL dos

$(VOUT)/%.obj: win98/vxd/%.c $(VHDRS)
	@mkdir -p $(VOUT)
	$(WENV) wcc386 $(VCFLAGS) -fo=$@ $<
$(VOUT)/sbcore.obj $(VOUT)/direct.obj $(VOUT)/timerfix.obj: $(VOUT)/%.obj: win98/core/%.c $(VHDRS)
	@mkdir -p $(VOUT)
	$(WENV) wcc386 $(VCFLAGS) -fo=$@ $<

$(VOUT)/adpcm.obj: $(ADPCM) $(ADPCM_DEPS) $(VHDRS) Makefile
	@mkdir -p $(VOUT)
	$(WENV) wcc386 $(VCFLAGS) -fo=$@ $(ADPCM)

$(VOUT)/w98sb.lnk: Makefile
	@mkdir -p $(VOUT)
	@{ echo "system win_vxd"; \
	   echo "option nodefaultlibs, quiet, map=$(VOUT)/w98sb.map"; \
	   echo "name $(OUT)/W98SB.VXD"; \
	   for o in $(VOBJS); do echo "file $$o"; done; \
	   echo "library $(WATCOM)/lib386/nt/clib3s.lib"; \
	   for s in _TEXT _DATA CONST CONST2 _BSS; do echo "segment '$$s' PRELOAD NONDISCARDABLE"; done; \
	   echo "export W98SB_DDB.1"; } > $@

$(OUT)/W98SB.VXD: $(VOBJS) $(VOUT)/w98sb.lnk tools/lefix.py
	$(WENV) wlink @$(VOUT)/w98sb.lnk
	python3 -I tools/lefix.py $@

# test double: another driver owns the SB's IRQ (win98/tests/irqhog)
$(OUT)/IRQHOG.VXD: win98/tests/irqhog/irqhog.c $(VHDRS) tools/lefix.py
	@mkdir -p $(VOUT)
	$(WENV) wcc386 $(VCFLAGS) -fo=$(VOUT)/irqhog.obj $<
	@{ echo "system win_vxd"; echo "option nodefaultlibs, quiet"; echo "name $@"; echo "file $(VOUT)/irqhog.obj"; \
	   for s in _TEXT _DATA CONST CONST2 _BSS; do echo "segment '$$s' PRELOAD NONDISCARDABLE"; done; \
	   echo "export IRQHOG_DDB.1"; } > $(VOUT)/irqhog.lnk
	$(WENV) wlink @$(VOUT)/irqhog.lnk
	python3 -I tools/lefix.py $@

$(OUT)/W98RUN.EXE: win98/w98run/w98run.c
	@mkdir -p $(OUT)
	$(MINGW) $(MCFLAGS) $< $(MLDFLAGS) -Wl,--subsystem,windows -lkernel32 -luser32 -o $@

# a Windows program at the FM chip's ports: the test of WinFM=1 (win98/tests/winfm)
$(OUT)/WINFM.EXE: win98/tests/winfm/winfm.c
	@mkdir -p $(OUT)
	$(MINGW) $(MCFLAGS) $< $(MLDFLAGS) -Wl,--subsystem,windows -lkernel32 -luser32 -o $@

# the OPL3 emulation: -O3 pays off here (docs/build.md). The switch changes
# opl3.h's structures, so both compilations need it.
OPLFLAGS := -DOPL_FIX_4OP_PITCH=1
$(OUT)/opl3.o: win98/helper/nuked/opl3.c win98/helper/nuked/opl3.h win98/helper/nuked/wf_rom.h Makefile
	@mkdir -p $(OUT)
	$(MINGW) $(MCFLAGS) -O3 $(OPLFLAGS) -c $< -o $@

$(OUT)/W98SBH.EXE: win98/helper/w98sbh.c win98/helper/latency.h win98/helper/waveq.h win98/helper/dsmix.h win98/helper/oplload.h win98/helper/blaster.h win98/helper/sysini.h win98/core/timerfix.c win98/core/timerfix.h $(OUT)/opl3.o win98/helper/nuked/opl3.h win98/include/w98sb.h win98/include/w98sbcfg.h win98/include/version.h
	@mkdir -p $(OUT)
	$(MINGW) $(MCFLAGS) $(OPLFLAGS) -Iwin98/helper -Iwin98/core win98/helper/w98sbh.c win98/core/timerfix.c $(OUT)/opl3.o $(MLDFLAGS) \
	    -Wl,--subsystem,windows -lkernel32 -luser32 -ladvapi32 -lwinmm -lgcc -o $@

# Device Manager's page: a 16-bit DLL (win98/devmgr, docs/build.md "Flags and
# why"). The imports are by ordinal, as seen in Windows 98 SE's KRNL386.EXE and
# COMMCTRL.DLL (docs/design.md section 3).
UOUT   := $(OUT)/devmgr
UCFLAGS := -q -wx -we -bt=windows -bd -ml -zu -s -os -2 -d0 -zastd=c99 -Iwin98/include -Iwin98/devmgr -I$(WATCOM)/h/win
UWENV  := WATCOM=$(WATCOM) PATH=$(WATCOM)/binl64:$$PATH INCLUDE=$(WATCOM)/h/win:$(WATCOM)/h
$(OUT)/W98SBUI.DLL: win98/devmgr/w98sbui.c win98/devmgr/w98sbui.rc win98/devmgr/w98sbui.h win98/include/w98sbcfg.h tools/dos/ownotice.h Makefile
	@mkdir -p $(UOUT)
	$(UWENV) wcc $(UCFLAGS) -fo=$(UOUT)/w98sbui.obj win98/devmgr/w98sbui.c
	$(UWENV) wrc -q -r -bt=windows -Iwin98/devmgr -fo=$(UOUT)/w98sbui.res win98/devmgr/w98sbui.rc
	@{ echo "system windows_dll"; \
	   echo "option quiet, map=$(UOUT)/w98sbui.map, description 'W98SB - the page in Device Manager'"; \
	   echo "name $@"; echo "file $(UOUT)/w98sbui.obj"; \
	   echo "export ENUMPROPPAGES.1"; \
	   echo "import CREATEPROPERTYSHEETPAGE COMMCTRL.160"; \
	   echo "import KREGOPENKEY KERNEL.217"; echo "import KREGCREATEKEY KERNEL.218"; \
	   echo "import KREGCLOSEKEY KERNEL.220"; echo "import KREGQUERYVALUEEX KERNEL.225"; \
	   echo "import KREGSETVALUEEX KERNEL.226"; } > $(UOUT)/w98sbui.lnk
	$(UWENV) wlink @$(UOUT)/w98sbui.lnk
	$(UWENV) wrc -q -bt=windows $(UOUT)/w98sbui.res $@

dos:
	WATCOM=$(WATCOM) ADPCM=$(ADPCM) tools/dos/sbtest/build.sh > /dev/null
	WATCOM=$(WATCOM) tools/dos/fmtest/build.sh > /dev/null
	WATCOM=$(WATCOM) tools/dos/ticktest/build.sh > /dev/null

test:
	@mkdir -p $(OUT)
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/core win98/tests/test_sbcore.c win98/core/sbcore.c $(ADPCM) -o $(OUT)/test_sbcore
	$(OUT)/test_sbcore
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/core win98/tests/test_adpcm.c $(ADPCM) -o $(OUT)/test_adpcm
	$(OUT)/test_adpcm
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/helper win98/tests/test_latency.c -o $(OUT)/test_latency
	$(OUT)/test_latency
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/helper win98/tests/test_waveq.c -o $(OUT)/test_waveq
	$(OUT)/test_waveq
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/core win98/tests/test_direct.c win98/core/direct.c -o $(OUT)/test_direct
	$(OUT)/test_direct
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/helper win98/tests/test_dsmix.c -o $(OUT)/test_dsmix
	$(OUT)/test_dsmix
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/core win98/tests/test_timerfix.c win98/core/timerfix.c -o $(OUT)/test_timerfix
	$(OUT)/test_timerfix
	gcc -O1 -g $(OPLFLAGS) -c win98/helper/nuked/opl3.c -o $(OUT)/test_opl3.o
	gcc -O1 -g -Wall -Wextra $(OPLFLAGS) -Iwin98/include -Iwin98/helper win98/tests/test_oplload.c $(OUT)/test_opl3.o -lm -o $(OUT)/test_oplload
	$(OUT)/test_oplload
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/helper win98/tests/test_blaster.c -o $(OUT)/test_blaster
	$(OUT)/test_blaster
	gcc -O1 -g -Wall -Wextra -Iwin98/include -Iwin98/helper win98/tests/test_sysini.c -o $(OUT)/test_sysini
	$(OUT)/test_sysini
	python3 -I tools/check_version.py

kit: all
	ADPCM=$(ADPCM) sh install/kit.sh

docker:
	tools/docker-build.sh

clean:
	rm -rf $(OUT) build/dos/sbtest build/dos/fmtest build/dos/ticktest build/kit build/w98sb-*.zip

.PHONY: all dos test kit docker clean
