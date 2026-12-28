# Inline Hook 冲突检查 / Inline hook checks

从 v0.33.1 起，构建主核组合模块时会自动检查本次启用的 Hook。检查器使用与编译相同的宏定义和头文件路径读取 Clang 生成的 LLVM IR。发现冲突时，构建会在写入 BIN 前停止，并列出冲突地址和相关源文件。[构建入口](../extensions/build_modules.py) · [检查器](../extensions/tools/inline_hooks.py)

| 报错 | 处理方法 |
| --- | --- |
| `Inline hook overlap` | 为每个 Hook 分配独立的 8 字节跳板。同一个 `z72_inline_site` 数组中的 Hook 若都调用同一个函数，可以共用一个跳板，数组名须以 `same_target_` 开头。入口也需预留 8 字节，前 4 字节用于跳转，后 4 字节用于校验续接指令。 |
| `invalid site` 或 `invalid island` | 检查整个区间是否位于主核代码缓存 `0x10000000–0x108FFFFF` 内。入口按 2 字节对齐，跳板按 8 字节对齐。 |
| `reads patched code` | 核对报错中的读取函数和 Hook 所有者。共享入口由 SDK 校验原厂指令和已知跳转，例如视频慢门使用 `z72_property_reader_ready()`。 |

用 `static const struct z72_inline_site` 声明 Hook。构建检查覆盖能从 LLVM IR 识别的固定地址读取。动态地址、汇编中的访存和机身实际指令仍需单独核对。[SDK 实现](../extensions/sdk/core/inline_call.c)

## English

Starting with v0.33.1, the main module build checks active hooks using Clang LLVM IR with the same definitions and include paths as the compiler. A conflict stops the build before it writes a BIN and identifies the address and source files. [Build entry point](../extensions/build_modules.py) · [Checker](../extensions/tools/inline_hooks.py)

| Error | What to check |
| --- | --- |
| `Inline hook overlap` | Give each hook its own eight-byte branch island. Hooks in one `z72_inline_site` array can share an island if they all call the same function and the name of the array starts with `same_target_`. Reserve eight bytes at the site too, four for the branch and four for checking the next instructions. |
| `invalid site` or `invalid island` | Keep each range inside the main processor’s code cache at `0x10000000–0x108FFFFF`. Align sites to two bytes and islands to eight bytes. |
| `reads patched code` | Check the reader and hook owner named in the error. For shared entries, use an SDK check that recognizes both stock instructions and the expected redirect, as movie slow shutter does with `z72_property_reader_ready()`. |

Declare hooks as `static const struct z72_inline_site`. The checker detects fixed-address reads it can identify in LLVM IR. Review computed addresses, assembly memory accesses and the instructions on the camera separately. [SDK implementation](../extensions/sdk/core/inline_call.c)
