# EldenNR-HavokMagicClipPatchTool

为施法动作替换或追加图内片段。

## 准备

需要 .NET 8 SDK、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

NR 与 ER 注册表、目标图、源图和待迁移片段。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-HavokMagicClipPatchTool.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
