#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: ./build.sh [options]

Options:
  -m, --model MODEL   Device codename from scripts/sleepyhead/exynos990-devices.json (default: x1slte)
  -p, --pairs DIR     Directory containing one boot.img/dtbo.img pair per device
  -z, --zip FILE      Output recovery ZIP (requires --pairs)
  -j, --jobs N        Parallel build jobs (default: nproc)
  -h, --help          Show this help
EOF
}

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

ROOT=$(cd -- "$(dirname -- "$0")" && pwd)
MODEL=x1slte
PAIRS=
ZIP=
JOBS=$(nproc)

while (($#)); do
    case "$1" in
        -m|--model)
            (($# >= 2)) || die "$1 requires a value"
            MODEL=$2
            shift 2
            ;;
        -p|--pairs)
            (($# >= 2)) || die "$1 requires a value"
            PAIRS=$2
            shift 2
            ;;
        -z|--zip)
            (($# >= 2)) || die "$1 requires a value"
            ZIP=$2
            shift 2
            ;;
        -j|--jobs)
            (($# >= 2)) || die "$1 requires a value"
            JOBS=$2
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            usage >&2
            exit 1
            ;;
    esac
done

[[ $JOBS =~ ^[1-9][0-9]*$ ]] || die "jobs must be a positive integer"
[[ -z $ZIP || -n $PAIRS ]] || die "--zip requires --pairs"
[[ -z $PAIRS || -d $PAIRS ]] || die "pairs directory not found: $PAIRS"

MANIFEST=$ROOT/scripts/sleepyhead/exynos990-devices.json
DTB=$(python3 - "$MANIFEST" "$MODEL" <<'PY'
import json
import sys

manifest, model = sys.argv[1:]
with open(manifest, encoding="utf-8") as stream:
    devices = json.load(stream)
try:
    print(devices[model]["dtb"])
except KeyError:
    raise SystemExit(f"unknown model: {model}")
PY
) || exit 1
MODEL_CONFIG=$ROOT/arch/arm64/configs/$MODEL.config
[[ -f $MODEL_CONFIG ]] || die "model config not found: $MODEL_CONFIG"

BUILD_DIR=$ROOT/build/out/$MODEL
IMAGE=$BUILD_DIR/Image
DTB_PATH=$BUILD_DIR/$DTB
CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}

make_args=(make -C "$ROOT" O="$BUILD_DIR" ARCH=arm64 CROSS_COMPILE="$CROSS_COMPILE")

printf 'Building %s (%s)\n' "$MODEL" "$DTB"
"${make_args[@]}" exynos9830_defconfig
"$ROOT/scripts/kconfig/merge_config.sh" -m -O "$BUILD_DIR" \
    "$BUILD_DIR/.config" "$MODEL_CONFIG" "$ROOT/arch/arm64/configs/sleepyhead.config"
"$ROOT/scripts/config" --file "$BUILD_DIR/.config" --set-str INITRAMFS_SOURCE ""
"${make_args[@]}" olddefconfig
"${make_args[@]}" -j"$JOBS" Image "exynos/$DTB"

install -Dm644 "$BUILD_DIR/arch/arm64/boot/Image" "$IMAGE"
install -Dm644 "$BUILD_DIR/arch/arm64/boot/dts/exynos/$DTB" "$DTB_PATH"
install -Dm644 "$BUILD_DIR/.config" "$BUILD_DIR/kernel.config"

printf 'Image: %s\n' "$IMAGE"
printf 'DTB: %s\n' "$DTB_PATH"

if [[ -n $ZIP || -n $PAIRS ]]; then
    [[ -n $PAIRS ]] || die "--zip requires --pairs"
    [[ -d $PAIRS ]] || die "pairs directory not found: $PAIRS"
    ZIP=${ZIP:-$BUILD_DIR/Sleepyhead-Exynos990-$MODEL.zip}
    mkdir -p "$(dirname -- "$ZIP")"
    python3 "$ROOT/scripts/sleepyhead/build-kernel-zip.py" "$PAIRS" "$IMAGE" "$ZIP"
    printf 'ZIP: %s\n' "$ZIP"
fi
