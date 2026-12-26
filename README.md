# Encore Lite (iOS 17) · 纯净重打包

把 [px86](https://github.com/px86-dev/Encore-Lite) 的 **Encore Lite 0.4.12（iOS 17 版）** 重新打一个包：只动包装元数据，不碰主体内容。解包后的 42 个文件全部来自上游 deb，没有增加任何注入库、补丁或汉化层。

Encore Lite 的作用：让 iOS 17 安装并运行那些声明需要 iOS 18 的 App Store 应用。它让系统接受安装，再在手机上把应用适配到当前 iOS 版本。

- 适用：iOS 17.0 – 17.x（含 **iOS 17.3.1**）
- 两种架构：`iphoneos-arm64`（无根 / RootHide 引导）与 `iphoneos-arm64e`（rootful arm64e 引导），内容完全一样

## 改了哪些元数据

| 字段 | 上游 | 本仓库 |
| --- | --- | --- |
| Name | Encore Lite (iOS 17) | 不变 |
| Version | `0.4.12-ios17.1` | `0.4.12`（去掉系统小版本后缀） |
| Author | px86 | px86（去掉括号里的附加说明） |
| Architecture | `iphoneos-arm64e` | 两种架构各一包 |
| Description | 一段长文 | 精简为几行要点 |
| Depends | firmware 17.0–18.0、ellekit、AppSync、ldid、launchctl | 不变 |

维护脚本（`preinst` / `postinst` / `prerm` / `postrm`）与上游语义一致：`preinst` 只校验 Darwin 23（iOS 17.x），`postinst` 重启 install 相关进程并拉起两个 LaunchDaemon，`prerm` 在卸载时执行 `encore-patch restore-all` 把适配过的应用还原。

## iOS 17.3.1 是怎么保证的

之前包名与版本号写着 `ios17.1`，容易被理解成只支持 17.1。逐项核过：

| 检查项 | 结果 |
| --- | --- |
| 依赖 | `firmware (>= 17.0), firmware (<< 18.0)`，17.3.1 在内 |
| `preinst` | 只校验 `uname -r` 为 `23.*`（iOS 17.x），17.3.1 为 23.3.x，通过 |
| 主体二进制 minos | 应用与各 dylib 均为 16.0（sdk 17.5/18.5），低于 17.3.1 |
| 硬编码版本判断 | 全量 grep 未发现 `17.1` / `18.0` 之类的版本门 |

真正会把 17.3.1 设备挡在门外的是 **Architecture 标签**：上游报的是 `iphoneos-arm64e`，而 17.3.1 上主流的无根（rootless）/ RootHide 引导登记的系统架构是 `iphoneos-arm64`，dpkg 会以架构不符拒绝安装。核对过包内 15 个 Mach-O，全部是 **arm64（CPU subtype 0）**，没有一个是 arm64e；iOS 17 只跑在 A12 及以后设备上，arm64 代码在 arm64e 设备上照常执行。所以同时出两个包：

- 无根 / RootHide / Dopamine → `..._iphoneos-arm64.deb`
- rootful arm64e 引导 → `..._iphoneos-arm64e.deb`

## 仓库结构

```
package/DEBIAN/     control / preinst / postinst / prerm / postrm
scripts/build-deb.sh 以上游 deb 为基础重新打包（默认同时出两种架构）
```

主体文件（`Applications/EncoreLite.app`、各 dylib、`encore-patch`、LaunchDaemons、`usr/lib` 与 `usr/share` 资源）属于上游，体积大，不入库；打包时从上游 deb 解包取用。

## 重新打包

```sh
./scripts/build-deb.sh /path/to/dev.px86.encore-lite_0.4.12-ios17.1_iphoneos-arm64e.deb
# 只出一种架构： ARCH=iphoneos-arm64 ./scripts/build-deb.sh ...
```

脚本会解包上游 deb、用 `package/DEBIAN` 替掉维护脚本与 control、重算 Installed-Size 与 md5sums，并按架构各出一包。

## 安装与卸载

- 用 Sileo / Zebra 打开 deb 安装，装完让它重启 SpringBoard。
- 卸载时 `prerm` 会执行 `encore-patch restore-all`，把被适配过的应用还原成原版。

## 已知限制

- 本仓库只做包装层面的事，主体功能逻辑未改动；上游仅开源了 iOS 16 变体，iOS 17 版无法重编。
- 没有真机验证：结论来自二进制与包元数据核查（minOS、CPU 类型、依赖、脚本）。

## 致谢与许可

- [px86-dev/Encore-Lite](https://github.com/px86-dev/Encore-Lite)：原插件，GPLv3。
- 本仓库仅重新打包其分发的二进制，同样遵循 GPLv3，见 [LICENSE](LICENSE)。
