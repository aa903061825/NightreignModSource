# EldenNR-CharacterSkillIcons

校验角色技能图标和 HUD 映射。

## 准备

需要 Python 3.11+、PowerShell 7、MSVC 与 Windows SDK。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备游戏、菜单资源和兼容的 ThreadEnrollment.h，放在 ../deps/native-headers。

## 使用

在本目录运行下列命令。

```powershell
python Verify-Inputs.py --help
pwsh ./Build.ps1 -OutputDirectory ./build
```

ThreadEnrollment.h 属于外部原生模块接口，此目录不提供实现。Verify-Inputs.py 可独立查看所需输入。源数据缺失时不能完整构建 DLL。
