#!/bin/bash
# Build crdroid_citrus dengan driver Wanbai (CONFIG_WANBAI_DRIVER).
# Termux: pkg install clang lld llvm make bc bison flex openssl python git
set -euo pipefail

ARCH=arm64
OUT=out
DEFCONFIG=vendor/chime_defconfig
JOBS=$(nproc)
MAKE_ARGS=(O="$OUT" ARCH="$ARCH" LLVM=1 LLVM_IAS=1)

if ! command -v clang >/dev/null 2>&1; then
    echo "clang tidak ditemukan. Di Termux: pkg install clang lld llvm" >&2
    exit 1
fi
if [ -d toolchain/bin ]; then
    export PATH="$PWD/toolchain/bin:$PATH"
fi
if [ ! -d drivers/wanbai ]; then
    echo "drivers/wanbai tidak ada. Pastikan patch Wanbai sudah diterapkan." >&2
    exit 1
fi

rm -rf "$OUT"
make "${MAKE_ARGS[@]}" "$DEFCONFIG"

# Pastikan driver Wanbai aktif, lalu resolve simbol baru.
scripts/config --file "$OUT/.config" -m WANBAI_DRIVER
make "${MAKE_ARGS[@]}" olddefconfig
grep -q '^CONFIG_WANBAI_DRIVER=m' "$OUT/.config" || {
    echo "CONFIG_WANBAI_DRIVER tidak aktif di .config" >&2
    exit 1
}

make "${MAKE_ARGS[@]}" -j"$JOBS" 2>&1 | tee build.log

IMAGE="$OUT/arch/arm64/boot/Image"
DTBO="$OUT/arch/arm64/boot/dtbo.img"
[ -f "$IMAGE" ] || { echo "Image tidak terbentuk" >&2; exit 1; }
echo "Kernel: $IMAGE"

# Repack boot.img jika tool dan boot stock tersedia (sama seperti CI).
if [ -f tools/repack_boot.py ] && [ -f boot/boot_stock.img ]; then
    python3 tools/repack_boot.py --stock boot/boot_stock.img \
        --kernel "$IMAGE" --out boot.img
    echo "boot.img: $PWD/boot.img"
fi
[ -f "$DTBO" ] && echo "dtbo: $DTBO"
echo "Selesai. Cek build.log untuk warning dari drivers/wanbai."
