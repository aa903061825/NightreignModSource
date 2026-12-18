# EldenNR-UiSfx

处理立体声、检查响度并编解码 μ-law 数据。

## 准备

需要 Python 3.11+、NumPy、可选 FFmpeg（许可随构建配置而异）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备 WAV。其他音频格式通过 PATH 中的 FFmpeg 解码。test_dsp.py 生成合成信号，不需要音效库。

## 使用

在本目录运行下列命令。

```powershell
python test_dsp.py
```
