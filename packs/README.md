# 作者包

自己做潜在能力、任务和效果，单独发布，不用改整合包。需要 2.8.2 Beta14 之后带作者接口的版本。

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

## 联机

队友装了同一份包（`key` 和 `content` 都相同），才会抽到这个包的词条。改了词条或联机规则，把 `content` 加一。
