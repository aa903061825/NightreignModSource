# EldenNR-FxrAdapter

读写 NR FXR，修改字段、颜色、音效与资源编号。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、Node 24、@cccode/fxr 32.1.0（Unlicense）、Python 3.11+、NumPy、PowerShell 7。资源复制会调用 ComponentReplay 与 BinderMergeTool。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

实际转换需要 FXR、资源 ID 和本地模型或纹理。往返测试自行创建样例。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./SourceSfxVertexChannels/SourceSfxVertexChannels.csproj -c Release
node Tests/Test-RoundTrip.mjs
python Prepare-UnityAnimatedSfx.py --help
```

通过 Patch-ExactFields.mjs 精确写字段，通过 Patch-ResourceIdsNative.mjs 更新资源编号，通过 Recolor-FXRNative.mjs 调整颜色。需要模型或挂点轨迹时构建 FlverMergeTool，并准备 HavokAnimationMirror 和原始变换采样。
