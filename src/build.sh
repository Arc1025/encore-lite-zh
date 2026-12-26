#!/bin/sh
# 重新编译汉化 dylib（需要 zig：pip install ziglang 或从 ziglang.org 安装）
# 说明：zig 的 -target aarch64-ios 会崩溃，因此先用 aarch64-macos 产出 dylib，
#       再由 iosfix.py 把 LC_BUILD_VERSION 改成 iOS、minos 16.0、sdk 17.0，并按页重算签名哈希。
set -e
ZIG="${ZIG:-zig}"
cd "$(dirname "$0")"
[ -f zh_table.h ] || echo "缺少 zh_table.h"
"$ZIG" cc -target aarch64-macos.11.0 -dynamiclib -O2 -w \
  -Wl,-undefined,dynamic_lookup \
  -Wl,-install_name,/Library/MobileSubstrate/DynamicLibraries/EncoreLiteZh.dylib \
  -o EncoreLiteZh.dylib EncoreLiteZh.c
mkdir -p ../out
python3 iosfix.py EncoreLiteZh.dylib ../out/EncoreLiteZh.dylib
echo "ok -> ../out/EncoreLiteZh.dylib"
