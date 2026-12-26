#!/bin/sh
# 从上游 deb 重建「简体中文整合版」deb
#
# 用法：
#   ./scripts/build-deb.sh /path/to/dev.px86.encore-lite_0.4.12-ios17.1_iphoneos-arm64e.deb
#
# 做四件事：
#   1. 解包上游 deb，保留全部主体文件（应用、dylib、守护进程、encore-patch 等）
#   2. 用 package/DEBIAN 替换维护脚本与 control
#   3. 放入重新编译的汉化 EncoreLiteZh.dylib + plist，重算 md5sums
#   4. 分别以 iphoneos-arm64 / iphoneos-arm64e 各打一个包
#
# 关于架构：上游主体二进制全部是 arm64（CPU subtype 0），不是 arm64e。
# iOS 17 只跑在 A12 及以后设备上，arm64 代码在 arm64e 设备上照常运行；
# 但无根（rootless）/ RootHide 引导登记的系统架构是 iphoneos-arm64，
# 装 iphoneos-arm64e 的包会被 dpkg 以架构不符拒绝，所以默认两个都出。
set -e
BASE_DEB="${1:?用法: $0 <上游 deb 路径>}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DYLIB="${DYLIB:-$ROOT/out/EncoreLiteZh.dylib}"
WORK="$ROOT/.build"
ARCHS="${ARCH:-iphoneos-arm64 iphoneos-arm64e}"

[ -f "$DYLIB" ] || { echo "找不到汉化 dylib：$DYLIB（先运行 src/build.sh）"; exit 1; }

rm -rf "$WORK"; mkdir -p "$WORK/pkg"
dpkg-deb -x "$BASE_DEB" "$WORK/pkg"
cp -a "$ROOT/package/DEBIAN" "$WORK/pkg/DEBIAN"

DL="$WORK/pkg/Library/MobileSubstrate/DynamicLibraries"
mkdir -p "$DL"
cp "$DYLIB" "$DL/EncoreLiteZh.dylib"
cat > "$DL/EncoreLiteZh.plist" <<'PLIST'
{
    Filter = {
        Bundles = (
            "dev.px86.encorelite",
            "com.apple.AppStore",
            "com.apple.springboard"
        );
    };
}
PLIST

chmod 755 "$WORK"/pkg/Applications/EncoreLite.app/EncoreLite \
          "$WORK"/pkg/usr/bin/encore-patch \
          "$WORK"/pkg/usr/libexec/encore-lite/* \
          "$WORK"/pkg/Library/MobileSubstrate/DynamicLibraries/*.dylib \
          "$WORK"/pkg/usr/lib/encore-lite/*.dylib 2>/dev/null || true
chmod 755 "$WORK"/pkg/DEBIAN/preinst "$WORK"/pkg/DEBIAN/postinst \
          "$WORK"/pkg/DEBIAN/prerm "$WORK"/pkg/DEBIAN/postrm

SIZE=$(du -sk "$WORK/pkg" | cut -f1)
sed -i "s/^Installed-Size: .*/Installed-Size: $SIZE/" "$WORK/pkg/DEBIAN/control"

( cd "$WORK/pkg" && find . -path ./DEBIAN -prune -o -type f -print | sed 's|^\./||' | sort | xargs md5sum > DEBIAN/md5sums )

VER=$(sed -n 's/^Version: //p' "$WORK/pkg/DEBIAN/control")
mkdir -p "$ROOT/out"
for ARCH in $ARCHS; do
  sed "s/^Architecture: .*/Architecture: $ARCH/" "$WORK/pkg/DEBIAN/control" > "$WORK/pkg/DEBIAN/control.new"
  mv "$WORK/pkg/DEBIAN/control.new" "$WORK/pkg/DEBIAN/control"
  OUT="$ROOT/out/dev.px86.encore-lite_${VER}_${ARCH}.deb"
  dpkg-deb --build --root-owner-group -Zxz "$WORK/pkg" "$OUT"
  echo "完成：$OUT"
done
