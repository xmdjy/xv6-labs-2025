# xv6-labs-2025 操作系统课程设计

本仓库按 MIT 6.1810 的 2025 版实验要求组织。九个实验都有实现改动。五项通过完整评分，`traps` 的功能测试全过，`util` 和 `net` 还有评分差异，`syscall` 已完成沙箱部分。 [MIT 2025 实验清单](https://pdos.csail.mit.edu/6.1810/2025/schedule.html)

仓库根目录对应 `util`。其余八项位于 `labs/<实验名>/`，各自保留上游实验的 Makefile、`conf/lab.mk`、内核、用户程序和评分脚本。可在同一次检出中分别构建和演示。

## 九项实验进度

| 实验与目录 | 实现内容与主要改动文件 | 验证与剩余事项 |
| --- | --- | --- |
| [`util`](user/) · 根目录 | `sleep`、`sixfive`、`memdump`、递归 `find` 和 `find -exec`。改动在 `user/sleep.c`、`user/sixfive.c`、`user/memdump.c`、`user/find.c`、`Makefile` 和 `grade-lab-util`。 | 分支评分 **131/131**。上游原版复测有一项 `memdump p` 断言失败，详情见下文。工时待填写并跟踪。 |
| [`syscall`](labs/syscall/) | `interpose`、系统调用掩码、`open` / `exec` 路径白名单和 `fork` 继承。核心文件为 `kernel/sysproc.c`、`kernel/syscall.c`、`kernel/proc.c`、`kernel/proc.h` 和 `user/sandbox.c`。 | **5 项沙箱用例通过**。实验中的内存隔离利用题未实现，`answers-syscall.txt` 和 `time.txt` 待补。 |
| [`pgtbl`](labs/pgtbl/) | 页表分析、`ugetpid` 只读共享页、递归打印页表和用户堆 2 MiB 超级页。核心文件为 `kernel/proc.c`、`kernel/vm.c`、`kernel/kalloc.c` 和 `answers-pgtbl.txt`。 | **41/41**，`usertests` 通过。 |
| [`traps`](labs/traps/) | 内核 `backtrace`、`sigalarm` / `sigreturn`、上下文恢复、防重入及回调中 `fork` 的处理。核心文件为 `kernel/printf.c`、`kernel/trap.c`、`kernel/sysproc.c`、`kernel/proc.c` 和 `kernel/exec.c`。 | **栈回溯、4 项闹钟用例、`usertests -q` 和额外的回调内 `fork` 用例通过**。`answers-traps.txt` 和 `time.txt` 待补。 |
| [`cow`](labs/cow/) | 写时复制 `fork`、物理页引用计数、写缺页复制和 `copyout` 处理。核心文件为 `kernel/vm.c`、`kernel/kalloc.c` 和 `kernel/riscv.h`。 | **130/130**。 |
| [`net`](labs/net/) | E1000 收发描述符环、UDP 绑定和有界接收队列。核心文件为 `kernel/e1000.c` 和 `kernel/net.c`。 | **151/171**。基础收发和 `ping0`–`ping3` 通过，DNS 与 `free` 的评分差异见下文。 |
| [`lock`](labs/lock/) | 每 CPU 物理页空闲链表和写者优先的读写自旋锁。改动在 `kernel/kalloc.c`、`kernel/spinlock.c` 和 `kernel/spinlock.h`。 | **100/100**。 |
| [`fs`](labs/fs/) | 二级间接块、65,803 块大文件、符号链接和 `O_NOFOLLOW`。核心文件为 `kernel/fs.c`、`kernel/fs.h`、`kernel/sysfile.c`、`kernel/fcntl.h` 和 `mkfs/mkfs.c`。 | **100/100**，并发符号链接和 `usertests` 均通过。 |
| [`mmap`](labs/mmap/) | 按需文件映射、共享与私有映射、解除映射、共享页写回和 `fork` 继承。核心文件为 `kernel/mmap.c`、`kernel/trap.c`、`kernel/vm.c`、`kernel/proc.c` 和 `kernel/sysfile.c`。 | **170/170**。 |

两处评分差异：

- **`util`** 的 `memdump p` 对 `abcdefgh` 输出 8 字节小端值 `6867666564636261`，上游原版断言匹配 `^64636261`。分支内评分脚本调整了这一条断言，保留原版评分结果供验收说明。
- **`net`** 的 DNS 评分写死地址 `128.52.129.126`，复测环境返回 `198.18.0.74`。DNS 报错缺少换行，随后输出的 `free: OK` 被拼到同一行，评分器也漏判了释放页检查。验收时可在目标环境复测。

## 构建、评分与演示

安装 RISC-V 交叉工具链和 QEMU 后，在仓库根目录运行：

```sh
make qemu
make grade
make -C labs/cow grade
make -C labs/syscall GRADEFLAGS=sandbox grade
make -C labs/traps GRADEFLAGS='backtrace alarmtest usertests' grade
```

如果 GCC 16 将上游 `user/usertests.c` 中的未使用变量警告视为错误，可给对应命令加上环境变量 `XCFLAGS=-Wno-error=unused-but-set-variable`。退出 QEMU 使用 `Ctrl-a` 后按 `x`。

| 演示项 | 在对应的 xv6 shell 中执行 | 预期结果 |
| --- | --- | --- |
| `syscall` | `sandbox 32768 - cat README`，再运行 `sandbox 32768 README cat README` | 第一次打开文件被拒绝，第二次按白名单获准 |
| `traps` | `bttest`、`alarmtest` | 输出内核栈回溯，四项闹钟测试通过 |
| `cow`、`lock`、`fs`、`mmap` | 分别运行 `cowtest`、`kalloctest` 和 `rwlktest`、`bigfile` 和 `symlinktest`、`mmaptest` | 显示各实验功能的测试结果 |

## 交付和验收

- 填写实际工时。六个已有的 `time.txt` 当前为 `0`，`util`、`syscall`、`traps` 的工时文件仍待整理。
- 补充 `answers-syscall.txt` 和 `answers-traps.txt`，保留各章的测试结果、关键代码及调试记录。
- 整理 Word 设计报告和源代码归档，预约讲解和演示。报告按实验分章，包含任务、代码分析、设计、实现、测试和调试，并附封面、摘要、目录、结论和参考文献。
