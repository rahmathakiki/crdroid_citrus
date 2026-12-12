# crdroid_citrus

Kernel crdroid untuk citrus, diimpor dari
https://github.com/crdroidandroid/android_kernel_xiaomi_chime (branch 13.0-old).

## Build
Build otomatis lewat GitHub Actions (.github/workflows/build.yml).

Manual:
make O=out ARCH=arm64 vendor/chime_defconfig
make O=out ARCH=arm64 -j$(nproc)

## Lisensi
GPL-2.0, lihat file LICENSE.
