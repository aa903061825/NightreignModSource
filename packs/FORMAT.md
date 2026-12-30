# 内容包格式

`api` 1。制包、合并和更新的命令见 [README.md](README.md)。

## 目录

`pack` 生成下面两项，放在内容组件的根目录。和 DLL 一起发布时，用 eldennr-mod.json 分开声明 content 和 native 组件，见 [example](example/)。

- eldennr-pack.json 的字段是 api（整数 1）、id（稳定 ASCII 名称）、version（作者版本字符串）、files（changes 内每个相对路径到小写 SHA-256 的映射）。
- changes/ 保留作者 content/ 的数据布局，并添加 pack 自动生成的 before.json。文件名区分大小写，路径分隔符用 /。只收声明过的普通文件，拒绝路径跳转、链接、重复键、漏件和摘要不符。新增改动后重新制包。运行过 update 的包另有 keep.json：两边都改过、作者决定保留自己的那些位置，以及当时整合包那边的 SHA-256。
- before.json 只在制作时采集。参数保存被换行的原始 hex，普通成员保存原 SHA-256，TAE 保存原头及逐动作 SHA-256，贴图保存原长度和带偏移、长度的原块流（Base64），HKS 保存作者改动前的整份脚本。补丁、文本及事件也可按下表自带原值。玩家端不需要旧版整合包。

| changes 下的路径 | 格式和冲突单位 |
| --- | --- |
| params.json 与 params/表名.csv | 表配置含 bytes、append、replace，可附 original、final 作制包时校验。CSV 为 id,index,operation,hex。replace 指同 ID 从 0 起的第 index 行，逐 PARAMDEF 字段和位域三方比较。append 在制包时核对原顺序，在安装时追加到当前同 ID 组尾；新 ID 已被整合包占用（ID taken）或原来的行组没了（Row group no longer exists）都算冲突。最终总行数不能超过 65,535。 |
| msg/item/文件名.fmg.json、msg/menu/文件名.fmg.json | 简中 item_dlc01、menu_dlc01 的对应 FMG。键是十进制文本 ID。新增值是字符串，替换值形如 {"before":"旧文","text":"新文"}。只放自己新增和改过的文字：X 和 X_dlc01 在游戏里是同一张表，新增的 ID 在另一张里已有时，制包会拒绝，安装时内容不同算冲突。替换过的文字以作者为准，我们后来改了措辞也不停用。 |
| events.json | common.emevd 的 events 数组元素形如 {"id":123,"ops":[[2004,8,"01000000"]]}。rest 默认为 0。替换事件加 beforeSha256，原值用 EldenNRContentMerge event-hash GAME BASE EVENT_ID 取得。init 数组中的 [2000,0,"参数十六进制"] 或 2000/6 追加到事件 0，前两个小端整数给出槽位和事件号。换同一初始化指令写 {"before":[...],"op":[...]}。 |
| c0000.hks.patch | 单文件统一差异，UTF-8，LF 或 CRLF。保留 ---、+++、@@ 和上下文。安装时拿「作者的原脚本、作者改后的脚本、当前整合包脚本」做三方合并，输出 LF；两边改了同一处就算冲突，列出所有冲突行。合并后再查一遍结构：语句块不成对，或主函数 local 超过 200 个（Lua 上限，整合包自己已用 170 个），整包停用。 |
| members/相对路径.bnd.dcx/成员名 | 实际路径按目标文件名，例如 members/menu/01_common_h.sblytbnd.dcx/SB_ItemIcon_1.layout。替换按唯一文件名和原哈希。普通新增成员另附 成员名.add.json，含 id、完整 Binder 内部路径 name、flags（2）。新成员按 id 插到对应位置，不排在末尾。 |
| animations.json 与 members/chr/c0000.anibnd.dcx/ | 沿用 id、file、flags（2）数组，增加 HKX 并按动作编号合并 a900.tae。TAE 不支持删动作或改公共头。 |
| icons/h/纹理名.blocks、icons/l/纹理名.blocks | 对应 01_common_h、01_common_l。每块为小端 uint32 偏移、uint16 长度、数据。按纹理名定位，块间有序且不重叠，同一块有不同结果则停用。 |
| new/游戏相对路径 | 新的 DCX 资源，例如 new/parts/wp_a_9798.partsbnd.dcx。底包已存在同路径且内容不同则冲突。无变化的文件不带进包。 |

目前支持 18 张参数表，见合并程序源码里的 `fields.json`（游戏版本 10350000）。遇到未知的表、行宽、类型、版本或指针布局，整包停用。首次合并 15–60 秒，之后读缓存。
