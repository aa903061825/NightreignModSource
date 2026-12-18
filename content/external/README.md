# 外部动作与特效示例

本例用纤月和刹那说明如何连接动作、判定与特效。它只展示制作方法，不代表当前 MOD 启用了这两个技能。来源为 Granblue Fantasy: Relink，人物动作、模型、特效、贴图及游戏模板均须自行准备。

1. `skill.json` 列出来源角色与武器、片段顺序、移动比例、命中秒数及目标 a614 动作槽。按 [EldenNR-SkillPort](../../tools/EldenNR-SkillPort/) 准备源动作导出、actor.json、时间轴、NR 骨架、compendium 和 `base/overlay/chr/` 的动作容器。检查 40060、40065、40070、40075 是否可覆盖。
2. 在本目录执行 `py -3 ../../tools/EldenNR-SkillPort/skillport.py . source motion tae bnd`。依次读取来源、重定向并编码 HKX、生成 TAE、将两者写进动作容器副本。若要写入新的特效事件，待特效映射确定后重新执行 tae 和 bnd 两个阶段。
3. 特效另需 NumPy、Pillow、SkillPort 的 `vfx_lib.py`、自有来源贴图和动作对照文件 `vfx/preview/data/motion_pair_xian.json.gz`。`py -3 vfx/build_spec.py` 计算刀光、月牙、蓄力和延迟斩击的几何、颜色及时间曲线，输出 `vfx/preview/spec/v1/spec.json`、`tex/` 和 `vfx/pack/plan.json`。`PROBES` 列出单段与组合效果，模型和纹理映射紧随其后。
4. 依 SkillPort 的 VFX 工具说明提供 NR 模板，用 [FxrAdapter](../../tools/EldenNR-FxrAdapter/) 与 CCCode-FXR 生成目标效果。核对 `PROBES` 标记的时间与 `skill.json` 的击中时间，按目标槽将 FXR 编号写入自己的事件表。外部依赖沿用原许可。
