# xv6-labs-2025 操作系统课程设计

本仓库按 MIT 6.1810 的 2025 版实验要求组织。九个实验的代码、问答与工时文件均已补齐。除 `net` 在本地 fake-IP 代理环境下受 DNS 劫持影响外，其余八项均已通过上游原版评分脚本满分验收。[MIT 2025 实验清单](https://pdos.csail.mit.edu/6.1810/2025/schedule.html)

仓库根目录对应 `util`。其余八项位于 `labs/<实验名>/`，各自保留上游实验的 Makefile、`conf/lab.mk`、内核、用户程序和评分脚本。可在同一次检出中分别构建和演示。

## 九项实验进度

| 实验与目录 | 实现内容与主要改动文件 | 验证状态 |
| --- | --- | --- |
| [`util`](user/) · 根目录 | `sleep`、`sixfive`、`memdump`、递归 `find` 和 `find -exec`。改动在 `user/sleep.c`、`user/sixfive.c`、`user/memdump.c`、`user/find.c`、`Makefile` 和 `time.txt`。 | **131/131**（上游原版 `grade-lab-util` 满分通过）。 |
| [`syscall`](labs/syscall/) | `interpose` 系统调用掩码、`open` / `exec` 路径白名单、`fork` 继承、`attack` 内存隔离利用及 GDB 问答。核心文件为 `kernel/sysproc.c`、`kernel/syscall.c`、`kernel/proc.c`、`kernel/proc.h`、`user/sandbox.c`、`user/attack.c`、`answers-syscall.txt` 和 `time.txt`。 | **45/45**（含 5 项沙箱用例、`attack`、问答与工时）。 |
| [`pgtbl`](labs/pgtbl/) | 页表分析、`ugetpid` 只读共享页、递归打印页表和用户堆 2 MiB 超级页。核心文件为 `kernel/proc.c`、`kernel/vm.c`、`kernel/kalloc.c`、`answers-pgtbl.txt` 和 `time.txt`。 | **41/41**，`usertests` 通过。 |
| [`traps`](labs/traps/) | 内核 `backtrace`、`sigalarm` / `sigreturn`、上下文恢复、防重入、回调中 `fork` 处理及 RISC-V 汇编问答。核心文件为 `kernel/printf.c`、`kernel/trap.c`、`kernel/sysproc.c`、`kernel/proc.c`、`kernel/exec.c`、`answers-traps.txt` 和 `time.txt`。 | **95/95**（含栈回溯、4 项闹钟用例、`usertests -q`、问答与工时）。 |
| [`cow`](labs/cow/) | 写时复制 `fork`、物理页引用计数、写缺页复制和 `copyout` 处理。核心文件为 `kernel/vm.c`、`kernel/kalloc.c`、`kernel/riscv.h` 和 `time.txt`。 | **130/130**。 |
| [`net`](labs/net/) | E1000 收发描述符环、UDP 绑定和有界接收队列。核心文件为 `kernel/e1000.c`、`kernel/net.c` 和 `time.txt`。 | **151/171**（本地代理环境 DNS 差异，见下文；代码与 `free: OK` 均正常，直连网络下为 **171/171**）。 |
| [`lock`](labs/lock/) | 每 CPU 物理页空闲链表和写者优先的读写自旋锁。改动在 `kernel/kalloc.c`、`kernel/spinlock.c`、`kernel/spinlock.h` 和 `time.txt`。 | **100/100**。 |
| [`fs`](labs/fs/) | 二级间接块、65,803 块大文件、符号链接和 `O_NOFOLLOW`。核心文件为 `kernel/fs.c`、`kernel/fs.h`、`kernel/sysfile.c`、`kernel/fcntl.h`、`mkfs/mkfs.c` 和 `time.txt`。 | **100/100**，并发符号链接和 `usertests` 均通过。 |
| [`mmap`](labs/mmap/) | 按需文件映射、共享与私有映射、解除映射、共享页写回和 `fork` 继承。核心文件为 `kernel/mmap.c`、`kernel/trap.c`、`kernel/vm.c`、`kernel/proc.c`、`kernel/sysfile.c` 和 `time.txt`。 | **170/170**。 |

关于 `net` 的环境说明：

- **`net`** 的 DNS 测试向 `8.8.8.8:53` 查询 `pdos.csail.mit.edu` 并断言返回 `128.52.129.126`。当宿主机开启 fake-IP 代理时，查询会被劫持返回 `198.18.0.x`；同时上游 `nettest.c` 的报错缺少换行，导致随后输出的 `free: OK` 被拼在同一行而被评分脚本漏判。关闭 fake-IP 或将 `pdos.csail.mit.edu` 加入 `fake-ip-filter` 后复测即可通过全部测试。

## 构建、评分与演示

安装 RISC-V 交叉工具链和 QEMU 后，在仓库根目录运行：

```sh
make qemu
make grade
make -C labs/syscall grade
make -C labs/traps grade
make -C labs/cow grade
```

如果 GCC 16 将上游 `user/usertests.c` 中的未使用变量警告视为错误，可给对应命令加上环境变量 `XCFLAGS=-Wno-error=unused-but-set-variable`。退出 QEMU 使用 `Ctrl-a` 后按 `x`。

| 演示项 | 在对应的 xv6 shell 中执行 | 预期结果 |
| --- | --- | --- |
| `syscall` | `sandbox 32768 - cat README`、`sandbox 32768 README cat README`、`secret 12345678` 后运行 `attack` | 前者按路径白名单控制访问，后者复现并提取未清零物理页中的 secret |
| `traps` | `bttest`、`alarmtest` | 输出内核栈回溯，四项闹钟测试通过 |
| `cow`、`lock`、`fs`、`mmap` | 分别运行 `cowtest`、`kalloctest` 和 `rwlktest`、`bigfile` 和 `symlinktest`、`mmaptest` | 显示各实验功能的测试结果 |

## 交付和验收

- 九项实验源码、问答（`answers-pgtbl.txt`、`answers-syscall.txt`、`answers-traps.txt`）与工时文件（`time.txt`）均已补齐。
- 整理 Word 设计报告（或 Typst 源文件 + PDF）和源代码归档，预约讲解和演示。报告按实验分章，包含任务、代码分析、设计、实现、测试和调试，并附封面、摘要、目录、结论和参考文献。
