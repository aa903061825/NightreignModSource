# 潜在能力掉落池

用 Python 3.11 以上版本运行 `py -3 ../prepare_effect.py additional.json out`，生成 ItemTableParam 的行选择清单。三个文件按以下顺序分别用新目录展开。

1. `additional.json` 补齐封牢、野外首领、雪山等掉落池。
2. `master.json` 补入质变史诗池的任务大师。
3. `glass_cannon.json` 把玻璃大炮放回两个金色池，来源表需自备仍含这张卡的版本。

用 [InspectParamRows](../../tools/InspectParamRows/) 导出本地表。按 sourcePool 和从零起算的 sourceOccurrence 找来源行，逐项核对 match，保留行内条件和权重，追加到 pool 的 nextOccurrence。若已存在同一卡片或行数不符，先核对底表。源码采用 MIT。
