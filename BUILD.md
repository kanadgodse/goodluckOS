# goodluckOS
A modern, performance-optimized operating system for Allwinner A23/A33-based handheld emulator consoles.

## Builidng
The build process for goodluckOS is split into four sections: The Kernel, The Rootfs, The Home Overlay, and The Image.
The fist three steps may be executed in any order, but all must be completed before step 4 (The Image) is run.
When working on a section of the OS a full four-step build may not be efficient. The output of any step can be flashed over an existing sd card or sd card img file, so you don't have to build the entire OS image or flash the entire OS every time you make a change.

### 1. The Kernel
The kernel is configured and compiled using Docker buildx (or Podman). Enter the `kernel` directory and run `build.sh`.

The kernel boot image file (android_boot.img) can be flashed manually to an sd card or sd card image by running:
```
sudo dd if=android_boot.img bs=512 seek=172032 conv=notrunc status=progress of=/dev/sdX
```

### 2. The Rootfs
The rootfs is configured and built using a containerized Buildroot. Enter the `rootfs` director and run `start.sh` to build and enter the buildroot-enabled system.
Once inside, the following commands are available:
- `./scripts/menuconfig.sh`: Opens the Buildroot config application to customize the rootfs.
- `./scripts/busybox-menuconfig.sh`: Opens the Busybox config application to customzie busybox.
- `./scripts/configure.sh`: Parses the contents of `./configs/goodluck_defconfig` for the current buildroot session. This script runs automatically upon entering the container.
- `./scripts/clean.sh`: Removes all build artifacts.
- `./scripts/build.sh`: Builds the rootfs. If succesful, a `rootfs.tar` will be placed in the `output` directory.

A built rootfs can be added to an existing goodluckOS SD card by mounting the `linux` partition, deleting everything within it, and un-tarring `rootfs/out/images/rootfs.tar` into the now-empty partition.

#### Custom Applications
Custom applications are stored in the rootfs directory at `rootfs/package/`. 
Create a directory in here with the name of your package. At minimum this will contain two files:
- your-app.mk
- Config.in

The .mk file contains the build instructions, and Config.in contains the configuration options necesary to register the application with Buildroot.

You may include extra files, such as local development scripts, etc. Take a look at `rootfs/package/puppy` for example. It includes a `build-local.sh` so you can modify, build, and test puppy directly on your local machine right in the same location where it will eventually be built for goodluckOS. Just be sure to add any extra artifacts to .gitignore, or ensure any local build artifacts are stored in the package's `out` directory which is automaticaly gitignored by default.

Be sure to include an entry to your custom package in `rootfs/package/Config.in` so Buildroot can find your package's `Config.in` file.

### 3. The Home Overlay
A custom home directory overlay can be created inside the `home/overlay` directory. This will be laid on top of `/home/player` in the final image inside of partition #2 (HOME).
Games, skeleton folder structures, config files that the user may want to modify, and other media should be placed here.
Run `home/build.sh` to bundle the contents of `home/overlay` into `home/out/home.tar`, which will be used by step 4 when creating final image.

Like the rootfs, the home overlay can also be added to any existing goodluckOS sd card by mounting the HOME partition, and deleting every file within the `player` directory, then untarring `home/out/home.tar` into the now empty `player` directory.

### 4. The Image
The final, flashable image can only be generated after the kernel and rootfs have been created.
Prerequisites:
- The Kernel must have been built and exist in `kernel/out/android_boot.img`
- The rootfs must have been built and exist in `rootfs/output/rootfs.tar`
- A dump of an original GA36-MB sd card must exist at `image/sdcard.img`. Only the first 128mb of the sd card file are necessary. See: [Dumping your Micro SD Card](#dumping-your-microsd-card).

Enter the `image` directory and run `build.sh`.

This image can now be flashed directly onto an SD Card and used in TF slot 1 to boot goodluckOS.

## Gaminja K36 (experimental)
The Gaminja K36 (a "fake R36S" sold with a Batocera-style system) is built as the `gaminja_k36` variant. Only the A33 K36 is supported. Some K36 units have an A23 instead (their script.bin has `machine` other than `parrot`), and the A33 build won't run on those.

> [!IMPORTANT]
> The K36's stock system lives on its stock SD card. The onboard flash only holds an early bootloader: with no card in, the console shows "no TF card" and shuts down. Flashing goodluckOS replaces the system on the card, so keep the stock card, or a full backup of it, to be able to go back.

The K36 boots from its right-hand card slot (with the screen facing you), which the shell labels **TF2**. That is the opposite of the GA36-MB, which boots from TF1. Put the goodluckOS card in TF2. The left-hand slot, TF1, takes the optional second card with games (see "Second card" in the README).

The K36's card layout differs from the GA36-MB's, and from one K36 unit to the next:
- script.bin isn't at a fixed offset (seen at 20439040, 20488192 and 20504576). The Firmware Builder searches the first 32 MiB of the dump for it.
- The stock U-Boot loads `uImage` and `uInitrd` from the `boot` partition of the Allwinner (`softw411`) partition table. That table sits at script.bin's `[card_boot] logical_start` (sector 40960 on the units seen so far). On the units seen so far, `boot` is an 8 MiB FAT at sector 50688, but the Firmware Builder reads its position from each card.
- The stock card supplies every sector before the `boot` partition. That covers boot0, U-Boot, script.bin, the partition table, `boot-res` and `env`.

The kernel build makes `kernel/out/uImage_gaminja_k36` and `kernel/out/uInitrd_gaminja_k36` (an empty ramdisk: the stock `bootm` refuses to boot without one). The image build puts both into a 16384-sector FAT at sector 50688 of `goodluck_base_gaminja_k36.img`.

To make a flashable image by hand from a full dump of the stock card (`stock.img`), for a card whose `boot` partition is at sector 50688:
```
cp goodluck_base_gaminja_k36.img goodluckOS-gaminja.img
dd if=stock.img of=goodluckOS-gaminja.img bs=512 skip=1 seek=1 count=50687 conv=notrunc
```

To swap only the kernel on a card that already has goodluckOS for the K36, mount the 8 MiB FAT at the `boot` partition's sector and replace `uImage`.

The port labelled DC is the USB device port: serial console, MTP, USB networking, and FEL. The port labelled OTG is a USB host port.

### Bringing over DraStic, cores, BIOS and the stock theme
goodluckOS doesn't ship DraStic (Nintendo DS), an N64 emulator or Dreamcast core that runs on this GPU, the stock system's arcade cores (FBNeo-Plus, MAME 2010), BIOS files, or the stock theme's pictures, but the K36's stock card has them all. `tools/k36-import-stock.sh` copies them from your own stock card, or a full image of it, into goodluckOS's HOME. It also adds the K36's systems to the launcher (games on the stock card in TF1, with its folder names and cover art), sets the stock hotkeys in RetroArch (Select with R1/L1 to save/load a state, Start to exit, R2 to fast-forward, L2 to rewind), and downloads two cores the stock system doesn't have (PC Engine, Neo Geo Pocket) from the libretro buildbot:
```
tools/k36-import-stock.sh /path/to/stock.img /media/$USER/HOME
```
The stock card or image is only read. Mount HOME on the PC by putting the goodluckOS card in a card reader, or with the console in MTP mode. Then put the stock card in TF1 and restart the console. Copied files are for your own console: don't share them.

DraStic runs with the helpers from `rootfs/package/drastic-helpers`:
- `drastic_shim.so` is preloaded into DraStic only. With a GLES renderer, DraStic's game screens otherwise show swapped colours and stripes (it uploads XRGB8888 pixels with a junk fourth byte into a texture of unknown format). The shim also enlarges DraStic's menu, which is drawn for an 800x480 screen.
- `drastic-keys` reads the gamepad and presses the keys DraStic's config binds: the left stick moves like the D-pad, and Select with R1, L1, X or R2 saves a state, loads it, opens the menu or fast-forwards (held), as on the stock system and in RetroArch. It makes a virtual keyboard through `/dev/uinput`, which `60-uinput.rules` lets the input group use.
- The button config puts DS X and Y on the buttons labelled X and Y, the touch cursor on the right stick (R3 taps), and screen layouts on L2, R2 and L3.

High-resolution 3D is too heavy for the A33 in most 3D games, so it is off.

### Debugging boot on the K36
The USB serial console (`/dev/ttyACM*`) is provided by goodluckOS's kernel, so it only appears once Linux is running. If the kernel never starts, the DC port shows nothing, and a black screen gives no clue where boot stopped.

For output from earlier in boot, use the hardware UART. script.bin puts the debug UART on `uart0`, pins PB00 (TX) and PB01 (RX), at 115200 baud. The logic level is probably 3.0 V, the I/O rail (`dcdc1_vol = 3000`). boot0 and the stock U-Boot print there. The goodluckOS device tree also makes it the kernel console (`stdout-path`), so the kernel log shows up once the serial driver has loaded. For messages from before that, add `earlycon=uart,mmio32,0x01c28000` to `CONFIG_CMDLINE` in `kernel/Dockerfile`. The UART pads haven't been found on the board yet.

## Dumping your MicroSD Card
To build a complete, flashable goodluckOS image, you must provide the first 128mb of data from the original microSD card that came with the GA36-MB.
A complete 64gb dump of the sd card can be found online, or you can dump just the part we need yourself:
1. Plug your microSD card into your linux computer
2. run `lsblk` and identify the device path of the microSD card.
3. run `sudo dd if=/dev/sdX of=sdcard.img bs=1M count=128 status=progress` where `/dev/sdX` is your microSD card.
4. `sdcard.img` now contains everything you need. Copy that to the `image/` folder.
