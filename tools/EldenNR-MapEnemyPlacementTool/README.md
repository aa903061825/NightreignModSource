# EldenNR-MapEnemyPlacementTool

编辑地图敌人生成器和事件标记。

## 准备

需要 .NET 10 SDK、Smithbox 2.2.4（MIT）、PowerShell 7。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

MSB、角色资源、生成器参数和目标配置。PowerShell 附件按需读取事件文件。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-MapEnemyPlacementTool.csproj -c Release
dotnet run -c Release --no-build -- apply config.json report.json
```
