# EldenNR-PortKit

分析引用闭包、设计 ID 映射并校验移植结果。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、Python 3.11+、ijson、luaparser、lupa.lua51、pefile、PowerShell 7、Node 24 和 @cccode/fxr。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

ER、NR 两套 Paramdex Defs 和 Meta、源与目标参数、叠加目录和对象编号。下文列出完整输入约定。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./PortRead/PortRead.csproj -c Release
python portkit.py --help
python portkit.py schema --game both
python weaponport/wp.py --help
```

## 输入和命令

- 从 [依赖表](../README.md) 取 WitchyBND 目录，检查 portkit.config.json 的 portRead、defs 和 meta。相对路径从 tools 的父目录解析。先执行 schema，缺少 Meta 时无法正确追踪字段引用。
- 默认源和目标为仓库根下的 inputs/err 与 inputs/overlay。可用 WEAPONPORT_SOURCE_ROOT、NR_OVERLAY 指定。原版目录由 ER_GAME 和 NR_GAME 指定，默认 inputs/er、inputs/nr。检查武器攻击行可设置 NR_PACKAGE 指向含 package.json 与 overlay 的目录。需要归档对照时同时配置 ERR-Port-Catalog 下的两份来源 JSON。
- weaponport 依次调用 InspectParamRows、FmgRowInventory、BinderMergeTool、TaeMergeTool、HavokGraphMergeTool、FlverMergeTool、SelectiveBhdExtract、WwiseEventPort、FxrAdapter 和参数 CLI。参数写入前用 CLI 的 Build.ps1 -Publish 生成带 schemas 的本地目录。动作还可能用到 HKLib.CLI、AnimationMirrorEngine 和 lua502.dll。
- 将自备原版脚本放在 data/vanilla-c0000.hks，共用常量放在 ../HKS/common_define.hks。按需提供 ../HksSemanticAdapter/profiles 下的合同。归档字典为 cache/weaponport/keys/EldenRingDictionary.txt，PEM 按 weaponport/sources.py 中的名称放在同一目录，NR 文件带 nr- 前缀。不会自动下载。
- 将 batch.json 放入独立目录，例如运行 `python weaponport/wp.py batch init,survey`。base 与 sourceRoot 相对该批次目录。layers 可按从低到高的优先级明确列出全部资源目录，读取时最后一个含目标文件的目录优先。首次运行记录 source-base.json，切换基底请新建批次目录。

```json
{"prefix":"Example","base":"base","sourceRoot":"source","layers":["base/overlay","changes"],"pool":15600000,"weapons":[{"source":18510000,"donor":18080000,"target":null}]}
```

reserve 生成 id-request.json。继续 plan 前，依据自己的编号分配结果准备 reserve-report.json，其中 status 为 PASS，results 各项包含 requestId、status 和 reservation。未分配或冲突的编号不能直接标记为通过。native 需要 batch.json 的 affinityPlans 列出同源方案文件，输出 native/plan.json 和 masks.json。assemble 输出 prepare-request.json，供调用方消费。本目录不提供分配服务、合包器或启动程序。

## 生成本地标记参考行

data/speffect-markers.json 只含规则及参考身份。用 InspectParamRows 从自己的 NR 参数中完整导出 reference.provenance 指定的 SpEffectParam 行，保留 regulationSha256。如果有另行核实的参考版本，请将模板的哈希、行号及理由与实际输入对齐。然后运行 `python prepare_marker_catalog.py row.json`，程序会校验并新建 data/speffect-markers.local.json。该文件含本地数据，请勿随源码分发。

使用 `python -m pytest -q` 时，部分用例需要原版脚本、Oodle、HKLib.CLI、Paramdex 与本地测试材料，包括 data/port-workflow-regressions/avionette-producer.hks 和 Tests/parts_member_reference_v9.json。使用独立的 ELDENNR_TEST_WORK 目录。

## 行为节点编号

`py -3 behavior_node_ids.py 路径` 检查状态机编号重复和保留编号冲突。输入为本地 HKX 或行为容器。读取容器需要 PowerShell 7 和同级 BinderMergeTool 的 Release 构建。
