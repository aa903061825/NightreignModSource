# EldenNR-TitleArt

编译标题画面的显示模块。

## 准备

需要 PowerShell 7、MSVC、Windows SDK、MinHook（BSD 类）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自行准备可用的标题资源并核对目标游戏版本。

## 使用

在本目录运行下列命令。

```powershell
pwsh ./Build.ps1 -Out build
```

用 ELDENNR_TITLE_ART 指向本地配置文件，或将 TitleArt.txt 放在模块旁。每行 file= 指定一张图片，pan、rotate 与 shade 控制移动、轮播秒数和压暗比例。
