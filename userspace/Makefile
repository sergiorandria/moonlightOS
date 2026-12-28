# Userspace build: freestanding RISC-V ELFs (no libc, no host headers).
# Same toolchain discipline as kernel/Makefile: clang resource dir only.
# NOTE: plain `=` (not `?=`) - make's built-in CC=cc would otherwise win.
CC = clang
CLANG_INC := $(shell $(CC) --print-resource-dir)/include
CFLAGS_U = --target=riscv64-unknown-elf -march=rv64imac -mabi=lp64 \
           -O2 -ffreestanding -nostdlib -fno-builtin -mcmodel=medany -mno-relax \
           -Wall -Wextra -I lib -I$(CLANG_INC) \
           -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast
LDFLAGS_U = --target=riscv64-unknown-elf -fuse-ld=lld -nostdlib -T user.ld

LIB = lib/moonlight.c

# Moonlight C library (Linux-compatible): freestanding rv64 objects +
# standalone demo ELF. Same discipline as drivers; the frozen v1 userspace
# ABI headers (userspace/abi) supply the syscall numbers (linux_abi.h,
# single source of truth) and cap/CHERI types.
LIBC_INC = libc/include
LIBC_KINC = abi
CFLAGS_LIBC = --target=riscv64-unknown-elf -march=rv64imac -mabi=lp64 \
            -O2 -ffreestanding -nostdlib -fno-builtin -mcmodel=medany -mno-relax \
            -Wall -Wextra -I $(LIBC_INC) -I $(LIBC_KINC) -I$(CLANG_INC) \
            -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast
LIBC_SRCS = $(shell cat libc/SRCS)
LIBC_OBJS = $(patsubst src/%.c,build/src/%.o,$(filter %.c,$(LIBC_SRCS))) \
            $(patsubst src/%.S,build/src/%.o,$(filter %.S,$(LIBC_SRCS)))

DRIVERS = drivers/block.c drivers/virtio_net.c drivers/vga.c \
          drivers/uart.c drivers/timer.c \
          drivers/rtc.c drivers/power.c drivers/gpio.c \
          drivers/virtio_scsi.c drivers/virtio_gpu.c drivers/virtio_sound.c \
          drivers/virtio_9p.c drivers/usb_xhci.c drivers/virtio_balloon.c \
          drivers/virtio_vsock.c drivers/virtio_fs.c drivers/virtio_console.c
DRV_OBJ = build/drivers/block.o build/drivers/virtio_net.o build/drivers/vga.o \
          build/drivers/uart.o build/drivers/timer.o \
          build/drivers/rtc.o build/drivers/power.o build/drivers/gpio.o \
          build/drivers/virtio_scsi.o build/drivers/virtio_gpu.o \
          build/drivers/virtio_sound.o build/drivers/virtio_9p.o \
          build/drivers/usb_xhci.o build/drivers/virtio_balloon.o \
          build/drivers/virtio_vsock.o build/drivers/virtio_fs.o \
          build/drivers/virtio_console.o
# Drivers are freestanding compartments: same discipline as ELFs, plus the
# kernel headers they validate caps against. -Werror: a driver warning is a
# production defect (an OOB or sign bug here escapes the compartment).
CFLAGS_DRV = --target=riscv64-unknown-elf -march=rv64imac -mabi=lp64 \
            -O2 -ffreestanding -nostdlib -fno-builtin -mcmodel=medany -mno-relax \
            -Wall -Wextra -Werror -I lib -I libc/include -I abi -I$(CLANG_INC) \
            -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast

# v2 initrd server (Stage 3): freestanding rv64 ELF on the V2 UABI, linked
# at the frame-window base via v2_user.ld. No libc, no v1 moonlight.h.
# -I include is part of the shared flags: every v2 compartment includes the
# UABI/topology headers as "services/<name>.h", shipped or staged alike.
CFLAGS_V2 = --target=riscv64-unknown-elf -march=rv64imac -mabi=lp64 \
            -O2 -ffreestanding -nostdlib -fno-builtin -mcmodel=medany -mno-relax \
            -Wall -Wextra -Werror -I include -I$(CLANG_INC) \
            -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast \
            -MMD -MP
LDFLAGS_V2 = --target=riscv64-unknown-elf -fuse-ld=lld -nostdlib -T v2_user.ld

all: build/hello.elf build/moonsh.elf build/linux_demo.elf build/ls.elf build/cat.elf build/echo.elf build/mem_server.elf build/console.elf build/tty.elf build/net.elf build/vault.elf build/cryptblk.elf build/gui.elf build/linuxdemo.elf build/native.elf build/calc.elf build/mines.elf build/editor.elf build/charmap.elf build/solitaire.elf build/paint.elf build/files.elf build/browser.elf drivers libc

# Linux ABI demo: a program written against Linux syscall numbers only
# (initrd index 5, spawned by the shell's `linux` builtin with
# V2_INV_LINUX_SPAWN). Its own start.S because the entry exits through
# Linux exit(2), not a MoonlightOS park.
build/linuxdemo.elf: linuxdemo/main.c $(wildcard linuxdemo/main_*.h) linuxdemo/start.S v2_user.ld \
                     include/services/linux_uapi.h
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -o $@ linuxdemo/main.c linuxdemo/start.S
	ls -lh $@

# An UNMODIFIED Linux program (initrd index 11, `linux 11`). Built by a
# Linux cross toolchain, not by this Makefile's flags: nothing here knows
# the kernel. -static-pie because the image is loaded above the 2 GiB
# boundary a medlow rv64 binary can address (kernel/elf.h, linux_abi.h).
#
# zig is optional: a machine without it still builds the OS, and mkinitrd
# keeps index 11 as an empty (rejected) slot, so `linux 11` fails cleanly
# instead of booting the wrong image.
ZIG ?= $(shell command -v zig 2>/dev/null)
build/native.elf: native/hello.c
	@mkdir -p build
	@if [ -z "$(ZIG)" ]; then \
		echo "  (skipping native.elf: zig not installed)"; \
	else \
		$(ZIG) cc -target riscv64-linux-musl -static-pie -O2 -fPIE -s -o $@ $< && ls -lh $@; \
	fi

# ---- Standalone apps -----------------------------------------------------
# One ELF per application, spawned on demand by the display server into an
# app compartment (kernel T_APP_FIRST..T_APP_LAST). An app links only the
# client side: apps/lib/app.h speaks the display RPCs and owns no hardware.
# The shared headers are prerequisites because a geometry or font change in
# gui/ must rebuild every app that paints with it.
APP_HDRS := $(wildcard ../apps/lib/*.h) gui/display.h gui/chrome.h $(wildcard gui/chrome_*.h) gui/text.h \
            gui/font_ui.h gui/menu.h $(wildcard gui/menu_*.h) gui/calc.h $(wildcard gui/calc_*.h) gui/mines.h gui/charmap.h gui/editor.h gui/solitaire.h $(wildcard gui/sol_*.h) gui/paint.h \
            gui/explorer.h $(wildcard gui/explorer_*.h) gui/browser.h $(wildcard gui/browser_*.h) gui/browser_tunnel.h gui/icons.h gui/input.h \
            crypt/aead.h crypt/crypt_util.h ../kernel/qube.h \
            include/services/v2_uabi.h include/services/ipc_protocol.h

build/calc.elf: ../apps/calc/main.c $(wildcard ../apps/calc/*.h) ../apps/start.S v2_user.ld $(APP_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I . $(LDFLAGS_V2) -Wl,--no-undefined -o $@ \
	    ../apps/calc/main.c ../apps/start.S
	ls -lh $@

build/mines.elf: ../apps/mines/main.c $(wildcard ../apps/mines/*.h) ../apps/start.S v2_user.ld $(APP_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I . $(LDFLAGS_V2) -Wl,--no-undefined -o $@ \
	    ../apps/mines/main.c ../apps/start.S
	ls -lh $@

build/editor.elf: ../apps/editor/main.c $(wildcard ../apps/editor/*.h) ../apps/start.S v2_user.ld $(APP_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I . $(LDFLAGS_V2) -Wl,--no-undefined -o $@ \
	    ../apps/editor/main.c ../apps/start.S
	ls -lh $@

build/charmap.elf: ../apps/charmap/main.c $(wildcard ../apps/charmap/*.h) ../apps/start.S v2_user.ld $(APP_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I . $(LDFLAGS_V2) -Wl,--no-undefined -o $@ \
	    ../apps/charmap/main.c ../apps/start.S
	ls -lh $@

build/solitaire.elf: ../apps/solitaire/main.c $(wildcard ../apps/solitaire/*.h) ../apps/start.S v2_user.ld $(APP_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I . $(LDFLAGS_V2) -Wl,--no-undefined -o $@ \
	    ../apps/solitaire/main.c ../apps/start.S
	ls -lh $@

build/paint.elf: ../apps/paint/main.c $(wildcard ../apps/paint/*.h) ../apps/start.S v2_user.ld $(APP_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I . $(LDFLAGS_V2) -Wl,--no-undefined -o $@ \
	    ../apps/paint/main.c ../apps/start.S
	ls -lh $@

# File System + Trash are one app with two windows: the delete bits are
# shared state, so a second compartment would need a service to share them.
build/files.elf: ../apps/files/main.c $(wildcard ../apps/files/*.h) ../apps/start.S v2_user.ld $(APP_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I . $(LDFLAGS_V2) -Wl,--no-undefined -o $@ \
	    ../apps/files/main.c ../apps/start.S
	ls -lh $@

# The Browser owns the window and the tunnel round trip, so a slow host fetch
# blocks a compartment instead of the display server.
build/browser.elf: ../apps/browser/main.c $(wildcard ../apps/browser/*.h) ../apps/start.S v2_user.ld $(APP_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I . $(LDFLAGS_V2) -Wl,--no-undefined -o $@ \
	    ../apps/browser/main.c ../apps/start.S
	ls -lh $@

build/mem_server.elf: mem_server/v2_main.c lib/v2_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ mem_server/v2_main.c lib/v2_start.S
	ls -lh $@

build/qrexec.elf: qrexec_server/v2_main.c $(wildcard qrexec_server/v2_main_*.h) qrexec_server/qrexec_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ qrexec_server/v2_main.c qrexec_server/qrexec_start.S
	ls -lh $@

build/adminvm.elf: adminvm/v2_main.c $(wildcard adminvm/v2_main_*.h) adminvm/adminvm_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ adminvm/v2_main.c adminvm/adminvm_start.S
	ls -lh $@

build/firewall.elf: firewall/v2_main.c $(wildcard firewall/v2_main_*.h) firewall/firewall_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ firewall/v2_main.c firewall/firewall_start.S
	ls -lh $@

# v2_main.c is a unity build (includes stack.c/sock.c/arp_cache.c/dns.c/
# dhcp.c), so name those translation units and their headers as deps or a
# stack fix silently links the previous ELF.
build/net.elf: net/v2_main.c $(wildcard net/v2_main_*.h) $(wildcard net/sock_*.h) $(wildcard net/stack_*.h) net/net_start.S v2_user.ld net/stack.c net/sock.c \
               net/arp_cache.c $(wildcard net/arp_cache_*.h) net/dns.c $(wildcard net/dns_*.h) net/dhcp.c $(wildcard net/dhcp_*.h) net/arp.h net/arp_cache.h \
               net/cksum.h net/dhcp.h net/dns.h net/eth.h net/icmp.h net/ip.h \
               net/ipv6.h net/sock.h net/stack.h $(wildcard net/tcp_*.h) net/tcp.h net/udp.h \
               ../kernel/qube.h
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ net/v2_main.c net/net_start.S
	ls -lh $@

build/vault.elf: vault/v2_main.c $(wildcard vault/v2_main_*.h) vault/vault_start.S v2_user.ld vault/rng_mix.h vault/rng_scan.h crypt/kdf_production.h $(wildcard crypt/kdf_*.h) crypt/aead.h crypt/sha256.h crypt/crypt_util.h cryptblk/slot.h cryptblk/layout.h
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ vault/v2_main.c vault/vault_start.S
	ls -lh $@

build/cryptblk.elf: cryptblk/v2_main.c $(wildcard cryptblk/v2_main_*.h) cryptblk/cryptblk_start.S v2_user.ld cryptblk/layout.h cryptblk/slot.h crypt/aead.h crypt/kdf_production.h $(wildcard crypt/kdf_*.h) crypt/sha256.h crypt/crypt_util.h
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ cryptblk/v2_main.c cryptblk/cryptblk_start.S
	ls -lh $@

# The shell is the one ELF that lives against the kernel's 32-page user window
# (v2_elf_plan: npages > V2_VPN_SLOTS - vpn_start is a hard reject, so an
# oversized image does not boot at all - spawn prints "ELF overflow"). It is a
# whole busybox of builtins, so it is compiled for SIZE instead of speed: -Os
# keeps .text+.rodata well inside the window (the -O2 build ran out of pages
# once net/disk applets landed). Every other compartment keeps -O2.
# Header prerequisites are listed as globs: clang's -MMD in a single
# compile+link invocation records only the LAST input's depfile (it named
# v2_start.S alone), so a header edit left the old shell binary in place and
# the boot silently ran stale code. Globs are cheap and cannot go stale.
# sh/applets/*.h is where the builtins live (shell_pkg.h, shell_file.h): without
# it, editing an applet left the old moonsh.elf in place and the booted shell
# silently predated the change (found when `pkg` ran a stale binary).
SHELL_HDRS := $(wildcard sh/*.h) $(wildcard sh/applets/*.h) $(wildcard lib/*.h) \
              $(wildcard include/services/*.h)

build/moonsh.elf: sh/shell_tty.c sh/shell_power.c sh/shell_invoke.c lib/ipc_helpers.c $(wildcard lib/ipc_helpers_*.h) $(LIB) $(wildcard lib/moonlight_*.h) lib/v2_start.S v2_user.ld $(SHELL_HDRS)
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -Os $(LDFLAGS_V2) -Wl,--no-undefined -o $@ sh/shell_tty.c sh/shell_power.c sh/shell_invoke.c lib/ipc_helpers.c $(LIB) lib/v2_start.S
	ls -lh $@

build/console.elf: console/main.c console/console.c console/console.h $(wildcard console/console_*.h) lib/ipc_helpers.c $(wildcard lib/ipc_helpers_*.h) $(LIB) $(wildcard lib/moonlight_*.h) lib/v2_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ console/main.c console/console.c lib/ipc_helpers.c $(LIB) lib/v2_start.S
	ls -lh $@

build/tty.elf: tty/main.c tty/tty.c tty/tty.h $(wildcard tty/tty_*.h) lib/ipc_helpers.c $(wildcard lib/ipc_helpers_*.h) $(LIB) $(wildcard lib/moonlight_*.h) lib/v2_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ tty/main.c tty/tty.c lib/ipc_helpers.c $(LIB) lib/v2_start.S
	ls -lh $@

build/gui.elf: gui/gui_hw.c $(wildcard gui/gui_hw_*.h) gui/compositor.c $(wildcard gui/comp_*.h) gui/virtio_input.c $(wildcard gui/virtio_input_*.h) gui/gui_start.S lib/ipc_helpers.c $(wildcard lib/ipc_helpers_*.h) lib/moonlight.c $(wildcard lib/moonlight_*.h) v2_user.ld gui/rect.h gui/pci.h gui/virtio_input.h gui/input.h gui/surf.h gui/wm.h gui/compositor.h gui/chrome.h $(wildcard gui/chrome_*.h) gui/display.h gui/menu.h $(wildcard gui/menu_*.h) gui/cursor.h gui/icons.h gui/calc.h $(wildcard gui/calc_*.h) gui/mines.h gui/editor.h gui/solitaire.h $(wildcard gui/sol_*.h) gui/charmap.h gui/paint.h gui/explorer.h $(wildcard gui/explorer_*.h) gui/browser.h $(wildcard gui/browser_*.h) gui/moon_wall.h crypt/aead.h ../kernel/qube.h
	@mkdir -p build
	$(CC) $(CFLAGS_V2) -I gui $(LDFLAGS_V2) -Wl,--no-undefined -o $@ gui/gui_hw.c gui/compositor.c gui/virtio_input.c gui/gui_start.S lib/ipc_helpers.c lib/moonlight.c
	ls -lh $@

build/hello.elf: example/hello_main.c $(LIB) $(wildcard lib/moonlight_*.h) lib/v2_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ example/hello_main.c $(LIB) lib/v2_start.S
	ls -lh $@

build/ls.elf: example/ls_main.c $(LIB) $(wildcard lib/moonlight_*.h) lib/v2_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ example/ls_main.c $(LIB) lib/v2_start.S
	ls -lh $@

build/cat.elf: example/cat_main.c $(LIB) $(wildcard lib/moonlight_*.h) lib/v2_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ example/cat_main.c $(LIB) lib/v2_start.S
	ls -lh $@

build/echo.elf: example/echo_main.c $(LIB) $(wildcard lib/moonlight_*.h) lib/v2_start.S v2_user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_V2) $(LDFLAGS_V2) -Wl,--no-undefined -o $@ example/echo_main.c $(LIB) lib/v2_start.S
	ls -lh $@

# Driver compile gate: every driver must build freestanding rv64 warning-free.
# (Linking happens at compartment load; here we prove target-compilability,
# including the __riscv transport paths host tests never execute.)
drivers: $(DRV_OBJ)

build/drivers/%.o: drivers/%.c drivers/virtio_mmio.h drivers/stub_mmio.h $(wildcard drivers/block_*.h) $(wildcard drivers/virtio_net_*.h) $(wildcard drivers/uart_*.h) $(wildcard drivers/rtc_*.h) $(wildcard drivers/timer_*.h) $(wildcard drivers/vga_*.h)
	@mkdir -p build/drivers
	$(CC) $(CFLAGS_DRV) -c $< -o $@
	ls -lh $@

# libc objects (freestanding rv64) + standalone Linux demo ELF (_start).
libc: $(LIBC_OBJS)

build/src/%.o: libc/src/%.c
	@mkdir -p build/src
	$(CC) $(CFLAGS_LIBC) -MMD -MP -c $< -o $@

build/src/%.o: libc/src/%.S
	@mkdir -p build/src
	$(CC) $(CFLAGS_LIBC) -c $< -o $@

build/linux_demo.elf: example/linux_demo.c $(wildcard example/linux_demo_*.h) $(LIBC_OBJS) libc/start.S user.ld
	@mkdir -p build
	$(CC) $(CFLAGS_LIBC) $(LDFLAGS_U) -Wl,-e,_start -o $@ example/linux_demo.c $(LIBC_OBJS) libc/start.S
	ls -lh $@

# Native x86_64 Linux target for the same Linux-ABI libc/apps.  This keeps
# the rv64 Moonlight Linux ABI and translates it in host_x86_64.c, so the
# demo runs directly on an x86_64 host without QEMU.
HOST_CC ?= clang
HOST_CFLAGS = --target=x86_64-linux-gnu -O2 -ffreestanding -nostdlib \
              -fno-builtin -fno-stack-protector -fno-pie -mno-red-zone \
              -Wall -Wextra -I libc/include -I abi -I$(CLANG_INC) \
              -DMOONLIGHT_HOST_X86_64 \
              -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast
HOST_LDFLAGS = --target=x86_64-linux-gnu -fuse-ld=lld -nostdlib -static \
               -Wl,-e,_start
HOST_LIBC_SRCS = $(LIBC_SRCS) src/host_x86_64.c
HOST_LIBC_OBJS = $(patsubst src/%.c,build-host/src/%.o,$(filter %.c,$(HOST_LIBC_SRCS))) \
                 $(patsubst src/%.S,build-host/src/%.o,$(filter %.S,$(HOST_LIBC_SRCS)))

host-x86_64: build/linux_demo-x86_64.elf

build-host/src/%.o: libc/src/%.c
	@mkdir -p build-host/src
	$(HOST_CC) $(HOST_CFLAGS) -MMD -MP -c $< -o $@

build-host/src/%.o: libc/src/%.S
	@mkdir -p build-host/src
	$(HOST_CC) $(HOST_CFLAGS) -c $< -o $@

build/linux_demo-x86_64.elf: example/linux_demo.c $(wildcard example/linux_demo_*.h) $(HOST_LIBC_OBJS) libc/start.S
	@mkdir -p build
	$(HOST_CC) $(HOST_CFLAGS) $(HOST_LDFLAGS) -Wl,--no-undefined \
	    -o $@ example/linux_demo.c $(HOST_LIBC_OBJS) libc/start.S
	ls -lh $@

# Userspace protocol stubs (not spawned; no extra tids).
stubs: build/net/stack.o build/net/sock.o

build/net/%.o: net/%.c
	@mkdir -p build/net
	$(CC) $(CFLAGS_DRV) -I net -c $< -o $@

clean:
	rm -rf build build-host

# Header dependency tracking for every v2 ELF (CFLAGS_V2 carries -MMD -MP, so
# each link also writes build/<name>.d listing every header it read). Without
# this, editing a shell/service header left the OLD binary in place: the rule
# only listed .c files, so `make` said "up to date" while the image on disk no
# longer matched the source - the booted shell silently predated the change.
-include $(wildcard build/*.d) $(wildcard build/src/*.d) $(wildcard build-host/src/*.d)

.PHONY: all clean drivers libc stubs host-x86_64
