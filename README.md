# Lab6：进程调度

第 6 组的 RISC-V ucore Lab6 实现。本分支先提交代码，实验报告另行提交。

| 成员 | 负责模块 |
| --- | --- |
| 2411870－董朝阳 | 前序依赖迁移、进程初始化、时钟中断与调度框架 |
| 2411292－张旭 | Round Robin 调度 |
| 2412219－王炳環 | Stride Scheduling 调度 |

完整源码位于 code/。保留 Lab5 的 COW、进程生命周期及 SLOB 回收实现，新增 RR 和基于斜堆的 Stride；默认运行 Stride 和 priority 用户程序。
前序实现来源为本仓库 lab5 提交 ca6ee53565dc3ef8839d3146dce4fd502bd5764c。

## 运行

在 Linux/Ubuntu WSL2 中执行：

```bash
cd code
make -j2
make qemu
make grade
python3 tools/verify_lab6.py
```

需要 riscv64-unknown-elf-gcc、qemu-system-riscv64、Make、Python 3 和 bc。
调试器优先使用 riscv64-unknown-elf-gdb，否则使用 gdb-multiarch。
已针对 GCC 14.2、QEMU 10.2.1/OpenSBI 1.8 修复指令集选项、内核入口、启动分页过渡和非叶页表项保留位。旧分支关于只能使用 QEMU 4.1.1 的说明不适用于本实现。

切换 RR（编译宏变化时先清理）：

```bash
make clean
make DEFS+=-DLAB6_USE_RR
make qemu
```

恢复默认 Stride：make clean 后重新 make。

## 验证

2026-11-27 集成测试：官方 make grade 为 60/60，调度边界、forktest、waitkill 均通过。
补充测试在临时副本中将 priority 的全局退出阈值从 2000 改为 10000，Stride 整数化结果为 1 2 3 4 5，RR 为 1 1 1 1 1。
正式 priority.c 保留原始阈值；短窗口输出可能有偏差，循环计数不等同于精确 CPU 时间。

工具 tools/verify_lab6.py 可复现补充测试，并将日志写入 code/logs/。
实现面向单核教学模型；Stride 的模差比较要求有效进度差落在半个模空间内，未实现任意长期睡眠的归一化补偿或多核负载均衡。

源码通过 AI 协作完成，Lab6 注释按小组模块责任分配，Lab5 原有作者注释保留。
