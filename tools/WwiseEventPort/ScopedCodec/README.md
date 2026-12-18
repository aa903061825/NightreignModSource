# Wwise 专用编解码命令行

这里提供本地 Rust 命令行和构建清单。处理 version 135 的 HIRC、STMG 与音频节点时，需要兼容的 rewwise 派生库。原库、派生解析器和音频都未附带。请自行核对[上游](https://github.com/vswarte/rewwise)许可和版本。

将兼容库放入 src/lib.rs，按其需要提供相应模块。它须导出 HIRCObject 与 Section，且支持 src/main.rs 使用的 deku 和 serde 接口。具备上述依赖及 Rust 2021、Cargo、PowerShell 7 后，在本目录运行下列命令。

~~~powershell
cargo fetch --locked
pwsh ./Build.ps1 -OutputRoot ./target-local
~~~

把生成的 release/eldennr-rewwise-music-recovery.exe 作为 ../bin/eldennr-wwise-scoped.exe 使用。完整命令行参数见 src/main.rs。
