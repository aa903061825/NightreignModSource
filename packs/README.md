# 作者包

自己做潜在能力、任务和效果，单独发布，不用改整合包。需要 2.8.2 Beta15 或更新的版本。

一个作者包有两部分，可以只做一部分：

- **内容**：参数、文本、事件、动作脚本、图标等，只放自己改过的部分。玩家每次启动时，启动器把它合并到当前的整合包上。
- **DLL**：通过 [EldenNR_PackApiV1.h](../native/RoguelikeCore/api/EldenNR_PackApiV1.h) 登记词条、任务面板行、刷新规则、字体和命中／效果回调，不需要知道整合包 DLL 里的任何地址。

整合包更新后，旧的作者包照常能用。两边改了同一处时，这个包停用，启动器的 MOD 页显示「未生效」，点「复制详情」能看到是哪几处。整合包和别的 MOD 不受影响。

## 工具

合并和制包用同一个程序，随启动器安装，源码在 [tools/EldenNR.ContentMerge](../tools/EldenNR.ContentMerge/)（GPLv3）：

```
Launcher\App\EldenNRContentMerge.exe
```

下面命令里的几个位置：

| 写法 | 位置 |
| --- | --- |
| `GAME` | 游戏的 `Game` 文件夹 |
| `PACKAGE` | 整合包文件夹，`Launcher\App\Data\Mods\<编号>\payload\mod`，里面有 `regulation.bin` |

使用时先关掉游戏和启动器。

## 做内容包

1. 开始改之前，把 `PACKAGE` 复制一份留着，下面叫 `BASE`。以后制包一直用这一份，不要换成新版。
2. 按 [FORMAT.md](FORMAT.md) 把改动写进 `content` 文件夹。
3. 制包，再合并到当前整合包上试一次：

```
EldenNRContentMerge pack  GAME BASE content my-pack my.pack.id 1.0
EldenNRContentMerge merge GAME PACKAGE cache my-pack
```

`my-pack` 就是成品，和 `eldennr-mod.json`、DLL 放在一起打成 ZIP，在启动器的 MOD 页导入。示例见 [example](example/)。

## 冲突了怎么更新

不用等整合包这边处理：

```
EldenNRContentMerge update GAME PACKAGE my-pack my-pack-new 1.1
```

- 两边都改过的地方，全部保留你的，写成新的 `my-pack-new`，直接发布。输出里列出每一处，以及整合包现在的值。
- 标着 `the whole file`、`the whole event`、`the whole action` 的，会用你的整份换掉整合包的整份。想两边都要，先把整合包的改动加进你的文件，重新制包，再 `update`。
- `left` 里列的不能这样解决，要自己改：编号被占了换一个编号，文件重名了换一个名字，然后重新制包。这时不会写出新包。
- 整合包以后又改了同一处，会再次提示冲突，再运行一次就行。

不想保留自己的改动，就从 `content` 里删掉那一处，重新制包。

## 做 DLL

- [example/Example.c](example/Example.c) 登记一条词条和两个回调，用 MSVC 编译：`cl /std:c11 /utf-8 /LD /I ..\..\native\RoguelikeCore\api Example.c`。
- 接口只在末尾增加，不改已有的部分。旧 DLL 不用跟着整合包重新编译。
- 物品、效果和旗标编号不能和整合包或别的作者包重复，重复时登记失败，日志里有 `PACK_CONFLICT` 和具体编号。
- 回调返回负数或出错，这个包在本局停用。
- 你自己挂在游戏上的钩子，游戏更新后要自己复核。

## 表情

让 MOD 替玩家发一张图片表情，比如放完大招弹一张图。队友没装这个 MOD 也看得到，图会自动传过去。需要 2.8.2 Beta17 或更新的版本。

**不写 DLL**：在 `content` 文件夹旁边放一个 `emotes` 文件夹，里面是图片和 `emotes.json`。玩家身上出现哪个效果，就发哪张图。

```json
{
  "api": 1,
  "emotes": [
    { "effect": 8998809, "image": "cheer.gif" }
  ]
}
```

- 效果由动作、道具或法术挂上，持续 0.1 秒以上。效果消失后再次出现，才会再发一次。
- 刚进地图、刚复活的 2 秒内不发。
- 只认自己做的内容包（带 `eldennr-pack.json`），内容包没生效时表情也不发。
- 一个效果只能对应一张图，几个包用了同一个效果时先加载的算数。

**自己写 DLL**：用 [EldenNR_EmoteApiV1.h](../native/EmoteWheel/api/EldenNR_EmoteApiV1.h)，自己判断什么时候发。示例见 [example/Emote.c](example/Emote.c)。不需要同时做内容包。

两种用法都一样的：

- 图片用 gif、png 或 jpg，不超过 4 MB，长宽不超过 2048。每个 MOD 最多 32 张，全部 MOD 合计 64 张。
- 全部 MOD 合计 10 秒最多 2 次、一分钟最多 5 次，超过的直接丢掉。不占玩家自己发表情的次数，也不会盖掉玩家刚发的那张。
- 玩家能在表情设置里关掉「MOD 自动表情」。被禁言时不发，队友屏蔽了这位玩家的表情时看不到。
- 举报记录里会写明是哪个 MOD 发的。
- 没发出去时，看 `Launcher\App\Data\Runtime\Native\EmoteWheel\EmoteSync.log` 里 `MOD_EMOTE` 开头的行。

## 联机

队友装了同一份包（`key` 和 `content` 都相同），才会抽到这个包的词条。改了词条或联机规则，把 `content` 加一。
