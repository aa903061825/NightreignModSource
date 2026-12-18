# WwiseEventPort

检查和迁移 Wwise 事件、媒体及 HIRC 引用。

## 准备

需要 Python 3.12+、yonder 1.5.2（GPL-3.0-or-later）、ComponentReplay 的声音适配器，测试用 pytest。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备 BNK、WEM、源与目标事件 ID、映射和请求 JSON。高级转换需要 yonder、bnk2json 和部分专用编解码接口。

## 使用

在本目录运行下列命令。

```powershell
python Audit-WwiseEvents.py --help
python -m pytest -q test_private_event_identity.py
```

`python Invoke-WwiseEventPort.py config.json report.json` 按配置迁移事件。完整解码器放入 bin/bnk2json.exe。部分私有事件和音乐分支处理还需要支持 dump-runtime、dump-music、encode-node、decode-node、dump-stmg、encode-stmg 的本地专用编解码器 bin/eldennr-wwise-scoped.exe。[本地命令行](ScopedCodec/README.md) 已分离，依赖的派生解析器需自行准备，完整解码器只适用于脚本明确支持的步骤。
