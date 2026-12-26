# Encore Lite (iOS 17) · 简体中文整合版

把 [px86](https://github.com/px86-dev/Encore-Lite) 的 **Encore Lite (iOS 17)** 与「多鸦」的简体中文补丁合并成一个包，并重写了汉化层：不再依赖 substrate，按 iOS 17 版真实文案重建对照表，修好了「装了汉化还是英文」的问题。

Encore Lite 的作用：让 iOS 17 安装并运行那些声明需要 iOS 18 的 App Store 应用。它让系统接受安装，再在手机上把应用适配到当前 iOS 版本。

- 适用：iOS 17.0 – 17.x（含 17.3.1），arm64e
- 汉化范围：控制应用全部界面、各类提示框、App Store 提示、启动提示
- 环境：Dopamine / RootHide / 其它 ellekit 环境均可（不挑 substrate）

## 仓库里有什么

```
src/
  EncoreLiteZh.c    汉化 dylib 源码（libobjc 方法替换 + 通配匹配 + CFUserNotification 兜底）
  zh_table.h        136 条中英对照表（直接就是 C 数组，可手改）
  build.sh          zig 交叉编译脚本
  iosfix.py         把 LC_BUILD_VERSION 改成 iOS 并按页重算签名哈希
package/DEBIAN/     control / preinst / postinst / prerm / postrm
scripts/build-deb.sh 从上游 deb + 新 dylib 合成整合包
```

主体插件本身（`Applications/EncoreLite.app`、各 dylib、`encore-patch`）是上游的二进制，体积大且不属于本仓库，所以这里只放汉化层源码与包元数据。

成品 deb 的获取方式：下载 Releases 里的附件；若 Releases 暂时为空，本地先跑 `src/build.sh` 编出 dylib，再用 `scripts/build-deb.sh` 以你手上的上游 deb 重建，然后把结果传上去：

```sh
gh release create v0.4.12 out/dev.px86.encore-lite_0.4.12_iphoneos-arm64e.deb \
  --title "0.4.12 · 简体中文整合版" --notes "合并原版插件与汉化补丁，修复汉化无效。"
```

## 为什么旧的汉化无效

拆开旧补丁 `EncoreLiteZh.dylib` 逆向后，两个原因叠加：

1. **对照表是 iOS 16 版文案。** 旧补丁 107 条键取自 iOS 16 版本，iOS 17 版把大量句子改写了，精确匹配集体落空。例如旧键 `… apps that need iOS 17 or 18 …`，实际是 `… apps that need iOS 18 (apps needing iOS 17 already run natively) …`。
2. **实际文案带前导换行。** 界面里不少字符串是 `\nIt keeps the older patch until it is updated.` 这种，键里没有 `\n` 就永远匹配不上。
3. 另外旧实现只走 substrate 的 `MSHookMessageEx`，RootHide 等环境里 substrate 桩不存在，整个库等于不工作。

## 现在怎么做

- 用 libobjc 的 `method_setImplementation` 换实现，挂 14 个方法：`UILabel setText:`、`UITextView setText:`、`UIButton setTitle:forState:`、`UIViewController/UINavigationItem/UITabBarItem setTitle:`、`UITabBarItem initWithTitle:image:tag:`、`UIBarButtonItem initWithTitle:style:target:action:`、`UIListContentConfiguration setText:/setSecondaryText:`、`UIAlertController setTitle:/setMessage:`、`+alertControllerWithTitle:message:preferredStyle:`、`+UIAlertAction actionWithTitle:style:handler:`。
- 匹配前去掉首尾空白（空格 / `\n` / `\r` / `\t`）。
- `\x01` 表示通配，捕获到的片段回填到中文模板里，例如 `Version 0.4.12` → `版本 0.4.12`、`App Store files, 3` → `App Store 原文件，3`、`Needs iOS 17.5, cannot run` → `需要 iOS 17.5，无法运行`。
- 系统级弹窗走 `CFUserNotificationCreate`，只有能拿到 `MSHookFunction` 时才挂，拿不到就跳过，不会连累其它 hook。
- 注入范围：`dev.px86.encorelite`、`com.apple.AppStore`、`com.apple.springboard`。

离线校验：拿从应用里提取的 409 条真实文案跑匹配，命中 122 条译文；其余基本是路径、选择器名、plist 键、日志格式这类技术串。

## 重新编译

需要 zig（`pip install ziglang`）与 python3。

```sh
cd src && ./build.sh          # 产出 out/EncoreLiteZh.dylib（platform=iOS，minos 16.0，ad-hoc 签名）
```

zig 的 `-target aarch64-ios` 会崩溃，所以先用 `aarch64-macos` 出 dylib，再由 `iosfix.py` 把 `LC_BUILD_VERSION` 改成 iOS 并按页重算 CodeDirectory 哈希。

打包：`./scripts/build-deb.sh /path/to/dev.px86.encore-lite_0.4.12-ios17.1_iphoneos-arm64e.deb`，它会解包上游 deb、替换 `package/DEBIAN`、放入新 dylib 与 plist、重算 md5sums 后输出整合包。

## 包信息

| 项 | 值 |
| --- | --- |
| Package | `dev.px86.encore-lite`（保留上游 ID，控制应用靠它读 dpkg 状态显示版本） |
| Name | `Encore Lite (iOS 17)` |
| Version | `0.4.12`（去掉 `-ios17.1` 后缀；低于原版 0.4.12-ios17.1，装的时候选“仍然安装”） |
| Architecture | `iphoneos-arm64e` |
| Depends | `firmware (>= 17.0)`, `firmware (<< 18.0)`, `ellekit`, AppSync Unified 任一, `ldid`, `launchctl` |
| Conflicts / Replaces / Provides | `dev.duoya.encorelite-zh` |

## 已知限制

- 没有在真机上验证过：dylib 只做了 Mach-O 结构校验（platform=iOS、minos 16.0、CodeDirectory 逐页 sha256 自校验通过、导入符号为 dyld 扁平查找）。
- 上游只开源了 iOS 16 变体，iOS 17 主体的功能逻辑无法改动，这里做的是包级整合 + 元数据适配 + 汉化层重写。
- 少数运行时拼接的句子仍然命中不了，属预期内。

## 致谢

- [px86-dev/Encore-Lite](https://github.com/px86-dev/Encore-Lite)：原插件
- 多鸦：原简体中文补丁（本项目在其基础上重建）
