# Inline Hook 冲突检查 / Inline hook checks

从 v0.33.1 起，构建主核组合模块时会自动检查本次启用的 Hook。检查器使用与编译相同的宏定义和头文件路径读取 Clang 生成的 LLVM IR。发现冲突时，构建会在写入 BIN 前停止，并列出冲突地址和相关源文件。[构建入口](../extensions/build_modules.py) · [检查器](../extensions/tools/inline_hooks.py)

| 报错 | 处理方法 |
| --- | --- |
| `Inline hook overlap` | 每个入口独占 8 字节，前 4 字节用于跳转，后 4 字节用于校验续接指令。多个功能共用入口时，由 SDK 统一安装和分发。 |
| `invalid site` | 入口按 2 字节对齐，整个 8 字节区间都要位于主核代码缓存 `0x10000000–0x108FFFFF` 内。 |
| `reads patched code` | 核对报错中的读取函数和 Hook 所有者。共享入口由 SDK 校验原厂指令和已知跳转，例如视频慢门使用 `z72_property_reader_ready()`。 |

用 `static const struct z72_inline_site` 声明 Hook，指定 `.site`、`.original` 和 `.continuation`。从 v0.49.0 起可省略 `.island`，旧声明中的该字段会被忽略。构建检查覆盖能从 LLVM IR 识别的固定地址读取。动态地址、汇编中的访存和机身实际指令仍需单独核对。

原厂逐段切换代码映射时，入口跳出后，跳板所在段可能在下一次取指前切换。SDK 在重映射区外的 `0x0FF00000` 建立 4 KiB 固定页。卡载引导器和主模块共用 512 个跳板槽位，相同回调目标复用同一槽位。SDK 在两颗主引擎核上核对映射后才改写入口。恢复入口后保留跳板，供已跳出的调用继续执行。模块重新加载时重新核对并按需建立映射。 [SDK 实现](../extensions/sdk/core/inline_call.c)

## English

Starting with v0.33.1, the main module build checks active hooks using Clang LLVM IR with the same definitions and include paths as the compiler. A conflict stops the build before it writes a BIN and identifies the address and source files. [Build entry point](../extensions/build_modules.py) · [Checker](../extensions/tools/inline_hooks.py)

| Error | What to check |
| --- | --- |
| `Inline hook overlap` | Reserve eight bytes per site, four for the branch and four for checking the next instructions. For a shared site, let the SDK install one hook and dispatch callbacks. |
| `invalid site` | Align the site to two bytes and keep all eight bytes inside the main processor’s code cache at `0x10000000–0x108FFFFF`. |
| `reads patched code` | Check the reader and hook owner named in the error. For shared entries, use an SDK check that recognizes both stock instructions and the expected redirect, as movie slow shutter does with `z72_property_reader_ready()`. |

Declare hooks as `static const struct z72_inline_site` with `.site`, `.original` and `.continuation`. Starting with v0.49.0, you can omit `.island`. The SDK ignores that field in existing declarations. The checker detects fixed-address reads it can identify in LLVM IR. Review computed addresses, assembly memory accesses and the instructions on the camera separately.

The firmware remaps code one section at a time. A section can change after a branch executes but before the processor fetches the next instruction. The SDK maps a fixed 4 KiB page at `0x0FF00000` outside that range. The card loader and main module share 512 branch slots and reuse a slot for calls to the same target. The SDK checks the mapping on both cores of the main processor before modifying a site. It retains slots after restoring a site so calls already in flight can finish. When modules reload, the SDK checks the mapping and recreates it as needed. [SDK implementation](../extensions/sdk/core/inline_call.c)
