# 塞巴斯蒂安的激光

只调整召唤物，保留原角色的特效和动作。源码采用 MIT。需要 PowerShell 7、Node.js 24、[FxrAdapter](../../../tools/EldenNR-FxrAdapter/)、TaeEventDump 的 Release 构建及自备的 Oodle。将 @cccode/fxr 32.1.0（Unlicense）安装在仓库根目录。

1. 在 source 目录提供 461320 到 461323、649600 和 649601 的 FXR 与 ffxreslist，文件名用 f 加九位编号。运行 `node author.mjs`，再运行 `node beam-author.mjs`。取 fxr 目录中的半透明版本，用 beam/fxr 中的 89121521、89121526 覆盖和补入侧束与主束。
2. 运行以下命令生成独立动作容器。第二步把开场扩散限制在起手。原角色容器由使用者提供。

```powershell
pwsh -File animation.ps1 -Source ./c4960.anibnd.dcx -Out ./first
pwsh -File beam-anim.ps1 -Source ./first/chr/c4962.anibnd.dcx -Out ./final
```

3. [参数操作](../../README.md)见 effect.json，包括 8 行子弹、11 行行为和 4 个角色引用。保留较短的行名，避免改变后续表在容器内的布局。
