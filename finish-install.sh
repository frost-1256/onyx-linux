#!/sbin/sh
# Finalise the phosh rootfs installed at /mnt/root (run inside TWRP).
R=/mnt/root
PWHASH='$6$pmos147$OevJIrZ7YEWfDOEZ/cdUwyHwFxGO8mqUhkX8GwSaCDplxdvkkxPJp4F8WLQp1aqGDbOBcmewa1V03BLwcJROD/'
PUBKEY='ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIPfLA/H7UtG28K6RGOI+3qD5MuWFgkQ5GK2ETtIkoB+n onyx-pmos'

[ -d "$R/etc" ] || { echo "! nothing at $R"; exit 1; }

printf '/dev/mmcblk0p19 / ext4 defaults,noatime 0 1\n' > "$R/etc/fstab"

sed -i "s|^root:[^:]*:|root:$PWHASH:|" "$R/etc/shadow"

mkdir -p "$R/root/.ssh"
printf '%s\n' "$PUBKEY" > "$R/root/.ssh/authorized_keys"
chmod 700 "$R/root/.ssh"
chmod 600 "$R/root/.ssh/authorized_keys"

if grep -q '^PermitRootLogin' "$R/etc/ssh/sshd_config" 2>/dev/null; then
	sed -i 's|^PermitRootLogin.*|PermitRootLogin yes|' "$R/etc/ssh/sshd_config"
else
	echo 'PermitRootLogin yes' >> "$R/etc/ssh/sshd_config"
fi

# Wi-Fi / touch firmware and the vendor modules live on the stock vendor partition
mkdir -p /mnt/vendor
if mount -t ext4 -o ro /dev/block/by-name/vendor /mnt/vendor 2>/dev/null; then
	for f in WIFI_RAM_CODE_soc1_0_1a_1.bin soc1_0_ram_wifi_1a_1_hdr.bin \
	         soc1_0_ram_mcu_1a_1_hdr.bin soc1_0_patch_mcu_1a_1_hdr.bin \
	         soc1_0_ram_bt_1a_1_hdr.bin WMT_SOC.cfg goodix_firmware.bin; do
		[ -f "/mnt/vendor/firmware/$f" ] && cp "/mnt/vendor/firmware/$f" "$R/lib/firmware/"
	done
	mkdir -p "$R/lib/modules/4.14.87/vendor"
	cp /mnt/vendor/lib/modules/mt8168_*.ko "$R/lib/modules/4.14.87/vendor/" 2>/dev/null
	umount /mnt/vendor
else
	echo "! vendor partition not mountable - no firmware copied"
fi

if [ -f /tmp/boot5.img ]; then
	dd if=/tmp/boot5.img of=/dev/block/by-name/boot bs=2048 2>/dev/null
	echo "boot image written"
fi

echo "== services enabled:"
ls "$R"/etc/runlevels/default 2>/dev/null | tr '\n' ' '

sync
echo "DONE"
