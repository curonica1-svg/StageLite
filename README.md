# 轻台 · StageLite 2.1

Windows 11 x64 原生窗口管理工具。把当前一组窗口留在台前，其他组以立体缩略图显示在屏幕两侧。

**[下载 Windows x64 便携版](https://github.com/wangyk12345/StageLite/releases/download/v2.1.0/StageLite-Windows-x64.zip)** · [版本说明与校验值](https://github.com/wangyk12345/StageLite/releases/tag/v2.1.0) · [使用说明](使用说明.txt) · [设置预览](设置预览.png)

解压后双击 `StageLite.exe` 即可使用，无需安装。首次启动会管理主屏的普通应用窗口，并将其他组最小化。单击系统托盘里的蓝色图标即可设置侧栏位置、景深方向和动画速率。按 `Ctrl + Alt + 空格` 暂停，或右键托盘图标选择“退出并还原”。

![双侧位置、外侧更近的布局示例，使用合成的应用界面和实际的设置面板](双侧效果示例.png)

## 本版交互

- 支持左侧、右侧和双侧。双侧优先使用刚刚空出来的位置，支持拖到另一边固定、独立唤出和独立滚动。当前组也可按需要手动平铺。
- 预览围绕纵轴旋转，靠近屏幕边缘的一侧默认更高，向中央收小。用户可反向，角度提供 24°、40°、54°。悬停转正，只改变深度，不镜像文字。
- 0.5× 到 2× 共 31 档速率，调节悬停、换位和缩回动画。拖动时只更新面板读数，放开时写入设置。支持恢复 1×、关闭动画，并读取 Windows 动画偏好。
- 自 2.0 升级时保留原来的侧栏、角度、速率等偏好，首次增加“景深方向”时采用外侧更近。临时分组和固定位置在本次启用期间有效。

## 图形与资源

基本交互参考 [Apple 台前调度手册](https://support.apple.com/zh-cn/guide/mac-help/mchl534ba392/mac)。Windows 窗口仍由操作系统管理。切换采用最小化、还原及工作区坐标，不修改系统工作区、壁纸或系统动画。

在受支持的系统上，轻台将缩略图和 [DirectComposition 透视变换](https://learn.microsoft.com/en-us/windows/win32/directcomp/effects) 关联。应用只提交矩阵和边框阴影等装饰，主程序没有录屏、显存读回、周期性全屏重绘或自建渲染线程。每张预览最多三层，单侧最多六组，双侧每边最多四组。加载更多依靠滚动。

系统共享缩略图的入口参考 [ADeltaX 的共享视觉对象示例](https://gist.github.com/ADeltaX/aea6aac248604d0cb7d423a61b06e247)。这个系统入口未公开承诺兼容性。程序会检查系统版本和返回值，无法创建共享对象时使用[公开的 DWM 缩略图接口](https://learn.microsoft.com/en-us/windows/win32/dwm/thumbnail-ovw)进行分段近似。兼容模式使用更多缩略图句柄，斜线有时会出现轻微阶梯。最小化后的帧更新取决于源应用和 DWM，受保护或隐藏到托盘的窗口可能不可预览。

[窗口事件](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwineventhook)经过合并处理。空闲时阻塞在 Windows 消息循环，动画、拖动、临时唤出和过渡状态按需使用定时器。配置文件只记录选项。暂停和退出时释放事件订阅和缩略图，尽量还原原始布局。窗口异常退出、跨屏移动、应用自定义最小化和自定义位置管理可能影响结果。

## 编译

需要 64 位 MinGW-w64 的 `g++`、`windres` 和 PowerShell。在项目根目录运行下列命令。

```powershell
.\build.ps1
```

输出为 `build\StageLite.exe`，无需单独安装运行库。程序清单使用普通用户权限。图标由 `tools/icon.cpp` 绘制，程序和系统库以外无运行时依赖。

## 验证

```powershell
.\build.ps1 -Tests -Graphics -Preview
.\build\check.exe --policy
.\build\check.exe --render
.\build\check.exe
```

- 默认窗口测试单独创建 Windows 桌面，只管理特定测试进程内的窗口。会创建十个原生测试窗口，其中工具窗口应被排除。需要交互式 Windows 会话和创建测试桌面的权限。
- `--policy` 检查分组策略、侧栏位置、投影、速率和偏好。部分输入场景调用应用自己的消息处理入口。`--render` 导出不同 DPI 和主题的面板样例，`--panel` 临时独立打开测试面板。`--running` 只读取轻台版本、开关和预览计数。
- `-Preview` 额外生成布局示例 `build\dual-preview.png`。图片复用实际设置面板、投影坐标和装饰代码，窗口内容和背景为离线绘制的示意图。
- `-Graphics` 额外编译独立图形验证程序。运行 `.\build\graphics.exe --preview` 时会短暂显示自制网格，通过 Windows Graphics Capture 只读回测试进程自己的缩略图窗口，并检查颜色与轮廓。需要当前可见的图形桌面。正式版不链接这套测试捕获代码。
- [本次测试记录](测试记录.txt)包含 112 项逻辑和窗口测试，以及四组图形读回结果。9 个普通窗口、双侧 8 张预览的 6.5 秒空闲采样中，测试进程工作集约 14.6 MiB，私有提交约 2.25 MiB。CPU 时间在计时精度下无增量。数字只代表该场景，不包含系统合成器、其他进程和 GPU。
