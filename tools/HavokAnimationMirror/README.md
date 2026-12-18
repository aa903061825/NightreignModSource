# HavokAnimationMirror

镜像、剪切和拼接动画，导入 Unity 变换轨道。

## 准备

需要 .NET 8 SDK、HKLib（MIT）、Python 3.11+、NumPy，镜像引擎需要 MSVC v141 和专有 Havok SDK。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

HKX、骨架、compendium、类型注册表和动画请求。原生镜像引擎另需授权 Havok 2018.1 SDK，可用 MSBuild 的 HavokRoot 指定目录，将编译的 exe 命名为 AnimationMirrorEngine.exe 放在本目录。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./UnityAnimationImport/UnityAnimationImport.csproj -c Release
python Bake-AnimationMirror.py --help
dotnet run --project UnityAnimationImport -c Release --no-build -- request.json
```

在 VS 开发命令行运行 `msbuild source/AnimationMirror_x64_vs2017.vcxproj /p:Configuration=Release /p:Platform=x64 /p:HavokRoot=SDK_DIR`。根据本机 SDK 设置 HAVOK_THIRDPARTY_DIR。仅编译 UnityAnimationImport 无需镜像 SDK。
