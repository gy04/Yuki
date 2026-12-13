<p align="center"><img src="native-rebuild/lite/snow.png" width="96" alt="霁雪"></p>

<h1 align="center">霁雪 · Yuki</h1>

<p align="center">Windows 桌面美化工具，把程序坞、灵动岛和常用小组件放到触手可及的位置。</p>

<p align="center"><a href="https://github.com/gy04/Yuki/releases/download/v1.5.1/Yuki-1.5.1-Setup-x64.exe"><strong>下载 Windows x64 安装包</strong></a> · <a href="https://github.com/gy04/Yuki/releases">版本记录</a> · <a href="#从源码构建">从源码构建</a></p>

## 快速开始

支持 Windows 10 版本 2004（内部版本 19041）及以上和 Windows 11，面向 x64 设备。使用 Yuki 无需登录。设置界面依赖 Microsoft Edge WebView2，缺少运行时的设备需要联网安装。

1. 下载并运行 `Yuki-1.5.1-Setup-x64.exe`，按需勾选桌面快捷方式和开机自启。普通使用可跳过源码选项。
2. 打开「玻璃材质」，选择要调整的组件，试试水晶、液态、柔雾或黑曜。调整会自动保存。
3. 进入「灵动岛 → 外观」，设置收起时显示的信息、展开方式和卡片顺序。
4. 关闭设置窗口后，Yuki 会驻留在系统托盘。单击雪花图标重新打开设置，右键可切换高性能模式或退出。

**从澄境 1.4.7 升级**　请使用同一 Windows 账户，保留原安装路径，直接运行新版安装包。升级沿用原有配置目录。若启用了退出时清除非收藏记录，请在退出旧版前收藏需要保留的剪贴板内容。

## 功能一览

| 功能 | 可以做什么 |
| --- | --- |
| 玻璃材质 | 分别调整组件的模糊、折射厚度和色散，或将方案应用到全部组件 |
| 程序坞 | 启动应用、查看运行状态，调整图标和动画 |
| 灵动岛 | 控制媒体、查看系统性能和消息提醒，按需组合展开卡片 |
| 剪贴板与暂存 | 收藏常用内容，拖出剪贴板图片，临时收纳和拖放文件 |
| 时间管理 | 使用倒计时、秒表、番茄钟和倒数日，设置喝水、久坐及自定义提醒 |
| 桌面组件 | 自定义时钟、日历和桌面图标显示方式 |
| 高性能模式 | 从托盘暂停桌面组件，结束游戏后再次切换即可恢复 |

## 常用操作

- **计时**　展开灵动岛，点击顶部秒表图标。开始后收起灵动岛，即可查看计时进度。
- **倒数日**　在「灵动岛 → 外观 → 倒数日」填写事件名称和日期，点击「保存并显示」。
- **通知停留时间**　在「灵动岛 → 通知」分别设置普通消息和交互提醒的时长。需要留出操作时间时，可开启悬停暂停。
- **临时隐藏**　右键灵动岛选择暂时隐藏，收到提醒时短暂弹出。需要恢复常显时，右键托盘雪花图标。
- **清理缓存**　在「通用设置 → 存储管理」点击一键清理。清理范围为设置页磁盘缓存和过期拖图临时文件，浏览器可能继续保留索引及预分配空间。

## 数据与卸载

为兼容澄境旧版，个人设置和本地数据保存在 `%LOCALAPPDATA%\ChengJing`。使用剪贴板历史时，请留意收藏和退出清理选项。玻璃效果会在本机读取组件下方的画面来计算折射。

卸载时打开 Windows「设置 → 应用」，找到 Yuki 并选择卸载。

## 从源码构建

先按 [构建说明](BUILDING.md) 准备 MSVC、Windows SDK、CMake、Ninja 和 WebView2 SDK。在仓库根目录打开 PowerShell，运行以下命令。输出目录需要是一个尚未创建的新目录。

```powershell
Set-Location native-rebuild
.\lite\build.cmd LumeLite
.\lite\package-yuki.ps1 -Destination "$env:USERPROFILE\Desktop\Yuki-build"
```

运行输出目录中的 `Yuki.exe`。构建目标沿用内部名称 `LumeLite`，打包脚本会生成 Yuki 的运行目录。

- [应用入口](native-rebuild/lite/lite.cpp) · [设置界面](native-rebuild/lite/settings.html) · [安装脚本](native-rebuild/lite/YukiSetup.iss)
- [灵动岛](native-rebuild/platform/windows/dynamic_island) · [玻璃渲染](native-rebuild/platform/windows/material)

## 来源与许可

Yuki 是基于 [HloongDev/Lumedesktop v1.1.6](https://github.com/HloongDev/Lumedesktop/releases/tag/v1.1.6) 的独立定制版本。感谢原项目作者和贡献者。

项目采用 [AGPL-3.0](LICENSE)。字体、皮肤、运行库等第三方资源各自适用的许可和来源见 [第三方说明](THIRD-PARTY.md) 与 [随附许可](native-rebuild/lite/Licenses)。
