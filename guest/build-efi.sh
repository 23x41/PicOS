#!/bin/sh
# Builds vendor/efi.img: the small FAT disk from which UEFI firmware starts GRUB, which then
# starts the disc's kernel. Needs grub-efi-amd64-bin, grub-common and mtools.
set -e
here=$(cd "$(dirname "$0")" && pwd)
work=$here/build/efi
image=$here/../vendor/efi.img
mkdir -p "$work"
export SOURCE_DATE_EPOCH=1767225600 TZ=UTC
cat > "$work/grub.cfg" <<'END'
search --no-floppy --file --set=root /bzimage-pc.bin
insmod efi_gop
set gfxpayload=keep
set initrds=/overlay.gz
if [ -f /extras.gz ]; then set initrds="/overlay.gz /extras.gz"; fi
linux /bzimage-pc.bin snd_sb16.isapnp=0
initrd $initrds
boot
END
touch -d @$SOURCE_DATE_EPOCH "$work/grub.cfg"
grub-mkstandalone -O x86_64-efi -o "$work/bootx64.efi" --compress=xz --locales= --fonts= --themes= \
    --modules="search iso9660 fat part_msdos" \
    --install-modules="linux normal search search_fs_file iso9660 fat part_msdos efi_gop boot echo test" \
    "boot/grub/grub.cfg=$work/grub.cfg"
touch -d @$SOURCE_DATE_EPOCH "$work/bootx64.efi"
size=$(( ($(stat -c %s "$work/bootx64.efi") / 1024 + 64) / 32 * 32 + 32 ))
rm -f "$image"
mformat -i "$image" -C -T $((size * 2)) -h 16 -s 32 -N 50494353 -v PICOS ::
mmd -i "$image" ::EFI ::EFI/BOOT
mcopy -m -i "$image" "$work/bootx64.efi" ::EFI/BOOT/BOOTX64.EFI
"$here/sums.sh"
