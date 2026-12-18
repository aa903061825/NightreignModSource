# EldenNR-UnityVfxPort

将 Unity 粒子、轨迹和材质转换为原生特效。

## 准备

需要 Python 3.11+、NumPy、Pillow、Node 24、@cccode/fxr（Unlicense）、PowerShell 7、ShaderAdapter、FxrAdapter、FlverMergeTool、TpfMergeTool。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

AnimeStudio 导出、CAB 与 PathID、资源包、粒子参数、模型、曲线和原生参照。材质反编译与 Crunch 需要下列外部组件。

## 使用

在本目录运行下列命令。

```powershell
python particle_semantics.py --help
python material_build.py --help
node Build-FxrScene.mjs --help
```

按 source_closure.py、source_geometry.py、particle_semantics.py 的字段准备源数据。生成特效使用 `node Build-FxrScene.mjs config.json report.json`。需要解析原始着色器的 material_source.py 通过 UNITY_SHADER_TOOLS 查找外部 source_shader.py 的 inspect 接口，须自行提供。已有接口导出可直接供下游材质处理读取。

DXC 路径由材质请求传入。Crunch 压缩纹理需 MSVC 和 Unity Crunch 头文件，使用 `pwsh ./material_build_crunch.ps1 -HeaderDirectory ./headers -OutputDirectory ./build`。几何与动画写入还需 HavokAnimationMirror 和注册表。
