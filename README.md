# Mini VSFS

Mini VSFS is a small C project for creating and modifying a disk image for a simple virtual filesystem. It includes a filesystem image builder and a utility that adds a host file to an existing image.

## Files

- `builder.c` — creates a filesystem image with a superblock, inode and data bitmaps, an inode table, and a root directory.
- `adder.c` — copies a host file into an existing image, allocates an inode and data blocks, and updates filesystem metadata.

## Build

Both programs use the C standard library and can be built with GCC or Clang:

```sh
gcc -O2 -std=c17 -Wall -Wextra builder.c -o mkfs_builder
gcc -O2 -std=c17 -Wall -Wextra adder.c -o fs_adder
```

`adder.c` uses memory allocation, string, and time functions; add `<stdlib.h>`, `<string.h>`, and `<time.h>` if the compiler reports missing declarations.

## Create an image

The builder accepts an output path, image size in KiB, and inode count. Image size must be 180–4096 KiB and divisible by 4. Inode count must be 128–512.

```sh
./mkfs_builder --image filesystem.img --size-kib 1024 --inodes 128
```

The current source also accepts an optional `--seed N` argument.

## Add a file

The adder takes an input image, output image, and host file. It writes the modified filesystem to a separate image:

```sh
./fs_adder --input filesystem.img --output filesystem_with_file.img --file notes.txt
```

The current implementation supports up to 12 direct data blocks for the added file (48 KiB with 4096-byte blocks). Keep the original image as the input when producing an updated copy.

## Notes

This repository contains source files only. No specification, automated tests, or sample image is included, so check the format and image behavior against the project requirements before relying on generated images.
