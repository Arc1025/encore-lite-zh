# Encore Lite 简体中文整合版

把 [Encore Lite](https://github.com/px86-dev/Encore-Lite)（iOS 17 版，`0.4.12-ios17.1`）与简体中文补丁 `dev.duoya.encorelite-zh`（`0.2.6`）合并成一个 deb，并重写了汉化层，修掉「装了汉化但界面还是英文」的问题。

| 项目 | 值 |
| --- | --- |
| 包名 | `dev.px86.encore-lite`（沿用上游，控制应用靠它读 dpkg 状态显示版本） |
| 版本 | `0.4.12-zh.2` |
| 架构 | `iphoneos-arm64e` |
| 适用系统 | iOS 17.0 – 17.x（含 17.3.1） |
| 依赖 | `ellekit`、AppSync Unified（任一分支）、`ldid`、`launchctl` |
| 替换 | `Conflicts / Replaces / Provides: dev.duoya.encorelite-zh` |

## 功能

- **一个包搞定**：主体插件 + 汉化，不再需要单独装语言补丁；装它会把旧汉化包替换掉，两个汉化 dylib 不会重复注入。
- **界面全中文**：控制应用的主页、故障排查、存储的文件、实时日志，以及 App Store 与启动阶段的提示。
- **不依赖 substrate**：汉化改用系统运行时的 `method_setImplementation` 直接接管界面文字，Dopamine、RootHide 等环境下同样生效。
- **主体逻辑未改**：应用、`encore-patch`、`EncoreInstaller` 等二进制与上游完全一致，只改包元数据与汉化层。

## 安装

1. Sileo / Zebra 直接打开 deb 安装；已装旧汉化包的会被自动替换。
2. 装完让包管理器重启 SpringBoard（`postinst` 已通过 `finish:restart` 请求），`installd` / `appstored` / `installcoordinationd` 会重启以载入新钩子。
3. 若 App Store 仍是英文，从多任务里彻底关掉 App Store 再打开。
4. 卸载时 `prerm` 会执行 `encore-patch restore-all`，把适配过的应用还原成原版。

## 为什么原来的汉化不生效

拆开旧补丁的 `EncoreLiteZh.dylib` 逆向后，三个原因叠加：

1. **对照表是 iOS 16 版文案。** 旧补丁的 107 条中英对照取自 iOS 16 版本，iOS 17 版改写了大量句子，精确匹配全部落空：
   - 旧键 `The App Store sees iOS 18.7, so it offers apps that need iOS 17 or 18. …`
   - 实际 `The App Store sees iOS 18.7, so it offers apps that need iOS 18 (apps needing iOS 17 already run natively). …`
2. **实际文案带前导换行。** 界面里不少字符串形如 `\nIt keeps the older patch until it is updated.`，键里没有 `\n`，按原样比对就匹配不上。
3. **只走 substrate 钩子。** 旧实现依赖 `MSHookMessageEx`，RootHide 或部分 Dopamine 环境里 substrate 桩不存在，整个库等于不工作。

## 这次的修法

- 用 libobjc 的 `method_setImplementation` 挂钩 14 个方法：`UILabel setText:`、`UITextView setText:`、`UIButton setTitle:forState:`、`UIViewController setTitle:`、`UINavigationItem setTitle:`、`UITabBarItem setTitle:` / `initWithTitle:image:tag:`、`UIBarButtonItem initWithTitle:style:target:action:`、`UIListContentConfiguration setText:` / `setSecondaryText:`、`UIAlertController setTitle:` / `setMessage:`、`+alertControllerWithTitle:message:preferredStyle:`、`+UIAlertAction actionWithTitle:style:handler:`。
- 对照表按当前版本的二进制真实文案重建，共 136 条，删掉了对不上的 iOS 16 旧键。
- 匹配前统一去掉首尾空白（空格 / `\n` / `\r` / `\t`）；支持 `\x01` 通配，把变化片段回填进译文：
  - `Version 0.4.12` → `版本 0.4.12`
  - `App Store files, 3` → `App Store 原文件，3`
  - `Needs iOS 17.5, cannot run` → `需要 iOS 17.5，无法运行`
- 系统级弹窗 `CFUserNotificationCreate` 作为兜底：仅当能解析到 `MSHookFunction` 时才挂，拿不到就跳过，不会因此整体失效。
- 注入范围：`dev.px86.encorelite`、`com.apple.AppStore`、`com.apple.springboard`。

离线验证：从应用里提取 409 条真实文案跑匹配，命中 122 条译文；其余未命中项逐条核对后基本是路径、选择器名、plist 键、日志格式等技术串。

## 兼容 iOS 17.3.1 的依据

包内全部二进制的最低系统版本都不高于 17.0，不存在按小版本卡死的逻辑：

| 组件 | minos / sdk |
| --- | --- |
| `EncoreLite`（主应用） | 16.0 / 18.5 |
| `EncoreInstaller`、`EncoreLaunch`、`EncoreStore` | 16.0 / 18.5 |
| `EncoreUIKit16`、`encore-patch`、`EncoreApps16` | 16.0 / 17.5 |
| `EncoreLiteZh.dylib`（本仓库） | 16.0 / 17.0，platform=iOS，ad-hoc 签名 |

- `preinst` 只校验 Darwin 主版本为 23（即 iOS 17.x），17.3.1 通过；
- `Depends: firmware (>= 17.0), firmware (<< 18.0)` 覆盖 17.0–17.x 全部版本；
- 主体二进制中没有 `17.1` / `18.0` 之类的硬编码版本判断。

## 从源码构建

汉化 dylib（需要 zig，`pip install ziglang` 或从 ziglang.org 安装）：

```sh
cd src
./build.sh            # 产出 ../out/EncoreLiteZh.dylib
```

> zig 的 `-target aarch64-ios` 会崩溃，因此脚本先用 `aarch64-macos.11.0` 产出 dylib，再由 `src/iosfix.py` 把 `LC_BUILD_VERSION` 改成 iOS（minos 16.0、sdk 17.0），并按页重算 CodeDirectory 的 sha256。

打成 deb（需要一个上游 `0.4.12-ios17.1` 的原始 deb）：

```sh
./scripts/build-deb.sh /path/to/dev.px86.encore-lite_0.4.12-ios17.1_iphoneos-arm64e.deb
# -> out/dev.px86.encore-lite_0.4.12-zh.2_iphoneos-arm64e.deb
```

脚本会解包上游 deb、替换 `DEBIAN/`、放入新的汉化 dylib 与 plist、重算 `md5sums`、重新打包。

## 已知限制

- 汉化 dylib 只做了离线结构与签名校验（Mach-O platform=iOS、minos 16.0、CodeDirectory 逐页 sha256 自校验、导入符号为 dyld 扁平查找），未在真机长期验证。
- 上游只公开了 iOS 16 变体的源码，iOS 17 主体无法重编，因此本仓库只改包元数据与汉化层。
- 极少数运行时拼接出来的句子（例如把版本号插进模板中间）可能无法命中，属预期内。

## 许可与致谢

- 本仓库不含 Encore Lite 本体二进制，只包含汉化层源码与打包脚本。
- [Encore Lite](https://github.com/px86-dev/Encore-Lite) © px86，GPLv3；原简体中文补丁 © 多鸦。
- 本仓库同样以 GPLv3 发布，见 [LICENSE](LICENSE)。
