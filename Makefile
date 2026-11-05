CC ?= gcc
LD ?= ld
BUILD_DIR := build
LIVE_BUILD_DIR := /tmp/carbon-os-live-$(shell id -u)
KERNEL := $(BUILD_DIR)/carbon-kernel.elf
CFLAGS := -m64 -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-pie -fno-pic -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables -fno-unwind-tables -mno-red-zone -mgeneral-regs-only -mcmodel=small
ASFLAGS := -m64 -ffreestanding -fno-pie -fno-pic -mno-red-zone
LDFLAGS := -m elf_x86_64 -T kernel/linker.ld -nostdlib --build-id=none -z max-page-size=0x1000

OBJECTS := $(BUILD_DIR)/boot.o $(BUILD_DIR)/interrupts.o $(BUILD_DIR)/kernel.o $(BUILD_DIR)/desktop.o

.PHONY: all kernel iso desktop-config desktop-iso desktop-clean qemu-desktop qemu-installed clean
all: kernel
kernel: $(KERNEL)

$(BUILD_DIR):
	mkdir -p $@

$(BUILD_DIR)/boot.o: kernel/boot.S | $(BUILD_DIR)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/interrupts.o: kernel/interrupts.S | $(BUILD_DIR)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/kernel.o: kernel/kernel.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/desktop.o: kernel/desktop.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(KERNEL): $(OBJECTS) kernel/linker.ld
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)

iso: $(KERNEL)
	command -v grub-mkrescue >/dev/null
	mkdir -p $(BUILD_DIR)/iso/boot/grub
	cp $(KERNEL) $(BUILD_DIR)/iso/boot/carbon-kernel.elf
	cp boot/grub/grub.cfg $(BUILD_DIR)/iso/boot/grub/grub.cfg
	grub-mkrescue -o $(BUILD_DIR)/carbon-os.iso $(BUILD_DIR)/iso

desktop-config:
	cd distro && lb config \
		--mode debian \
		--architectures amd64 \
		--distribution trixie \
		--archive-areas "main contrib non-free non-free-firmware" \
		--binary-images iso-hybrid \
		--bootloader syslinux \
		--syslinux-theme live-build \
		--linux-flavours amd64 \
		--linux-packages linux-image \
		--initsystem systemd \
		--mirror-bootstrap http://deb.debian.org/debian \
		--mirror-chroot http://deb.debian.org/debian \
		--mirror-binary http://deb.debian.org/debian \
		--mirror-debian-installer http://deb.debian.org/debian \
		--mirror-chroot-security http://security.debian.org/debian-security \
		--mirror-binary-security http://security.debian.org/debian-security \
		--parent-mirror-bootstrap http://deb.debian.org/debian \
		--parent-mirror-chroot http://deb.debian.org/debian \
		--parent-mirror-binary http://deb.debian.org/debian \
		--parent-mirror-debian-installer http://deb.debian.org/debian \
		--parent-mirror-chroot-security http://security.debian.org/debian-security \
		--parent-mirror-binary-security http://security.debian.org/debian-security \
		--security false \
		--volatile false \
		--debian-installer false \
		--bootappend-live "boot=live components username=carbon user-password=carbon"

desktop-iso: desktop-config
	mkdir -p $(LIVE_BUILD_DIR) $(BUILD_DIR)
	mkdir -p $(LIVE_BUILD_DIR)/config
	cp -a distro/config/. $(LIVE_BUILD_DIR)/config/
	sudo -n DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends isolinux syslinux syslinux-common mtools
	cd $(LIVE_BUILD_DIR) && sudo -n lb clean --chroot
	cd $(LIVE_BUILD_DIR) && sudo -n lb clean --stage
	sudo -n rm -rf $(LIVE_BUILD_DIR)/cache/chroot $(LIVE_BUILD_DIR)/.build/chroot_cache.restore $(LIVE_BUILD_DIR)/.build/chroot_cache.save
	cd $(LIVE_BUILD_DIR) && sudo -n lb build
	cp $(LIVE_BUILD_DIR)/live-image-amd64.hybrid.iso $(BUILD_DIR)/carbon-os-desktop.iso

desktop-clean:
	cd $(LIVE_BUILD_DIR) && sudo -n lb clean --purge

qemu-desktop:
	test -f $(BUILD_DIR)/carbon-os-desktop.iso
	test -e $(BUILD_DIR)/carbon-os.qcow2 || qemu-img create -f qcow2 $(BUILD_DIR)/carbon-os.qcow2 32G
	qemu-system-x86_64 -accel tcg -m 4096 -vga std -device usb-tablet -nic user,model=virtio-net-pci -drive file=$(BUILD_DIR)/carbon-os.qcow2,format=qcow2,if=virtio -cdrom $(BUILD_DIR)/carbon-os-desktop.iso -boot menu=on,order=dc

qemu-installed:
	test -f $(BUILD_DIR)/carbon-os.qcow2
	qemu-system-x86_64 -accel tcg -m 4096 -vga std -device usb-tablet -nic user,model=virtio-net-pci -drive file=$(BUILD_DIR)/carbon-os.qcow2,format=qcow2,if=virtio -boot order=c

clean:
	rm -rf $(BUILD_DIR)
