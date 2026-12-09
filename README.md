# Lab6：进程调度

第6组的 RISC-V ucore Lab6 材料。默认调度策略为 Stride，包含 RR、FIFO、预测 SJF 与教学版 CFS。

## 材料入口

- [实验报告](report/report.md)：用户修改后的定稿，图片使用仓库内相对路径。
- [提示词与迭代记录](report/prompt.md)：用户修改后的定稿，仅调整入库后的附件路径。
- [实验源码](code/)：包含前序依赖、五种调度策略及验证脚本。
- [测试证据](report/evidence/)：原始日志、环境和相关源码快照。

| 成员 | 学号 | 分工 |
|---|---|---|
| 董朝阳 | 2411870 | 依赖迁移、调度框架、集成与验证 |
| 张旭 | 2411292 | RR、FIFO、预测 SJF |
| 王炳環 | 2412219 | Stride、教学版 CFS |

## 编译与验证

在已安装 RISC-V 交叉编译器、QEMU、Make、Python 3 和 bc 的 Linux/Ubuntu WSL2 中运行：

```bash
cd code
make clean
make -j4
make qemu
make grade
python3 tools/verify_lab6.py
python3 tools/verify_challenges.py
```

切换算法先 `make clean`，再执行 `make SCHED=rr`；可选值为 `stride`、`rr`、`fifo`、`sjf`、`cfs`。正式默认 Stride，补充脚本只在临时副本延长 priority 观察门限。

已记录官方评分60/60；RR/Stride补充验证通过；CFS用户进程回归通过。FIFO/SJF的原版waitkill无限循环场景为非抢占饥饿，测试以8秒有界超时记录，不称为通过。CFS为单核教学实现；受控tick对照不是墙钟性能基准。

报告图片与原始日志已随仓库提交。离线查看时请保留整个 `report/` 目录，不要只下载一个 Markdown 文件。代码沿用本仓库 Lab5 分支中的前序实现；本机工具链兼容性与改动详见报告。
