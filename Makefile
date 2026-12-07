# Quake 2 (id's source) on maxsdk: the PS2 port.
#
#   make [OUT=<dir>] [FRAMES=n] [ARGS="+map base1"]   $(OUT)/quake2.elf
#   make run             quake2.elf in PCSX2 with the game data in
#                        build/pcsx2-test/baseq2 (Q2DATA: the retail
#                        baseq2 directory, copied there once)
#
# The engine (client, server, qcommon) is linked with the game (game/) and
# the GL refresh (ref_gl/) built natively: each of these two is linked into
# one object whose symbols are local except GetGameAPI / GetRefAPI, renamed
# game_GetGameAPI / ref_GetRefAPI (their copies of q_shared.c, Com_Printf
# and Sys_Error do not clash). The refresh draws through libs/libgl
# (ps2/qgl_ps2.c, ps2/glimp_ps2.c). Sound is id's mixer on maxsdk's
# mx/snd.h stream (ps2/snddma_ps2.c); CD audio is id's null driver, the
# network the loopback and UDP by BSD sockets (ps2/net_ps2.c).

HERE     := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
PS2MAX   ?= $(abspath $(HERE)/../..)
MAXSDK   ?= $(PS2MAX)/libs/maxsdk
MXGL     ?= $(PS2MAX)/libs/libgl
OUT      ?= $(PS2MAX)/build/games/quake2
all: $(OUT)/quake2.elf
include $(MXGL)/mk/mxgl.mk
# an MXOS program: in VM (ld/maxsdk-vm.ld), started by the kernel (apps/mxos)
include $(MAXSDK)/mk/maxsdk.mk
# in VM: Quake 2 in VM, libgl in core
MX_FAST_OBJS = $(MXGL_OBJS)

PICOLIBC ?= $(PS2MAX)/build/libs/picolibc/install
LIBC_LIBS = $(MAXSDK_OUT)/libc/glue.c.o $(MAXSDK_OUT)/libmxc.a $(PICOLIBC)/lib/libc.a \
            $(MX_LIB) $(MAXSDK_OUT)/librt.a

P        := $(HERE)/ps2
# 1997 C (gnu89: implicit declarations, common symbols); unsuffixed
# literals and the math.h functions are float (ps2/ps2_math.h): the FPU
# has no doubles
Q2CFLAGS  = $(filter-out -fno-common -ffreestanding -Wall -Wextra -Wno-unused-parameter -std=gnu11,$(CFLAGS)) \
            -std=gnu89 -w -Wno-error=incompatible-pointer-types -Wno-error=int-conversion -Wno-error=implicit-int -Wno-error=return-type -MMD -fcommon -fno-strict-aliasing -ffast-math -fapprox-func \
            -cl-single-precision-constant -nostdlibinc -isystem $(PICOLIBC)/include \
            $(MX_NET_CFLAGS) -D__PS2__ -DGL_GLEXT_PROTOTYPES -Dstricmp=strcasecmp -I$(P) -I$(OUT)/ps2 -I$(MXGL_INC) $(MXGL_DEFS) \
            -include $(P)/ps2_stdio.h -include $(P)/ps2_math.h

ENGINE   := client/cl_cin client/cl_ents client/cl_fx client/cl_input client/cl_inv \
            client/cl_main client/cl_newfx client/cl_parse client/cl_pred client/cl_tent client/cl_scrn \
            client/cl_view client/console client/keys client/menu client/snd_dma \
            client/snd_mem client/snd_mix client/qmenu game/m_flash \
            qcommon/cmd qcommon/cmodel qcommon/common qcommon/crc qcommon/cvar qcommon/files \
            qcommon/md4 qcommon/net_chan qcommon/pmove \
            server/sv_ccmds server/sv_ents server/sv_game server/sv_init server/sv_main \
            server/sv_send server/sv_user server/sv_world \
            game/q_shared null/cd_null ps2/snddma_ps2 \
            ps2/sys_ps2 ps2/vid_ps2 ps2/net_ps2 ps2/ps2_file
GAME     := $(basename $(notdir $(wildcard $(HERE)/game/*.c)))
REF      := $(addprefix ref_gl/,gl_draw gl_image gl_light gl_mesh gl_model gl_rmain gl_rmisc \
            gl_rsurf gl_warp) game/q_shared ps2/qgl_ps2 ps2/glimp_ps2

ENGINE_OBJS := $(patsubst %,$(OUT)/engine/%.o,$(ENGINE))
# the SPU2's sound (ps2/snddma_ps2.c) is new code: C11 (loop variables, _Static_assert)
$(OUT)/engine/ps2/snddma_ps2.o: Q2CFLAGS += -std=gnu11

$(OUT)/engine/%.o: $(HERE)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(Q2CFLAGS) -c $< -o $@
$(OUT)/game/%.o: $(HERE)/game/%.c
	@mkdir -p $(dir $@)
	$(CC) $(Q2CFLAGS) -fno-common -c $< -o $@
$(OUT)/ref/%.o: $(HERE)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(Q2CFLAGS) -fno-common -c $< -o $@

# $(call module,out,objs,entry,prefix): one object, its symbols local but
# entry, renamed prefix_entry (built -fno-common: a common symbol made
# local is not given room)
define module
$(1): $(2)
	$(LLVM)/ld.lld -m elf32ltsmipn32 -r -o $$@.r $$^
	$(LLVM)/llvm-objcopy --keep-global-symbol=$(3) $$@.r $$@.l
	$(LLVM)/llvm-objcopy --redefine-sym=$(3)=$(4)_$(3) $$@.l $$@
	rm -f $$@.r $$@.l
endef
$(eval $(call module,$(OUT)/game.o,$(patsubst %,$(OUT)/game/%.o,$(GAME)),GetGameAPI,game))
$(eval $(call module,$(OUT)/ref.o,$(patsubst %,$(OUT)/ref/%.o,$(REF)),GetRefAPI,ref))
MODULES  := $(OUT)/game.o $(OUT)/ref.o

# FRAMES: end after that many frames with a picture (host:quake2.tga);
# VMHIST=1: a timedemo's TLB refills by page in host:quake2.hist (maxsdk's tools/vmhist.py);
# SHOT=n: with a timedemo, its frame n's picture (host:quake2.tga), then the
# end: the same picture in every run (a timedemo plays a frame of the demo
# a frame), to compare two builds;
# ARGS: more of the command line. In $(OUT)/ps2/runcfg.h, rewritten only
# when they change.
RUNCFG := $(OUT)/ps2/runcfg.h
$(shell mkdir -p $(OUT)/ps2; printf '#define PS2_FRAMES %s\n#define PS2_ARGS "%s"\n#define PS2_PROF %s\n#define PS2_VMHIST %s\n#define PS2_SHOT %s\n' \
  '$(or $(FRAMES),0)' '$(ARGS)' '$(or $(PROF),0)' '$(or $(VMHIST),0)' '$(or $(SHOT),0)' > $(RUNCFG).new; \
  cmp -s $(RUNCFG).new $(RUNCFG) || mv $(RUNCFG).new $(RUNCFG); rm -f $(RUNCFG).new)

$(OUT)/quake2.elf: $(ENGINE_OBJS) $(MODULES) $(MXGL_OBJS) $(HLSL_OBJS) $(MX_LIB) $(MX_CRT0) $(MX_LD) $(LIBC_LIBS)
	$(call link,$@,--defsym=__mx_stack_size=0x100000 $(MX_CRT0) $(ENGINE_OBJS) $(MODULES) $(MXGL_OBJS) $(HLSL_OBJS) $(LIBC_LIBS))

# The store's package (ps2max32/store docs/index-format.md, "The package"):
# quake2/ with the program, CONVERT.ELF (its setup=: the sounds made for the
# SPU2 at the first start) and its game.ini (ps2/game.ini: where its data
# is), no game data. The CI releases it on a tag v*
package: $(OUT)/quake2-ps2max.zip
$(OUT)/quake2-ps2max.zip: $(OUT)/quake2.elf $(OUT)/CONVERT.ELF $(HERE)/ps2/game.ini
	rm -rf $(OUT)/pkg && mkdir -p $(OUT)/pkg/quake2
	$(LLVM)/llvm-strip -o $(OUT)/pkg/quake2/quake2.elf $<
	cp $(OUT)/CONVERT.ELF $(HERE)/ps2/game.ini $(OUT)/pkg/quake2/
	cd $(OUT)/pkg && python3 -c 'import sys, os, zipfile; z = zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED); [z.write(os.path.join(d, f)) for d, _, fs in sorted(os.walk(sys.argv[2])) for f in sorted(fs)]; z.close()' $@ quake2

# ---- running --------------------------------------------------------------------
Q2DATA   ?= /mnt/truenas_data_exthdd/spellen/PC/Quake II/baseq2
RUNDIR   := $(PS2MAX)/build/pcsx2-test
run: $(OUT)/quake2.elf
	@mkdir -p $(RUNDIR)/baseq2
	@for f in pak0 pak1 pak2; do [ -f $(RUNDIR)/baseq2/$$f.pak ] || \
	  cp -v "$(Q2DATA)/$$f.pak" $(RUNDIR)/baseq2/; done
	cp $(OUT)/quake2.elf $(RUNDIR)/quake2.elf && echo "host:quake2.elf" > $(RUNDIR)/mxload.txt
	PCSX2_EE=interp $(PCSX2_RUN) $(MX_LOADER) $(or $(TIMEOUT),1800)

# The sounds made for the SPU2 and the images as paletted textures by
# tools/ps2conv on the PC (C: the same code CONVERT.ELF runs on the PS2):
# $(RUNDIR)/baseq2/ps2snd.bin and ps2tex.bin beside the paks, where the game
# finds them (ps2/snddma_ps2.c, ref_gl/gl_image.c). Without them the game
# mixes and loads its images as before.
PS2CONV := $(PS2MAX)/build/games/quake2/ps2conv/ps2conv
$(PS2CONV): $(wildcard $(HERE)/tools/ps2conv/*.[ch])
	$(MAKE) -C $(HERE)/tools/ps2conv OUT=$(dir $(PS2CONV))
pak: $(RUNDIR)/baseq2/ps2snd.bin $(RUNDIR)/baseq2/ps2tex.bin
$(RUNDIR)/baseq2/ps2snd.bin: $(PS2CONV)
	@mkdir -p $(RUNDIR)/baseq2
	@for f in pak0 pak1 pak2; do [ -f $(RUNDIR)/baseq2/$$f.pak ] || \
	  cp -v "$(Q2DATA)/$$f.pak" $(RUNDIR)/baseq2/; done
	$(PS2CONV) snd $@ $(RUNDIR)/baseq2
$(RUNDIR)/baseq2/ps2tex.bin: $(PS2CONV)
	@mkdir -p $(RUNDIR)/baseq2
	@for f in pak0 pak1 pak2; do [ -f $(RUNDIR)/baseq2/$$f.pak ] || \
	  cp -v "$(Q2DATA)/$$f.pak" $(RUNDIR)/baseq2/; done
	$(PS2CONV) tex $@ $(RUNDIR)/baseq2

# CONVERT.ELF: the same converter on the PS2, without a screen, the game's
# setup= (game.ini): the user's data made there after its download or when
# Play finds it not made; MXSHELL shows its progress (its downloader's port: the
# message is in its src/dl.h, the only thing of the shell this uses)
MXSHELL ?= $(PS2MAX)/apps/mxshell
# Its version, in the stamp it writes: a hash of the sources that decide
# what it makes (not ps2.c and io.c: its progress and its files), so that any
# change to them makes the data again at the game's next start
CONV_MADE := $(addprefix $(HERE)/tools/ps2conv/,conv.h pak.c snd.c tex.c quant.c)
CONV_HASH := $(OUT)/ps2conv/hash.c
$(CONV_HASH): FORCE
	@mkdir -p $(dir $@)
	@line="const char cv_hash[] = \"$$(cat $(CONV_MADE) | sha256sum | cut -c1-16)\";"; \
	  [ "$$(cat $@ 2>/dev/null)" = "$$line" ] || echo "$$line" > $@
FORCE:
CONV_SRCS := $(addprefix $(HERE)/tools/ps2conv/,ps2.c io.c pak.c snd.c tex.c)
CONV_OBJS := $(patsubst %.c,$(OUT)/convert/%.o,$(notdir $(CONV_SRCS))) $(OUT)/convert/hash.o
CONV_CFLAGS = $(filter-out -ffreestanding,$(CFLAGS)) -MMD -nostdlibinc -isystem $(PICOLIBC)/include \
              -DCV_PS2 -DCV_TEX -DCV_BASE=\"baseq2\" -I$(HERE)/tools/ps2conv -I$(MXSHELL)/src -Wno-unused-parameter
$(OUT)/convert/%.o: $(HERE)/tools/ps2conv/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CONV_CFLAGS) -c $< -o $@
$(OUT)/convert/hash.o: $(CONV_HASH)
	@mkdir -p $(dir $@)
	$(CC) $(CONV_CFLAGS) -c $< -o $@
convert: $(OUT)/CONVERT.ELF
$(OUT)/CONVERT.ELF: $(CONV_OBJS) $(MX_LIB) $(MX_CRT0) $(MX_LD) $(LIBC_LIBS)
	$(call link,$(OUT)/convert/convert.elf,$(MX_CRT0) $(CONV_OBJS) $(LIBC_LIBS))
	$(LLVM)/llvm-strip -o $@ $(OUT)/convert/convert.elf

clean:
	rm -rf $(OUT)

.PHONY: all run clean pak convert FORCE

-include $(shell find $(OUT) -name '*.d' 2>/dev/null)
