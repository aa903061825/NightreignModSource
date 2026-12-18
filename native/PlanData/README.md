# PlanData

维护方案码的永久编号，并将天赋树、遗物和编解码规则编译为 WebAssembly。默认使用同级 `../Abyss/src`，两个目录应并排放置。

## 构建

使用 Python 3.10+、Zig 和 Node.js。验证环境为 Windows x64、Zig 0.17.1、Node.js 24。把 zig 和 node 放入 PATH，或用 `--zig`、`--node` 指定可执行文件。在本目录运行以下命令。

```powershell
py -3 -B build_wasm.py --rules
```

输出在 `build/`，包括 `plan.wasm`、带 SHA-256 和 Base64 的 `plan-wasm.json` 以及测试报告。构建默认验证天赋树与方案码往返。`--rules` 另对照 4 万次遗物抽取，`--dll` 可检查所用头文件是否晚于指定的深渊 DLL。可通过 `--abyss-src` 指向另一份深渊源码。

## 更新编号

修改天赋、选项、遗物或调律后，执行 `py -3 -B gen_plan_ids.py`，再构建。脚本会更新 `plan_ids.json` 与 `../Abyss/src/plan_ids.generated.h`。保留已分配的编号，删除条目也不复用。改名时可用 `--remap` 提供节点映射，或用 `--var-alias "词条fid|旧变体名|新变体名"` 保留变体编号。

本模块原创代码采用 MIT。运行规则取自 Abyss，来源见 [第三方声明](THIRD_PARTY_NOTICES.txt)。
