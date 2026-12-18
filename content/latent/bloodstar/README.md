# 血星的盟誓

[参数、脚本和文字](../../README.md)使用 effect.json。下面的特效步骤另需 Node.js 24、@cccode/fxr 32.1.0（Unlicense）和 [FxrAdapter](../../../tools/EldenNR-FxrAdapter/)。在仓库根目录安装 npm 包。代码采用 MIT，资源由使用者准备。

从本目录运行脚本，输入放在以下位置。

- raw 下按 f 加九位十进制编号命名的 FXR，编号为 98969119、98969120、302213。另放 303091.json（FXR 导出的 JSON）。
- raw 下放 commoneffects.json、commoneffects_dlc01.json、c0000.json，分别为对应容器的成员清单，含 Members 和 Name。
- resources 下放 resources.json（模型材料及采样器）和 library.json（resources.textures 数组，含 name）。

依次执行 `node build.mjs`、`node rekey.mjs`、`node trails.mjs`。前两步将血星和命中特效缩至 60%，生成双掌红光。最后一步用 trails/T1 的 9795142 特效及资源表替换同名文件。其余文件取自 impl/payload，成员编号见 impl/members.json。把最终文件写入自己的角色特效容器。
