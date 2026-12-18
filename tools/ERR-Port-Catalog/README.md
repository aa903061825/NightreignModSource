# ERR-Port-Catalog

从自备资源生成 ERR 分类索引与对照页面。

## 准备

需要 Python 3.11+、PowerShell 7、InspectParamRows、SelectiveBhdExtract、Smithbox 参数定义。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

编辑 sources.json 与 comparison-sources.json。源目录需 regulation.bin、中英文 item_dlc02、VERSION.json，目标需 NR 游戏目录、当前叠加目录、Nuxe 字典与 PEM。可选 Catalogs/ERR/port-links.json 由使用者提供 components 与 bindings。

## 使用

在本目录运行下列命令。

```powershell
python catalog.py --help
pwsh -WorkingDirectory ../.. -File ./tools/ERR-Port-Catalog/Refresh-Catalog.ps1
```
