# syntax=docker/dockerfile:1
FROM debian:bookworm-slim AS builder

ENV LIBGUESTFS_BACKEND=direct

RUN apt-get update && \
    apt-get install -y --no-install-recommends \
    parted \
    libguestfs-tools \
    qemu-system-x86 \
    linux-image-amd64 \
    dosfstools \
    mtools \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace

ARG VARIANT

RUN truncate -s 1G "goodluck_${VARIANT}.img" && \
    parted -a optimal -s "goodluck_${VARIANT}.img" \
    mklabel msdos \
    mkpart primary ext4 128MiB 512MiB \
    mkpart primary fat32 512MiB 100%

RUN dd if=/dev/zero of="goodluck_${VARIANT}.img" bs=512 skip=1 seek=1 count=262143 conv=notrunc

# The kernel files for this variant: android_boot_<variant>.img (GA36-MB), or
# uImage_<variant> + uInitrd_<variant> (Gaminja K36).
COPY staging/*_${VARIANT}* ./

# GA36-MB: the stock bootloader reads android_boot.img raw from sector 172032.
# Gaminja K36: the stock U-Boot fatloads uImage and uInitrd from the "boot"
# partition of its Allwinner (softw411) partition table: a FAT at sector 50688,
# 16384 sectors long. That table and the bootloader before it stay stock; the
# Firmware Builder takes the stock card up to sector 50688 for this variant.
RUN if [ -f "android_boot_${VARIANT}.img" ]; then \
        dd if="android_boot_${VARIANT}.img" of="goodluck_${VARIANT}.img" bs=512 seek=172032 conv=notrunc; \
    else \
        mkfs.vfat -F 12 -C boot.vfat 8192 && \
        mcopy -i boot.vfat "uImage_${VARIANT}" ::/uImage && \
        mcopy -i boot.vfat "uInitrd_${VARIANT}" ::/uInitrd && \
        dd if=boot.vfat of="goodluck_${VARIANT}.img" bs=512 seek=50688 conv=notrunc; \
    fi

COPY staging/rootfs.tar ./
RUN guestfish -a "goodluck_${VARIANT}.img" <<EOF
run
mkfs-opts ext4 /dev/sda1 label:linux
mount /dev/sda1 /
tar-in rootfs.tar /
umount /
EOF

COPY staging/home.tar ./
RUN guestfish -a "goodluck_${VARIANT}.img" <<EOF
run
mkfs-opts vfat /dev/sda2 label:HOME
mount /dev/sda2 /
tar-in home.tar /
umount /
EOF

# # Inject custom bootlogo
# COPY res/goodluck_bootlogo.bmp ./goodluck_bootlogo.bmp
# RUN guestfish -a goodluck_$VARIANT.img <<EOF
# run
# mount-vfs "offset=37748736" "vfat" /dev/sda /
# upload goodluck_bootlogo.bmp /bootlogo.bmp
# umount /
# EOF

#######
# A23 #
#######
# RUN truncate -s 1G goodluck_a23.img && \
#     parted -a optimal -s goodluck_a23.img \
#     mklabel msdos \
#     mkpart primary ext4 128MiB 512MiB \
#     mkpart primary fat32 512MiB 100%
#
# # COPY sdcard.img ./
# RUN dd if=/dev/zero of=goodluck_a23.img bs=512 skip=1 seek=1 count=262143 conv=notrunc
#
# COPY staging/android_boot_a23.img ./
# RUN dd if=android_boot_a23.img of=goodluck_a23.img bs=512 seek=172032 conv=notrunc
#
# COPY staging/rootfs.tar ./
# RUN guestfish -a goodluck_a23.img <<EOF
# run
# mkfs-opts ext4 /dev/sda1 label:linux
# mount /dev/sda1 /
# tar-in rootfs.tar /
# umount /
# EOF
#
# COPY staging/home.tar ./
# RUN guestfish -a goodluck_a23.img <<EOF
# run
# mkfs-opts vfat /dev/sda2 label:HOME
# mount /dev/sda2 /
# tar-in home.tar /
# umount /
# EOF

# # Inject custom bootlogo
# COPY res/goodluck_bootlogo.bmp ./goodluck_bootlogo.bmp
# RUN guestfish -a goodluck_a23.img <<EOF
# run
# mount-vfs "offset=37748736" "vfat" /dev/sda /
# upload goodluck_bootlogo.bmp /bootlogo.bmp
# umount /
# EOF

FROM scratch AS export
ARG VARIANT
COPY --from=builder "/workspace/goodluck_${VARIANT}.img" "/goodluck_base_${VARIANT}.img"
#COPY --from=builder /workspace/goodluck_a23.img /goodluck_base_a23.img
