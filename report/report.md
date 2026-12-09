# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 6：进程调度——调度框架、Round Robin 与 Stride Scheduling |
| **小组成员** | 2411870－董朝阳、2411292－张旭、2412219－王炳環 |
| **完成日期** | 基础实验：2026-11-27；Challenge 补充验证：2026-12-08 |
| **实验平台** | RISC-V 64 位 ucore，Ubuntu WSL2，QEMU virt 单核环境 |
| **最终结果** | 编译成功；官方评分 60/60；RR、Stride 与教学版 CFS 回归通过；FIFO/SJF 已实现并完成定量对照 |
| **前序代码来源** | `EtherealWish/os-group6` 仓库的 `lab5` 分支，提交 `ca6ee53565dc3ef8839d3146dce4fd502bd5764c` |

### 小组分工

**代码与验证分工：**

| 成员 | 负责的练习/模块 | 主要文件与验证任务 |
|------|----------------|--------------------|
| 2411870－董朝阳 | 功能模块一：前序依赖迁移、调度框架准备、代码更新与理解 | 内存管理、COW、进程管理及陷入处理迁移；`alloc_proc()`、`interrupt_handler()`、`schedule()`；构建启动兼容与集成评分；Challenge 对照与集成验证 |
| 2411292－张旭 | 功能模块二：Round Robin 调度 | `kern/schedule/default_sched.c`；五个 RR 接口；队列顺序、时间片与等份额测试；FIFO/SJF 扩展 |
| 2412219－王炳環 | 功能模块三：Stride Scheduling 调度 | `kern/schedule/default_sched_stride.c`；斜堆、比较器、步长更新、回绕与优先级比例测试；教学版 CFS 扩展 |



## 一、实验目的

1. 理解操作系统如何在多个可运行进程之间分配处理器，区分进程状态管理、调度策略和实际上下文切换。
2. 理解 ucore 的调度类接口，掌握通过函数指针将公共调度流程与具体算法分离的方法。
3. 实现基于双向链表和时间片的 Round Robin 调度，理解入队、出队、选择和时钟节拍的配合关系。
4. 实现基于斜堆的 Stride Scheduling，理解优先级、步长与长期 CPU 份额之间的关系，并处理零优先级和无符号回绕。
5. 将已完成的 Lab2～Lab5 功能迁移到 Lab6，保证物理内存、虚拟内存、进程生命周期、系统调用和中断处理共同工作。
6. 学习用明确的接口约束和测试条件约束模块实现，用编译结果、QEMU 输出、GDB 现场和回归测试验证实现结果。

本实验的目标不仅是得到 `60/60`，还要能够解释：时钟中断为何不直接决定下一个进程，运行队列为何不包含正在执行的普通进程，以及 Stride 为何在稳定负载下接近按权重分配处理器。



## 二、实验环境

### 2.1 运行环境与工具链

| 项目 | 实际环境 |
|------|----------|
| 宿主机 | Windows，使用 VS Code 编辑文件，终端通过 `wsl -d Ubuntu` 进入 Ubuntu |
| Ubuntu | Ubuntu 26.04.1 LTS |
| WSL 内核 | `6.18.33.2-microsoft-standard-WSL2` |
| 交叉编译器 | `riscv64-unknown-elf-gcc (14.2.0+19) 14.2.0` |
| QEMU | 10.2.1，`qemu-system-riscv64 -machine virt` |
| 固件 | 实际启动输出为 OpenSBI v1.8，SBI Runtime 3.0 |
| 调试器 | `gdb-multiarch` 17.1；未找到 `riscv64-unknown-elf-gdb` 时自动使用前者 |
| GNU Make / Python | Make 4.4.1 / Python 3.14.4 |
| 架构参数 | `-march=rv64gc_zicsr_zifencei -mabi=lp64d` |

### 2.2 AI 编程工具

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|-------------|----------|------|
| 2411870－董朝阳 | Claude | Claude Haiku 5.5 | 对应框架与迁移责任模块 |
| 2411292－张旭 | GPT-6 Astra | GPT-6 Astra | 对应 RR 责任模块 |
| 2412219－王炳環 | GPT-6.2 sol | GPT-6.2 sol | 对应 Stride 责任模块 |

### 2.3 环境检查与首次编译

最初在 Windows PowerShell 中执行交叉编译器和 QEMU 命令，出现 `CommandNotFoundException`。该问题说明当前 shell 的环境不对，并不意味着 Lab6 算法本身有错。

![图1 Windows PowerShell 中无法找到实验工具](images/01-powershell.png)

**图1：原始截图。** 交叉编译器、QEMU 和 make 在 Windows 终端中未找到，随后改用已经存在的 Ubuntu WSL2。

进入 Ubuntu 后，使用 `command -v` 检查工具。截图中可以看到 GCC、QEMU、make、Python 和 bc 的路径；后续另行确认 `/usr/bin/gdb-multiarch` 可用。

![图2 Ubuntu WSL 中的工具检查](images/02-wsl.png)

**图2：原始截图。** 当时所在目录只有 `lab6_new` 子目录，还需要进入该目录才能使用 Makefile。

初始骨架编译停在 `trap.c`：`interrupt_handler()` 和 `exception_handler()` 没有实现。该结果与要求中的“补回前序实验代码”一致，处理方式应是迁移完整依赖，而不是添加空函数或关闭编译检查。

![图3 初始骨架缺失中断与异常处理函数](images/03-initial-build.png)

**图3：原始截图。** 初始编译错误为后续迁移工作提供了直接证据。



## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab5 已经解决了“用户进程如何创建、运行、陷入内核和退出”的问题；Lab6 在此基础上解决“多个进程同时可运行时，下一次应让谁占用 CPU、运行多久”的问题。

这里需要区分三个层次：

1. **状态管理：** `wakeup_proc()` 将睡眠等非可运行状态的进程置为 `PROC_RUNNABLE`；退出进程成为 `PROC_ZOMBIE`。
2. **策略选择：** RR 根据链表先后顺序选择，Stride 根据累计 stride 选择；两者都通过 `sched_class` 暴露相同接口。
3. **执行切换：** `schedule()` 组织调度过程，最终由 `proc_run()` 切换当前进程和地址空间，由 `switch_to()` 保存、恢复上下文。

因此，更换调度算法不应重写进程退出、等待、系统调用和底层汇编切换。实验的核心是建立稳定的公共接口，让不同策略接入同一个调度流程。

### 3.2 功能的逐步实现

| 顺序 | 工作 | 为什么必须在此阶段完成 |
|------|------|------------------------|
| 1 | 备份 Lab6 原目录，读取 Lab5 分支 | 避免覆盖既有材料，确定迁移来源与可回退基线 |
| 2 | 补齐内存、COW、进程、陷入、系统调用和汇编依赖 | 调度器必须依赖可以正确创建、执行、退出的进程 |
| 3 | 初始化新增 PCB 字段，接入时钟节拍 | 防止未初始化队列节点和时间片破坏调度状态 |
| 4 | 将 `schedule()` 改为调用调度类 | 让公共调度过程不依赖某一种算法的数据结构 |
| 5 | 实现 RR | 先建立易观察的时间片轮转基线 |
| 6 | 实现 Stride 并设为默认策略 | 验证同一接口能承载按优先级分配的策略 |
| 7 | 编译、启动、官方评分与补充测试 | 分别覆盖工具链、内核集成、接口正确性与长期行为 |

迁移采用“保留 Lab6 框架、补回前序实现”的方式，而不是直接用 Lab5 整个目录覆盖 Lab6。尤其需要保留 `proc_struct` 新增字段、Lab6 系统调用号、`sched_class`、两种调度器文件和 Lab6 评分工具。

### 3.3 调度流程图

![图4 调度框架与时钟驱动流程](images/04-flow.png)

**图4：RR / Stride 调度路径示意图。** 时间片耗尽只设置请求标志，返回用户态前的陷入处理路径再调用 `schedule()`；阻塞、退出和主动让出也可以触发调度。FIFO/SJF 的时钟回调不请求时间片抢占；CFS 的记账和抢占条件见4.7节。

`need_resched` 是重新调度请求，而不是“现在已完成进程切换”的标志。对于本实验，内核中发生时钟中断并不意味着立即在任意内核位置抢占；普通用户进程通常在返回用户态前检查该标志。

### 3.4 调度框架的关键代码

以下直接摘录实验源码；为突出接口，结构体省略原有说明注释和未启用的多核接口注释。具体算法实现放在第四章，公共 `schedule()` 完整代码见4.2.4节。

**文件：`kern/schedule/sched.h`。** 五个函数指针统一定义了策略必须提供的操作，框架因此可以在不重写上下文切换的情况下绑定不同算法。


```c
struct sched_class {
    const char *name;
    void (*init)(struct run_queue *rq);
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);
    struct proc_struct *(*pick_next)(struct run_queue *rq);
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);
};

struct run_queue {
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    uint64_t min_vruntime;
    skew_heap_entry_t *lab6_run_pool;
};
```

`run_list` 用于链表策略，`lab6_run_pool` 用于 Stride 斜堆，`min_vruntime` 是教学版 CFS 的公平性基线。不同策略按需使用这些字段，运行队列不包含已被选中并出队的普通当前进程。

**文件：`kern/schedule/sched.c`，初始化入口：**


```c
void sched_init(void)
{
    //lab6 challenge integration 2411870: optional deterministic policy tests.
#ifdef LAB6_CHALLENGE_TEST
    extern void test_lab6_challenges(void);
    test_lab6_challenges();
#endif
    list_init(&timer_list);

#if (defined(LAB6_USE_RR) + defined(LAB6_USE_FIFO) + defined(LAB6_USE_SJF) + defined(LAB6_USE_CFS)) > 1
#error Select exactly one scheduling policy
#endif
#if defined(LAB6_USE_FIFO)
    sched_class = &fifo_sched_class;
#elif defined(LAB6_USE_SJF)
    sched_class = &sjf_sched_class;
#elif defined(LAB6_USE_CFS)
    sched_class = &cfs_sched_class;
#elif defined(LAB6_USE_RR)
    sched_class = &default_sched_class;
#else
    sched_class = &stride_sched_class;
#endif

    rq = &__rq;
    rq->max_time_slice = MAX_TIME_SLICE;
    sched_class->init(rq);

    cprintf("sched class: %s\n", sched_class->name);
}
```

编译选项决定绑定哪张函数表；默认分支仍是 Stride。`LAB6_CHALLENGE_TEST` 只在专用验证构建中启用受控测试，普通构建不会执行该测试入口。队列必须在进程创建和唤醒前初始化。

## 四、实验内容与实现

### 4.1 提示词设计与任务拆解

```text
请把 Lab6 作为“机制—策略—验证”的完整系统任务处理：先画出从时钟中断、
need_resched、陷入返回到 schedule/proc_run/switch_to 的调用链，明确哪些函数
改变进程状态，哪些函数改变运行队列，哪些函数真正切换地址空间和寄存器。

迁移 Lab5 前先列出接口差异与依赖闭包，解释为什么 COW、用户态写回、SLOB
回收、RV64 系统调用参数和新调度字段必须共同检查。随后实现 RR 与 Stride，
再通过同一个 sched_class 接口增加 FIFO、预测 SJF 和教学版 CFS。

对每个策略写出队列成员不变量、选择时刻、抢占条件、平局规则和边界输入。
给出能使错误实现失败的反例，而不是只运行普通样例。测试需要区分：
接口断言、内核启动、真实用户进程回归、固定工作负载的定量对照。

最后解释为什么“公平份额”“平均等待时间”和“首次响应”不能用同一个
指标替代；说明时长估计误差、输出开销、任务到达顺序和非抢占行为如何
改变结论。保存完整日志，使每个结果都能回到具体代码、命令和输入。
```

### 4.2 功能模块一：调度框架准备、代码更新与理解

**负责人：2411870 董朝阳**

#### 4.2.1 模块功能描述与 spec

主要函数包括：

```c
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);
void sched_init(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
```

**输入与依赖：** Lab6 的 `proc.h`、`sched.h`、链表与斜堆接口，Lab5 已完成的进程和内存功能。

**功能约束：**

- 保留 Lab5 已有的 PCB 初始化、地址空间管理和退出回收逻辑，补全新增调度字段。
- 新进程只初始化节点，不在 `alloc_proc()` 中提前入队。
- 时钟分支继续设置下一次事件并增加 `ticks`，在 `current != NULL` 时调用统一节拍接口。
- 普通运行进程在被选择后出队；下次调度时若仍可运行，再由公共框架入队。
- `idleproc` 不进入普通运行队列；没有可运行进程时以它作为保底。
- 入队、出队和进程切换过程保持现有单核中断保护，不删除前序系统调用和异常处理。

**验收：** 完成构建、内存自检和用户进程退出；两种调度器均能经同一框架工作；`forktest`、`waitkill` 结束后内存计数恢复。

#### 4.2.2 调度框架提示词

```text
请审查 Lab5 到 Lab6 的迁移边界，先建立 proc、trap、vmm/pmm、syscall、
汇编入口和调度类之间的依赖表，再提交最小必要改动。保留 Lab6 的接口与
测试约定，不使用 Lab5 目录整体覆盖，也不通过空函数绕过前序依赖。

请回答并落实以下约束：
1. PROC_RUNNABLE 同时涵盖运行和就绪时，如何联合 current、proc->rq 和
   run_link 判断进程是否在队列中？为什么 alloc_proc 只能初始化节点？
2. 时钟处理只置 need_resched，调度点再切换，这与内核任意位置抢占有何
   不同？说明当前进程睡眠、退出、主动 yield、时间片耗尽的四条路径。
3. schedule 为什么必须在关中断区间内完成清标志、当前进程入队、
   pick_next、dequeue 与切换？解释恢复中断的代码在哪个进程中继续执行。
4. idleproc 为什么不能作为普通候选者入队？空队列回退时如何维持 runs？
5. 若 COW 页复制、copy_to_user 或 SLOB 释放仍使用不兼容的旧接口，
   为什么可能出现“调度单测通过而 forktest 失败”？给出定位顺序。

实现后检查 PCB 的所有新增字段、时钟转发和调度类绑定，逐项记录修改原因。
用本机 GCC/QEMU 编译启动，保留入口、页表或回收失败的现场；通过官方评分
与 fork/wait/kill 回归。标记框架责任人为 2411870，保留原 Lab5 作者注释。
```

#### 4.2.3 PCB 初始化与时钟处理

`alloc_proc()` 使用 `memset` 清零 PCB，设置初始状态、PID 和页目录后，再初始化 Lab6 字段。链表空节点必须由 `list_init()` 构造为自环，不能把“内存全零”误认为“合法空链表”。斜堆节点通过 `skew_heap_init()` 将父、左、右指针清空。

**PCB 调度字段初始化：**

```c
proc->rq = NULL;
list_init(&proc->run_link);
proc->time_slice = 0;
skew_heap_init(&proc->lab6_run_pool);
proc->lab6_stride = 0;
proc->lab6_priority = 1;
proc->sched_burst_estimate = 5;
```

`sched_vruntime` 和 `sched_burst_ticks` 由前面的 PCB 清零初始化置为0。

`MAX_TIME_SLICE=5` 表示五个 tick，而非五毫秒。

本机启动日志显示定时器频率为 10 MHz，`clock.c` 每次增加 100000 个计数，名义 tick 间隔为 10 ms。因此五个 tick 对应约 50 ms 的名义时间片；虚拟机运行、SBI 调用和处理延迟会影响实际墙钟时间。

**文件：`kern/trap/trap.c`，时钟中断分支：**


```c
case IRQ_S_TIMER:
        clock_set_next_event();
        ticks++;
        if (current != NULL) {
            sched_class_proc_tick(current);
        }
        break;
```

该分支安排下一次时钟事件并累计 ticks，然后转发给调度框架；此处不直接选择下一个进程。

**文件：`kern/schedule/sched.c`，节拍转发函数：**


```c
void sched_class_proc_tick(struct proc_struct *proc)
{
    if (proc != idleproc)
    {
        sched_class->proc_tick(rq, proc);
    }
    else
    {
        proc->need_resched = 1;
    }
}
```

普通进程由当前策略处理节拍；idle 直接设置调度请求，由空闲循环检查。请求标志与真正的进程切换是两个不同步骤。

#### 4.2.4 调度类与运行队列分析

| `sched_class` 接口 | 作用 | 主要调用时机 |
|-------------------|------|--------------|
| `init(rq)` | 初始化算法需要的运行队列 | `sched_init()` |
| `enqueue(rq, proc)` | 将可运行进程加入策略队列 | 唤醒或当前进程重新参加调度 |
| `dequeue(rq, proc)` | 将已选进程从等待队列移除 | `pick_next()` 返回之后 |
| `pick_next(rq)` | 返回候选进程，空队列返回 NULL | 每次 `schedule()` |
| `proc_tick(rq, proc)` | 消耗时间片并设置重新调度请求 | 时钟中断转交节拍时 |

函数指针表使框架只依赖操作语义，不依赖具体队列结构。RR 的“选择队首”和 Stride 的“选择最小 stride”可以共享调用位置，减少修改算法时对进程管理代码的影响。

**与 Lab5 的运行队列比较：** 本次迁移来源的 Lab5 `sched.h` 没有独立的 `struct run_queue`；旧 `schedule()` 直接遍历 `proc_list`。Lab6 新增 `run_queue`，包含 `run_list`、`proc_num`、`max_time_slice` 和 `lab6_run_pool`。不能笼统地把这份 Lab5 描述成已经有同名队列结构。Lab6 同时提供链表和斜堆字段，是为了支持不同算法，不表示同一进程必须同时挂在两种容器中。

**三个核心函数的变化：**

- `sched_init()` 新增了调度类绑定、时间片配置和队列初始化。本实现默认选择 Stride，定义 `LAB6_USE_RR` 时选择 RR。
- `wakeup_proc()` 不仅设置 `PROC_RUNNABLE` 和清理等待原因，还将非当前的被唤醒进程交给调度类入队。重复唤醒可运行进程时给出警告，避免重复插入。
- `schedule()` 从遍历全局进程表变为调用 `enqueue → pick_next → dequeue`。退出和睡眠进程不会再次入队，因此进程状态直接影响下一轮竞争资格。

**初始化顺序：** `kern_init()` 先建立基础内存与异常环境，执行 `vmm_init()`，再调用 `sched_init()`，随后 `proc_init()` 创建 idle/init 进程。先初始化调度队列，后创建会被唤醒入队的进程，避免使用尚未准备好的队列。

**公共调度路径：**

```c
void schedule(void)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    current->need_resched = 0;
    if (sched_class == &sjf_sched_class && current != idleproc)
        sjf_finish_burst(current);
    if (current->state == PROC_RUNNABLE) {
        sched_class_enqueue(current);
    }
    struct proc_struct *next = sched_class_pick_next();
    if (next != NULL) {
        sched_class_dequeue(next);
    } else {
        next = idleproc;
    }
    next->runs++;
    if (next != current) {
        proc_run(next);
    }
    local_intr_restore(intr_flag);
}
```

公共路径恢复原中断状态；SJF 另在调度边界更新 burst 估计。

#### 4.2.5 进程状态与切换理解

`PROC_RUNNABLE` 在该教学内核中同时覆盖“正在运行”和“可以运行”，不存在另一个独立的 `PROC_RUNNING` 枚举。因此要结合 `current` 与队列成员关系判断：当前执行的普通进程通常已经出队，其他可运行进程等待在队列中。

`proc_run()` 切换 `current` 和页表，再调用 `switch_to()`。上下文切换保存的是 `ra`、`sp` 和 `s0`～`s11` 等被调用者保存寄存器；陷入帧保存的是中断/异常边界所需的寄存器与特权状态。两者用途不同，不能用一个替代另一个。旧进程再次获得 CPU 后，会从原来 `switch_to()` 的调用点继续执行；新进程则通过预设上下文进入 `forkret`，走陷入返回路径。

#### 4.2.6 实现迭代过程与真实问题

这里按可区分的工程阶段记录六轮问题定位，不把每次工具调用计为一次独立提示词迭代。

| 阶段 | 实际现象 | 原因与修复 | 验证方式 |
|------|----------|------------|----------|
| 1：补全依赖 | 初始 `trap.c` 报两个处理函数未声明 | 骨架缺少前序实现；迁移 Lab5 中断、异常、进程、COW 及汇编依赖 | 编译推进到后续源文件 |
| 2：编译兼容 | `current`/`do_exit` 未声明；`kva2page` 参数类型不匹配；`fence.i` 不被识别 | 补显式 `proc.h`；使用正确指针类型；显式声明 Zicsr/Zifencei 架构选项 | 最终链接生成 `bin/kernel` 与 `bin/ucore.img` |
| 3：固件入口 | OpenSBI 输出的 Next Address 为 0，内核没有启动 | 原 `-device loader` 未向当前固件传递下一阶段入口；改为 `-kernel` | 入口变为 `0x80200000` |
| 4：分页切换 | 有正确入口仍未进入内核输出 | 开启 satp 后当前物理 PC 不在映射中；增加临时 identity 映射，高地址跳转后撤销 | 出现内核启动和内存自检输出 |
| 5：页表兼容 | `check_pgdir()` 后停住 | 非叶 PTE 错设 U 位；改为只设置 V，叶子权限保留 | `check_boot_pgdir()` 和后续虚拟内存自检通过 |
| 6：退出回收 | `forktest pass` 后空闲页断言失败 | Lab6 原 SLOB 不归还空页；迁移 Lab5 已修复的 SLOB 实现 | `forktest`、`waitkill` 最终均输出内存检查通过 |

**关于第五阶段的测试修改：** 原内存自检包含“非叶页表项应设置 U”的断言，它与当前 Sv39 非叶项约束不符。本次同步改为检查非叶 U/A/D 均为零，并保留叶子权限检查。这是修正架构假设，未删除内存检查，也没有修改官方 `tools/test_lab6.c` 的调度测试或评分判定。

**关于系统调用的额外修复：** 原 Lab6 用户态封装以 `lw` 加载 RV64 参数，并读取可变参数。迁移时采用 Lab5 的固定参数、显式 `a0`～`a5` 寄存器传参实现，再追加时间查询与优先级接口，避免地址或 64 位参数截断。

**关于 SLOB：** 原骨架的 `kallocated()` 不能提供完整的有效分配统计，且空 slab 未及时归还物理页。Lab5 实现增加了页内块合并、空页回收与实时分配计数。只迁移进程回收代码而漏掉分配器修复，会在大量进程退出时暴露不一致。这说明迁移依赖不能仅按显式 `YOUR CODE` 注释寻找。

最终该模块通过编译、启动自检、官方评分和进程生命周期回归。问题主要集中在前序依赖及新旧工具链差异，不能全部归因于 RR 或 Stride 算法。

### 4.3 功能模块二：Round Robin 调度算法

**负责人：2411292 张旭**

#### 4.3.1 模块功能描述与 spec

```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

RR 使用双向链表维护等待运行的进程。新入队进程放到队尾，选择时返回队首；一个进程耗尽时间片后，公共调度框架将其放回队尾，使其他进程获得运行机会。

| 项目 | spec |
|------|------|
| 队列初始化 | 链表自环，`proc_num=0`，设置 `max_time_slice=MAX_TIME_SLICE` |
| 入队 | 检查进程尚未入队；队尾插入；保存有效剩余时间片，无效/耗尽/超上限时重置；更新 `rq` 和计数 |
| 出队 | 检查归属与计数；`list_del_init()`；清空归属并减计数 |
| 选择 | 空队列返回 NULL，否则返回队首；不在此处删除节点 |
| 节拍 | 正时间片递减；到零时设置 `need_resched` |
| 外部接口 | 定义名称为 `RR_scheduler` 的 `default_sched_class` |

这里的重复入队被视为调用错误，使用断言拒绝；不是悄悄忽略。框架负责确保调用时状态合法。

#### 4.3.2 RR 提示词

```text
请基于现有 sched_class 实现 RR，并先给出接口前置条件与后置条件。
不要假定调用者总会补齐初始化：RR_init 应使空队列、计数、堆指针及最大
时间片均处于合法状态。说明为什么链表节点自环与 memset 清零不是一回事。

请用 A、B、C 三个进程的事件轨迹解释：A 运行两 tick 后主动让出、B 耗尽
时间片、C 阻塞后唤醒，分别如何入队和保留/重置时间片。实现队尾插入、
队首选择；pick_next 不负责删除，dequeue 必须同步恢复节点、rq 和计数。

考虑 time_slice 为负数、零、合法剩余值、超过上限四种情况，防止递减下溢。
proc_tick 只能做时间片记账和重调度请求，不直接 proc_run。用断言暴露重复
入队、错误队列出队等契约违例，不要静默修补导致成员关系进一步失真。

请设计至少一组能区分“队首插入”和“队尾插入”的测试，以及一组能区分
“每次入队强制补满”和“保留合法剩余时间片”的测试。使用同一组不同权重
的 CPU 密集任务说明 RR 为何应接近等份额；不要把一次短窗口的相同计数
作为公平性证明。讨论时间片缩短对响应、切换开销和吞吐的不同影响。
维持官方名称 RR_scheduler 和 lab6 function2 标记，责任学号为 2411292。
```

#### 4.3.3 核心函数与边界处理

**RR 入队实现：**

```c
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL && list_empty(&proc->run_link));
    list_add_before(&rq->run_list, &proc->run_link);
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
        proc->time_slice = rq->max_time_slice;
    }
    proc->rq = rq;
    rq->proc_num++;
}
```

`list_add_before(&rq->run_list, ...)` 将节点插入队尾。

`RR_init()` 显式设置最大时间片。原因是官方测试会清零一个临时 `run_queue` 后直接调用调度类的初始化函数，并检查最大时间片。如果只在内核启动的 `sched_init()` 中赋值，真实启动可能正常，接口测试却会失败。

`RR_enqueue()` 的条件为：

```c
if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
    proc->time_slice = rq->max_time_slice;
}
```

保留合法剩余时间片，可以避免进程通过短暂让出后立即重新入队反复得到全额时间片。耗尽后重新入队才补充新时间片。`RR_dequeue()` 使用 `list_del_init()` 恢复节点自环，便于后续合法性检查和再次入队。

本实现的有效运行路径中，时间片由入队逻辑规范化为正值，再由 tick 递减到零。补充测试覆盖零时间片反复检查不发生下溢；负数时间片的修正在入队阶段完成，不将任意损坏状态都归于 `proc_tick()` 处理。

**文件：`kern/schedule/default_sched.c`，其余四个 RR 回调：**


```c
static void RR_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && !list_empty(&proc->run_link));
    assert(rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *RR_pick_next(struct run_queue *rq)
{
    if (list_empty(&rq->run_list)) return NULL;
    return le2proc(list_next(&rq->run_list), run_link);
}

static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0) proc->time_slice--;
    if (proc->time_slice == 0) proc->need_resched = 1;
}
```

初始化建立空队列；出队同步清理链表节点、归属和计数；选择函数只返回队首；节拍函数只递减时间片和设置请求。这四个操作与前面的 `RR_enqueue()` 一起构成完整 RR 接口。

#### 4.3.4 实现迭代过程

RR 接口实现完成后，通过官方调度测试；没有记录到 RR 队列逻辑自身的失败。后续补充测试用于确认而非虚构一次修复迭代：

1. 三个进程依次入队，验证选择队首。
2. 将队首出队再入队，验证新的队首变为第二个进程。
3. 检查负时间片和过大时间片被重置，合法剩余值 2 被保留。
4. 将全部进程出队，检查 `proc_num=0`、归属为空、空队列返回 NULL。
5. 对零时间片调用 tick，确认保持零且设置重新调度标志。

最终 RR 的 10 秒阈值对照运行输出 `sched result: 1 1 1 1 1`，与等时间片策略一致。具体计数及误差见第五节。

#### 4.3.5 RR 优缺点与时间片影响

RR 实现简单，队列操作为常数时间，在持续可运行、时间片相同且开销相近时，各进程得到近似相同的 CPU 份额。它不需要预先知道进程运行时长，适合作为交互系统的基础策略。

时间片过小会频繁进入调度和上下文切换，增加保存寄存器、切换地址空间以及缓存失效的成本；时间片过大则会延长其他进程的等待时间，在极端情况下接近 FCFS。时间片选择需要在响应速度和切换开销之间折中。

RR 没有根据任务紧急程度、截止时间或优先级权重进行分配。I/O 阻塞任务还会受到唤醒时机和剩余时间片策略影响，所以“所有进程永远相同份额”并不是无条件结论。

#### 4.3.6 拓展思考：优先级 RR 与多核

若要实现支持优先级的 RR，应在提示词中明确：优先级到底控制队列等级、时间片长度，还是轮转次数；高优先级是否可立即抢占；低优先级是否存在老化机制；优先级修改后如何维护队列。只写“增加优先级支持”不足以唯一确定算法。

当前实现是单核运行队列，使用关中断保护临界区，不支持完整的多核调度。扩展到多核需要每核 `current`、每核运行队列或共享队列锁、跨核唤醒、负载均衡、CPU 亲和性、迁移协议和一致的锁顺序。关闭本核中断不能阻止其他核访问共享队列。

### 4.4 功能模块三：Stride Scheduling 调度算法

**负责人：2412219 王炳環**

#### 4.4.1 模块功能描述与 spec

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

本实现中 `lab6_stride` 表示累计调度进度，`BIG_STRIDE / priority` 表示每次被选中后增加的步长。两者虽然名称相近，但一个是累计量，一个是单次增量。

| 项目 | spec |
|------|------|
| 数据结构 | 使用 `libs/skew_heap.h`，根指针在 `rq->lab6_run_pool` |
| 选择规则 | 返回累计 stride 最小的进程，再更新其 stride |
| 步长 | `BIG_STRIDE=0x7FFFFFFF`，零优先级按 1 处理；商为零时步长取 1 |
| 回绕比较 | 用无符号差值的最高位判断先后，不能只用普通无符号大小比较 |
| 队列维护 | 同步维护父/子节点、队列归属和进程计数；移除后重置节点 |
| 时间片 | 沿用 RR 类似的 tick 消耗规则，并通过公共框架重新调度 |
| 调度类 | `stride_sched_class`，名称 `stride_scheduler` |

#### 4.4.2 Stride 提示词

```text
请在不改变公共选择/出队契约的前提下实现 Stride。先用两个权重为 1、3
的进程推导累计值相近时，调度次数为何约为 1:3，再说明整数除法、短时
启动开销、睡眠和任务退出会破坏哪些推导前提。

以已有 skew_heap 为队列，说明比较器的返回值、节点到 PCB 的映射，以及
非根删除、父指针清理和节点复用的约束。pick_next 更新根的键后为何必须
立即由框架 dequeue？如果更新后继续执行普通堆操作，会破坏什么不变量？

对 uint32_t 累计值，构造 0xfffffff0 与 0x10 的回绕反例，解释直接 < 比较
为何错误。明确有符号模差比较只适用于有效距离小于半个模空间的窗口，
不要把它写成对任意长时间睡眠都成立的排序。选择合适的 BIG_STRIDE，
对 priority=0 使用有效权重 1，对极大权重导致商为零的情况保证步长至少1。

实现五个回调并维持 rq、proc_num 与堆根的一致性。测试空队列、相同键、
回绕、零/极大优先级、非根删除和复用。保留正式 priority 的2000门限，
在临时副本做10000门限对照，报告原始 acc 和归一化比值，解释整数化
sched result 与实际比例的区别。责任学号为2412219，默认绑定 Stride。
```

#### 4.4.3 斜堆与核心接口

斜堆是可合并的堆结构。入队通过 `skew_heap_insert()` 将节点合并到已有堆，出队通过 `skew_heap_remove()` 合并被删节点的左右子树并重新连接父节点。节点自身嵌入 `proc_struct`，避免为调度队列再申请独立节点内存。

**Stride 选择逻辑：**

```c
static struct proc_struct *stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL) return NULL;
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);
    uint32_t priority = proc->lab6_priority ? proc->lab6_priority : 1;
    uint32_t step = BIG_STRIDE / priority;
    if (step == 0) step = 1;
    proc->lab6_stride += step;
    // schedule() immediately removes this node before further heap operations.
    return proc;
}
```

框架随后立即移除选中节点，避免更新堆根键后继续按旧堆序操作。

`stride_init()` 令堆根为空、进程数为零，并设置最大时间片。`stride_enqueue()` 拒绝已经归属某队列的进程，通过堆接口插入，然后设置时间片和归属。`stride_dequeue()` 删除节点后执行 `skew_heap_init()`，使节点可以安全复用。

队列为空时不能将空堆根转换为 PCB，必须先返回 NULL。`stride_proc_tick()` 只管理时间片；“选谁”由 `stride_pick_next()` 负责，“何时切换”由请求标志和公共框架配合完成。

#### 4.4.4 回绕、零优先级和整数精度

比较器的核心为：

```c
uint32_t delta = pa->lab6_stride - pb->lab6_stride;
if (delta == 0) return 0;
return (delta & 0x80000000U) ? -1 : 1;
```

例如累计值从 `0xfffffff0` 向前推进跨过零后，普通无符号比较会把回绕后的较小数错误地视为“很早”。模差值比较可在相关进度落于不足半个模空间的窗口内保持顺序。`BIG_STRIDE` 取 `2^31-1`，保证单次最大增量小于半个空间。

**适用边界：** 单次步长受限不是任意负载下的完整证明。如果某个进程长期休眠，恢复时保留的旧累计值与当前活动进程相差过大，仍可能超出该比较方法的有效窗口。本实验实现的是课程模型中的基本 Stride，并没有实现面向任意休眠跨度的全局归一化或唤醒补偿。

优先级为零时按 1 处理，避免除零；优先级特别大时整数商可能为零，使用最小步长 1 避免累计量完全不前进。该处理会让极端大优先级之间的份额精度受限，不能声称对所有 32 位优先级都保持严格比例。

**文件：`kern/schedule/default_sched_stride.c`，比较器及队列维护：**


```c
#define BIG_STRIDE 0x7FFFFFFFU

static int proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *pa = le2proc(a, lab6_run_pool);
    struct proc_struct *pb = le2proc(b, lab6_run_pool);
    uint32_t delta = pa->lab6_stride - pb->lab6_stride;
    if (delta == 0) return 0;
    return (delta & 0x80000000U) ? -1 : 1;
}

static void stride_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
}

static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                        &proc->lab6_run_pool, proc_stride_comp_f);
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
        proc->time_slice = rq->max_time_slice;
    }
    proc->rq = rq;
    rq->proc_num++;
}

static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                        &proc->lab6_run_pool, proc_stride_comp_f);
    skew_heap_init(&proc->lab6_run_pool);
    proc->rq = NULL;
    rq->proc_num--;
}

static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0) proc->time_slice--;
    if (proc->time_slice == 0) proc->need_resched = 1;
}
```

比较器先计算无符号差，再按最高位判断模空间中的先后；适用窗口已在本节上文说明。入队将 PCB 内嵌节点交给斜堆，出队使用堆删除接口并重新初始化节点，避免复用残留链接。时间片回调与 RR 一样只提出重调度请求；下一进程仍由4.4.3节的 `stride_pick_next()` 选择。

#### 4.4.5 为什么长期份额与优先级成正比

设进程 i 的优先级为 `p_i`，每次增加的步长近似为 `B/p_i`。在进程持续可运行、每次时间片相同且忽略整数舍入与有限启动偏差时，最小累计量优先的选择规则会使各进程累计进度保持接近。

若进程 i 被调度 `n_i` 次，则累计增加量近似为 `n_i·B/p_i`。不同进程的累计量长期接近，因此有：

```text
n_i · B / p_i ≈ n_j · B / p_j
n_i / n_j ≈ p_i / p_j
CPU 份额_i ≈ p_i / Σp_j
```

对于优先级 1、2、3、4、5，理想份额分别为 1/15、2/15、3/15、4/15、5/15。这里先推导的是调度次数比例，再借助相同时间片推到 CPU 份额；测试中的 `acc` 是相同计算循环的完成量，只是 CPU 份额的间接观测，不等于精确的硬件运行时间。

#### 4.4.6 实现迭代与验证结论

Stride 算法通过了官方选择最小值、更新步长、时间片耗尽和删除节点的测试，补充测试也覆盖了回绕、零/极大优先级和非根删除。没有记录到算法代码本身为修复失败而重写的过程。

实际需要迭代的是测试解释：原 `priority.c` 使用全局 `gettime_msec()>MAX_TIME` 判定退出，默认阈值为 2000。子进程并非同时开始，打印也会消耗时间，因此短窗口中可能得到 `1 1 2 3 3` 或 `1 2 3 4 4` 等结果。不能把这些原始结果删除后宣称每次都严格输出 `1 2 3 4 5`。

为检查长期趋势，补充脚本仅在临时副本将阈值改为 10000；正式 `user/priority.c` 保持 2000。较长窗口实测得到整数化结果 `1 2 3 4 5`，但精确计数仍有误差，详见第五节。

### 4.5 算法切换机制与公共问题回答

当前 `sched_init()` 支持五种策略：

| `make` 参数 | 调度类 | 行为 |
|---|---|---|
| `SCHED=stride`（默认） | `stride_sched_class` | 按步长选择 |
| `SCHED=rr` | `default_sched_class` | 等时间片轮转 |
| `SCHED=fifo` | `fifo_sched_class` | 非抢占先来先服务 |
| `SCHED=sjf` | `sjf_sched_class` | 非抢占预测短作业优先 |
| `SCHED=cfs` | `cfs_sched_class` | 按实际 tick 累计虚拟运行时间 |

切换策略前执行 `make clean`。初始化代码拒绝同时定义多个策略宏，避免
构建选项冲突后静默选择某一种算法。旧的 `LAB6_USE_RR` 入口仍保留。

增加其他算法时，应新增实现及调度类对象，提供统一的五个操作，必要时扩展运行队列或 PCB 的策略字段，并在初始化处选择新的调度类。普通调度路径、进程退出和底层 `switch_to()` 通常不需要随策略一起改写。

本次没有复用 Lab5 的 `schedule()` 原实现：Lab5 以 `proc_list` 为查找范围；Lab6 必须与调度类入队/出队操作配合。如果仍使用旧遍历函数，即使 RR/Stride 文件编译成功，实际运行也可能绕过新算法，或者留下失真的队列计数。

### 4.6 Challenge 1：FIFO、SJF 与指标对照

本次补充实现 `kern/schedule/sched_challenge.c` 中的 FIFO 和预测 SJF，继续使用统一的五个调度回调。FIFO 队尾入队、队首选择，时钟仅记账，不因时间片结束而抢占。进程阻塞、退出或主动让出时，公共框架才选择下一进程。

SJF 将可运行进程按 `sched_burst_estimate` 从小到大插入有序链表，估计值相同时保持入队次序。普通新进程初始估计为 5 tick；在调度边界根据刚完成的 CPU burst 更新估计：`next = ceil((previous + measured) / 2)`。`sched_burst_ticks` 在时钟回调中累计，阻塞或主动让出时由 `sjf_finish_burst()` 更新并清零。亚 tick 的 burst 无法精确测量，零测量保持原估计。

有序链表插入为 O(n)，选择队首和删除已知节点为 O(1)。SJF 采用非抢占策略，因此新到短任务不会强行中断正在执行的长任务，也没有饥饿避免机制。

#### 4.6.1 spec 与提示词

```text
请在同一 ucore 调度框架内实现非抢占 FIFO 与预测 SJF。明确“先到”的含义
是进入就绪队列的顺序；SJF 按估计 CPU burst 排序，同值稳定处理。实际
系统不能预知任务长度，请给出初值、测量粒度和指数平滑更新规则，并说明
CPU burst 与整个进程生命周期的区别。不要通过隐藏抢占把 FIFO 变成 RR。

设计三个对照：全部同时到达、短任务陆续到达、初始估计完全相同。用相同
需求量运行五种策略，记录每个任务的 arrival、first、finish、service，
计算 response=first-arrival、turnaround=finish-arrival、
waiting=turnaround-service。记录任务切换次数并说明是否计算首次派发。

让测试直接调用内核中的实际调度回调，给固定输入建立独立的手算基准。
另行运行真正的用户进程验证系统集成。若原版 waitkill 的死循环使非抢占
策略无法继续，记录有界超时并解释饥饿原因，不能把超时标成回归通过。
```

#### 4.6.2 适用范围

FIFO 简单、派发少，适合可控的批处理，但长任务排在前面会产生护航效应。SJF 在估计可靠且任务已到齐时能改善平均等待；估计失准或短任务尚未到达时，收益明显下降。两者均不适合依赖及时抢占的交互负载。第五章给出同一输入下的定量结果及反例。

#### 4.6.3 FIFO / SJF 的关键实现

**文件：`kern/schedule/sched_challenge.c`。** 下面的公共链表辅助函数负责计数和节点状态，FIFO 与 SJF 共用这些机制。


```c
static void queue_init(struct run_queue *q) {
    list_init(&q->run_list);
    q->proc_num = 0;
    q->max_time_slice = MAX_TIME_SLICE;
    q->lab6_run_pool = NULL;
    q->min_vruntime = 0;
}

static void queue_insert(struct run_queue *q, struct proc_struct *p,
                         list_entry_t *before) {
    assert(p->rq == NULL && list_empty(&p->run_link));
    list_add_before(before, &p->run_link);
    p->rq = q;
    q->proc_num++;
}

static void queue_remove(struct run_queue *q, struct proc_struct *p) {
    assert(p->rq == q && !list_empty(&p->run_link) && q->proc_num);
    list_del_init(&p->run_link);
    p->rq = NULL;
    q->proc_num--;
}

static struct proc_struct *queue_first(struct run_queue *q) {
    return list_empty(&q->run_list) ? NULL :
        le2proc(list_next(&q->run_list), run_link);
}
```

**FIFO 与非抢占节拍：**


```c
static void fifo_enqueue(struct run_queue *q, struct proc_struct *p) {
    queue_insert(q, p, &q->run_list);
}

static void nonpreempt_tick(struct run_queue *q, struct proc_struct *p) {
    // A tick accounts CPU use, but never requests involuntary preemption.
    if (p->sched_burst_ticks != 0xffffffffU) p->sched_burst_ticks++;
}
```

FIFO 固定插入队尾，选择时调用 `queue_first()`。节拍累计当前 burst，但不设置时间片耗尽请求；这也是原版 waitkill 中无限循环无法被该策略抢占的直接原因。

**SJF 的估计更新与有序插入：**


```c
void sjf_finish_burst(struct proc_struct *p) {
    if (p->sched_burst_ticks) {
        uint64_t estimate = p->sched_burst_estimate ? p->sched_burst_estimate : 5;
        p->sched_burst_estimate = (estimate + p->sched_burst_ticks + 1) / 2;
    }
    p->sched_burst_ticks = 0;
}

static void sjf_enqueue(struct run_queue *q, struct proc_struct *p) {
    if (!p->sched_burst_estimate) p->sched_burst_estimate = 5;
    list_entry_t *at = list_next(&q->run_list);
    for (; at != &q->run_list; at = list_next(at)) {
        struct proc_struct *other = le2proc(at, run_link);
        if (p->sched_burst_estimate < other->sched_burst_estimate) break;
    }
    // Equal estimates retain arrival order.
    queue_insert(q, p, at);
}
```

`sjf_finish_burst()` 在公共调度路径中调用，包括当前进程阻塞而不再入队的情况。平均公式使用64位中间值避免两项相加溢出；测量值为零时保留旧估计。插入时只在严格更短的位置停止，因此相等估计维持入队次序。这里排序的是下一次 CPU burst 的估计值，不是预知整个进程何时结束。

### 4.7 Challenge 2：教学版 CFS

实现以经典 CFS 的虚拟运行时间思想为依据：每个实际运行 tick 增加 `vruntime += 2^20 / weight`，选择虚拟运行时间最小的就绪进程。权重越大，相同实际运行时间带来的虚拟增量越小。这里按 tick 计量，不是把 Stride 的“每次选中收取固定步长”改名为 CFS。[Linux 内核 CFS 设计文档](https://www.kernel.org/doc/html/v6.6/scheduler/sched-design-CFS.html)介绍了虚拟运行时间、有序队列和 `min_vruntime` 的基本思想。

#### 4.7.1 数据结构与核心规则

| 对象 | 用途与约束 |
|---|---|
| `proc->sched_vruntime` | 64 位累计虚拟运行时间，按运行 tick 更新 |
| `rq->min_vruntime` | 单调不减的基线，结合当前进程与队首的最小值推进 |
| 有序 `run_list` | 按 vruntime 稳定插入，队首为最小候选；插入 O(n) |
| 有效权重 | 将输入限制到 1～1024；零权重按1，避免除零与极小增量 |
| 目标周期 | `max(12, runnable_count)` tick；按权重份额计算时间片，至少1 tick |
| 重调度 | 时间片耗尽，或当前虚拟时间领先队首超过 `2^20` 时设置请求 |

新任务和睡眠唤醒任务入队时执行 `vruntime = max(vruntime, min_vruntime)`，防止长期睡眠积攒无限的历史优势。当前运行进程不在就绪链表中；其 vruntime 更新不会破坏链表排序，重新入队时再寻找正确位置。权重直接从 PCB 读取，运行中改变优先级会影响后续记账，时间片在下次被选择时重新计算。

#### 4.7.2 spec 与提示词

```text
请实现单核教学版 CFS，先比较它和现有 Stride 的计费时机：实际执行时间
记账与每次选中固定收费，在主动让出或短 burst 场景下有什么不同？
保持 sched_class 五接口，使用独立的64位 vruntime 和单调 min_vruntime。

请解释运行进程已出队时如何计算全体 runnable 的最小虚拟时间，以及
enqueue、pick_next、proc_tick 分别在哪些条件下推进或使用基线。构造
“任务睡眠很久后返回”和“运行过程中修改权重”的反例，防止历史信用
无限累积或使用过时权重。给出目标周期、最小粒度和请求抢占的准确条件。

先以有序链表实现可读版本，明确其复杂度与 Linux 红黑树版本的差异。
验证零权重、极大权重、空队列、非根移除、基线单调性和长期权重份额；
还必须通过真实用户进程的 priority、forktest 和 waitkill。不得宣称支持
本实现没有提供的多核负载均衡、组调度、纳秒记账或完整 Linux nice 语义。
```

#### 4.7.3 与完整 Linux 实现的差异

本实现用于展示核心公平性机制，采用有序链表而非红黑树，使用 tick 而非高精度运行时间，直接将实验优先级映射为有界权重；唤醒时将历史欠账限制到当前基线。没有实现唤醒瞬间抢占、组调度、多核迁移和完整 nice 权重表，也没有验证64位计数最终回绕。这里讨论经典 CFS 设计，不声称复现现代 Linux 的全部调度行为。



#### 4.7.4 CFS 的关键实现

**文件：`kern/schedule/sched_challenge.c`，权重与唤醒入队：**


```c
#define VRUNTIME_UNIT (1ULL << 20)
#define CFS_LATENCY 12U
#define CFS_MAX_WEIGHT 1024U

static uint32_t cfs_weight(struct proc_struct *p) {
    uint32_t w = p->lab6_priority;
    return !w ? 1 : (w > CFS_MAX_WEIGHT ? CFS_MAX_WEIGHT : w);
}

static void cfs_enqueue(struct run_queue *q, struct proc_struct *p) {
    // New tasks and sleepers cannot accumulate unlimited historical credit.
    if (p->sched_vruntime < q->min_vruntime) p->sched_vruntime = q->min_vruntime;
    list_entry_t *at = list_next(&q->run_list);
    for (; at != &q->run_list; at = list_next(at)) {
        if (p->sched_vruntime < le2proc(at, run_link)->sched_vruntime) break;
    }
    queue_insert(q, p, at);
}
```

权重限制避免除零及过小增量。入队先将虚拟时间限制到基线，再寻找有序插入点；睡眠期间不会积攒无限历史优势。

**选择任务及计算本轮时间片：**


```c
static struct proc_struct *cfs_pick(struct run_queue *q) {
    struct proc_struct *p = queue_first(q);
    if (!p) return NULL;
    if (p->sched_vruntime > q->min_vruntime) q->min_vruntime = p->sched_vruntime;
    uint64_t total = 0;
    list_entry_t *le;
    for (le = list_next(&q->run_list); le != &q->run_list; le = list_next(le))
        total += cfs_weight(le2proc(le, run_link));
    uint32_t period = q->proc_num > CFS_LATENCY ? q->proc_num : CFS_LATENCY;
    uint32_t slice = (uint64_t)period * cfs_weight(p) / total;
    p->time_slice = slice ? slice : 1;
    return p;
}
```

选择发生在出队之前，因此求和包含候选任务本身。目标周期至少12 tick，任务数更多时随之扩展；按权重计算份额并确保时间片至少1 tick。代码先处理空队列，非空时所有有效权重均为正，避免总权重为零。

**按实际运行 tick 记账：**


```c
static void cfs_tick(struct run_queue *q, struct proc_struct *p) {
    // Charge actual elapsed CPU ticks, not a fixed charge on selection.
    p->sched_vruntime += VRUNTIME_UNIT / cfs_weight(p);
    struct proc_struct *left = queue_first(q);
    uint64_t least = p->sched_vruntime;
    if (left && left->sched_vruntime < least) least = left->sched_vruntime;
    if (least > q->min_vruntime) q->min_vruntime = least;
    if (p->time_slice > 0) p->time_slice--;
    if (!p->time_slice || (left && p->sched_vruntime > left->sched_vruntime + VRUNTIME_UNIT))
        p->need_resched = 1;
}
```

当前进程运行一个 tick 才增加一次虚拟时间。基线取当前进程与等待队首的较小虚拟时间，并保持单调；时间片耗尽或领先队首超过粒度时设置 `need_resched`。真正切换仍由公共调度路径完成。这体现了本实现与 Stride 按选择次数收取步长的区别。

## 五、测试与验证

### 5.1 测试组织与复现方法

测试材料采用三种形式：实验时保存的真实截图、未经改写的日志节选、用于解释机制的流程图。未保存窗口截图的测试直接展示原始输出，不将日志重新绘制成截图。下文的原 RR/Stride 长窗口数据保留2026-11-27记录，Challenge 数据及官方复测为2026-12-08记录；本次补入2026-12-09用户复测的八张真实截图，各图单独注明测试批次。

在 Ubuntu 的 `lab6_new` 根目录执行：

```bash
make clean
make -j2
make qemu
make grade
python3 tools/verify_lab6.py
python3 tools/verify_challenges.py
```

默认构建为 Stride，默认用户程序为 `priority`。`make grade` 会清理正式构建并复制到临时评分目录，再注入官方测试。因此评分后若需要再次启动，可重新 `make`。

切换到 RR：

```bash
make clean
make DEFS+=-DLAB6_USE_RR
make qemu
```

恢复 Stride 时再次 `make clean` 后 `make`。Make 不会自动把所有编译宏变化视为依赖变化，切换宏时清理旧目标文件可以避免错误复用。

`tools/verify_lab6.py` 使用临时目录复制源码，加入 `test_lab6_edges.c` 测试入口，并将补充运行日志复制回 `logs/`。它不向正式 `sched_init()` 留下测试钩子，也不永久更改 `priority.c` 的时长。

### 5.2 编译结果

![图5 用户复测的完整编译过程](images/20-build-user.png)

**图5：真实实验截图。** 2026-12-09 复测截图。执行 `make clean`、`make -j4` 后，完成内核链接及镜像转换并返回提示符。`testbss.c` 的越界警告仍保留，未阻止编译完成。

**编译原始输出节选（加入 Challenge 后复测）：**

```text
+ cc user/testbss.c
+ cc user/waitkill.c
+ cc user/yield.c
user/testbss.c: In function 'main':
user/testbss.c:29:13: warning: array subscript 1049600 is above array bounds of 'uint32_t[1048576]' {aka 'unsigned int[1048576]'} [-Warray-bounds=]
   29 |     bigarray[ARRAYSIZE + 1024] = 0;
      |     ~~~~~~~~^~~~~~~~~~~~~~~~~~
user/testbss.c:6:10: note: while referencing 'bigarray'
    6 | uint32_t bigarray[ARRAYSIZE];
      |          ^~~~~~~~
+ ld bin/kernel
riscv64-unknown-elf-objcopy bin/kernel --strip-all -O binary bin/ucore.img
```

完整输出见 [构建日志](evidence/build-challenge-final.log)。原课程 `testbss.c` 保留了用于越界访问测试的语句；编译通过不等于没有警告。

### 5.3 内核启动与基础自检

![图6 启动前重新编译与执行QEMU的命令](images/24-build-qemu-user.png)

**图6：真实实验截图。** 依次执行 `make -j4` 与 `make qemu`，此画面记录编译至镜像转换阶段；实际启动与退出结果见下一张截图。

![图7 OpenSBI启动、内存自检与Stride运行全过程](images/25-boot-user.png)

**图7：真实实验截图。** 2026-12-09 本轮启动显示 OpenSBI v1.8、内存管理自检、`sched class: stride_scheduler` 和时钟初始化，随后运行 priority。本轮短窗口输出为 `1 2 2 3 3`，最后出现 `all user-mode processes have quit.` 与 `init check memory pass.` 并返回终端提示符。该值与早期短窗口记录不同，反映有限观察窗口及启动开销的影响；截图完整保留，没有替换为理想比例。原图较长，可放大查看下半部的内核自检和运行结果。


**内核启动原始输出节选：**

```text
check_alloc_page() succeeded!
check_pgdir() succeeded!
check_boot_pgdir() succeeded!
use SLOB allocator
kmalloc_init() succeeded!
check_vma_struct() succeeded!
check_vmm() succeeded.
sched class: stride_scheduler
++ setup timer interrupts
kernel_execve: pid = 2, name = "priority".
set priority to 6
main: fork ok,now need to wait pids.
set priority to 5
```

物理页、页表、SLOB 和虚拟内存自检后，当前调度类显示为 `stride_scheduler`。

### 5.4 官方评分

![图8 用户复测官方评分60分](images/21-grade-user.png)

**图8：真实实验截图。** 2026-12-09 复测截图。RR、Stride 相关检查通过，最终为 `Total Score: 60/60`。

**加入 Challenge 后的官方评分原始输出：**

```text
lab6 injection complete
priority:                (3.2s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

完整日志见 [官方评分复测](evidence/grade-challenge-final.log)。

| 检查项 | 分值 | 结果 |
|--------|------|------|
| RR 调度器接口测试 | 10 | OK |
| Stride 调度器接口测试 | 10 | OK |
| priority 用户进程相关输出、退出等检查 | 30 | OK |
| 内存管理自检及初始化输出 | 10 | OK |
| **合计** | **60** | **60/60** |

评分脚本分别测试两种调度类，故保留了 RR 和 Stride 两套实现。官方评分验证的范围有限，特别是没有严格比较最终五个 `acc` 的比例，因此还需要下面的行为对照。

### 5.5 原版短窗口测试

**原版 priority 输出节选（保留原实验记录）：**

```text
set priority to 1
childchild pid 4, acc 3child pid 3, acc 172000, timchild pid 7, acc 744000, time 213child pid 6, acc 624000, time 2180
 pid 5, acc 452000, time 2010
00000, time 2030
0
e 2080
main: pid 3, acc 172000, time 2330
main: pid 4, acc 300000, time 2410
main: pid 5, acc 452000, time 2470
main: pid 6, acc 624000, time 2520
main: pid 7, acc 744000, time 2560
main: wait pids over
sched result: 1 2 3 4 4
all user-mode processes have quit.
init check memory pass.
```

本次原始输出的整数化结果为 `1 2 3 4 4`。子进程打印可能交错；完整内容见 [原始运行日志](evidence/stride-final.log)。

原版阈值 2000 是全局 tick 派生时间的退出门限，不能解释为每个子进程都独立运行整整两秒。运行开始和结束开销、父进程等待，以及最低优先级进程的退出延迟都会影响短窗口比值。

### 5.6 10 秒阈值下的 RR / Stride 对照

![图9 Stride长窗口真实日志回看](images/26-stride-long-user.png)

**图9：真实终端截图（日志回看）。** 使用 `tail -n 18 logs/stride-priority-10s.log` 查看本轮补充测试保存的原始输出，五个任务计数与 `sched result: 1 2 3 4 5` 完整可见，进程退出及内存检查通过。

![图10 RR长窗口真实日志回看](images/27-rr-long-user.png)

**图10：真实终端截图（日志回看）。** 使用 `tail -n 18 logs/rr-priority-10s.log` 查看原始输出，五个计数接近，最终为 `sched result: 1 1 1 1 1`，内存检查通过。两张图是实际终端显示的日志，不是重新排版绘制的图片。

**本次截图对应的数据（2026-12-09）：**

| 权重 | Stride acc | Stride 归一化 | RR acc | RR 归一化 |
|---|---:|---:|---:|---:|
| 1 | 1432000 | 1.000 | 3916000 | 1.000 |
| 2 | 2712000 | 1.894 | 4092000 | 1.045 |
| 3 | 3984000 | 2.782 | 3904000 | 0.997 |
| 4 | 5340000 | 3.729 | 4012000 | 1.025 |
| 5 | 6632000 | 4.631 | 4024000 | 1.028 |

本轮 Stride 的最大/最小计数比约为4.631；RR 各项相对值在0.997～1.045之间。二者分别支持按权重增长与接近等份额的判断，但 acc 仍是用户循环计数，不是精确 CPU 时间。下面保留早期测试的日志和数据表，作为另一批独立测量，不与本轮计数混合计算。


**Stride 长窗口原始输出：**

```text
child pid 3, acc 864000, time 10010
main: pid 3, acc 864000, time 10020
main: pid 4, acc 1668000, time 10020
main: pid 5, acc 2428000, time 10020
main: pid 6, acc 3292000, time 10020
main: pid 7, acc 3992000, time 10020
main: wait pids over
sched result: 1 2 3 4 5
all user-mode processes have quit.
init check memory pass.
```

上述记录来自临时副本中的10000门限测试，正式程序仍使用2000。

**RR 长窗口原始输出：**

```text
child pid 7, acc 2436000, time 10020
main: pid 3, acc 2468000, time 10020
main: pid 4, acc 2456000, time 10020
main: pid 5, acc 2448000, time 10020
main: pid 6, acc 2484000, time 10020
main: pid 7, acc 2436000, time 10020
main: wait pids over
sched result: 1 1 1 1 1
all user-mode processes have quit.
init check memory pass.
```

| 子进程优先级 | Stride 实测 acc | 除以优先级 1 的 acc | RR 实测 acc | 除以 RR 优先级 1 的 acc |
|--------------|-----------------|---------------------|-------------|-------------------------|
| 1 | 864000 | 1.000 | 2468000 | 1.000 |
| 2 | 1668000 | 1.931 | 2456000 | 0.995 |
| 3 | 2428000 | 2.810 | 2448000 | 0.992 |
| 4 | 3292000 | 3.810 | 2484000 | 1.006 |
| 5 | 3992000 | 4.620 | 2436000 | 0.987 |

以上表格按原实验计数计算，保留三位小数；它是数据整理，不是运行截图。

Stride 的优先级 5 对优先级 1 的精确比值为 4.620，并不恰好等于 5。程序最终显示的是整数化的相对值，不能把 `sched result: 1 2 3 4 5` 解释为零误差。RR 的比值接近 1，反映等时间片策略；Stride 的计算量随权重增长，反映按优先级分配的趋势。两组实验的总 acc 不应用来直接比较吞吐率，因为这是不同运行中的间接计数。

### 5.7 调度边界测试

![图11 用户运行补充测试与进程回归](images/22-supplemental-user.png)

**图11：真实实验截图。** 2026-12-09 复测截图。forktest、waitkill、长窗口 Stride/RR 均通过。本次短窗口结果为 `1 1 2 3 3`，与5.5节保留的早期运行属于不同批次；长窗口分别为 `1 2 3 4 5` 和 `1 1 1 1 1`。

**加入 Challenge 后的 RR / Stride 补充复测输出：**

```text
stride-priority-local PASS sched result: 1 1 2 2 3
stride-forktest PASS 
stride-waitkill PASS 
stride-priority-10s PASS sched result: 1 2 3 4 5
rr-priority-10s PASS sched result: 1 1 1 1 1
All supplemental tests passed.
```

原始边界断言源码保留在 [test_lab6_edges.c](evidence/test_lab6_edges.c)。每次受测启动均执行该断言集；接口断言和用户程序输出共同用于判断结果。

| 测试场景 | 检查内容 | 结果 |
|----------|----------|------|
| RR 空队列 | `pick_next` 返回 NULL | 通过 |
| RR FIFO 与重新入队 | 队首出队再入队后轮到下一个进程 | 通过 |
| RR 时间片 | 负值/超上限重置；合法剩余值保留；零值设置请求 | 通过 |
| RR 出队状态 | 计数恢复零、节点自环、归属清空 | 通过 |
| Stride 回绕 | `0xfffffff0` 与 `0x10` 按模差值排序，步长更新后结果正确 | 通过 |
| Stride 零优先级 | 不除零，累计量前进 | 通过 |
| Stride 极大优先级 | 商为零时步长取 1 | 通过 |
| Stride 非根删除/节点复用 | 删除中间节点后其余进程仍能选择；节点可再次插入删除 | 通过 |
| Stride 空队列 | 移除所有节点后堆根为 NULL、计数为零 | 通过 |

这些测试覆盖了课程实现中最容易出错的边界，但不是形式化证明，也没有覆盖多核并发和所有可能的睡眠/唤醒组合。

### 5.8 进程生命周期回归

**forktest 原始输出节选：**

```text
I am child 8
I am child 7
I am child 6
I am child 5
I am child 4
I am child 3
I am child 2
I am child 1
I am child 0
forktest pass.
all user-mode processes have quit.
init check memory pass.
```

完整日志记录32个子进程，最后通过进程退出及内存回收检查。

**waitkill 原始输出节选：**

```text
check_vma_struct() succeeded!
check_vmm() succeeded.
[Test Lab6 edge cases] PASS
sched class: stride_scheduler
++ setup timer interrupts
kernel_execve: pid = 2, name = "waitkill".
wait child 1.
child 2.
child 1.
kill parent ok.
kill child1 ok.
all user-mode processes have quit.
init check memory pass.
```

这些回归检查的意义是：调度器不能只在孤立的模拟队列中工作，还必须与睡眠、唤醒、退出和回收保持一致。此前 SLOB 问题正是通过回归测试发现，而不是通过官方调度接口测试发现。

### 5.9 Challenge 1：可重复的定量比较

`test_challenges.c` 在 QEMU 内核中直接调用五种算法的真实回调，并注入确定的到达事件和运行 tick；不是重新写一套 Python 调度算法。该测试模拟任务需求，不测量真实进程的墙钟等待时间。用户进程的集成验证另由 priority、forktest 和 waitkill 完成。

任务 P0～P4 的 CPU 需求为 `[20, 2, 4, 1, 3]` tick。同时到达组的到达时间全为0；分批到达组为 `[0, 2, 4, 6, 8]`。先处理当 tick 的到达事件，再处理上一 tick 的重调度请求。所有任务权重为1。SJF 在这两组中由测试夹具注入准确估计；第三组将所有初始估计设为5，展示未知时长的限制。

每个任务记录首次执行与结束时刻，以 `等待=完成−到达−服务`、`周转=完成−到达`、`响应=首次执行−到达` 计算指标。派发计数包含首次执行，只有任务编号变化时加1，不包含切换开销测量。全部任务需求总和为30 tick，无额外切换成本和I/O，故这组负载不能用于宣称某算法吞吐更高。

**同时到达：**

| 策略 | 平均等待 / tick | 平均周转 / tick | 平均响应 / tick | 派发计数 |
|---|---:|---:|---:|---:|
| FIFO | 19.0 | 25.0 | 19.0 | 5 |
| SJF | 4.0 | 10.0 | 4.0 | 5 |
| RR | 9.0 | 15.0 | 7.0 | 6 |
| Stride | 5.0 | 11.0 | 5.0 | 5 |
| CFS（教学版） | 7.0 | 13.0 | 3.8 | 8 |

**分批到达：**

| 策略 | 平均等待 / tick | 平均周转 / tick | 平均响应 / tick | 派发计数 |
|---|---:|---:|---:|---:|
| FIFO | 15.0 | 21.0 | 15.0 | 5 |
| SJF | 14.0 | 20.0 | 14.0 | 5 |
| RR | 7.0 | 13.0 | 5.0 | 7 |
| Stride | 5.8 | 11.8 | 3.8 | 6 |
| CFS（教学版） | 4.6 | 10.6 | 1.4 | 8 |


同时到达时，FIFO 的长任务 P0 阻挡所有短任务，平均等待19 tick；准确估计的 SJF 先处理短任务，降为4 tick。分批到达时，SJF 已经开始执行 P0，不能因新短任务到达而抢占，平均等待变成14 tick。若全部估计初值相同，SJF 的平均等待同样为19 tick，表明收益依赖时长信息，不能把理想输入下的最优结果推广到所有实际负载。

RR 改善长任务占据队首时的响应，但增加任务轮换。Stride 在相等键时受斜堆平局次序影响，有限任务集中的排名不能视为普遍结论；CFS 在此分批负载下取得较短首次响应，同时有更多派发。不同指标应结合应用目标选择，而不是只凭单张表宣布某算法最好。

逐任务记录和汇总可在 [Challenge 原始日志](evidence/challenge-replay.log) 与 [结构化指标](evidence/challenge-metrics.json) 中核对。脚本另外用手算结果断言 FIFO 等待19、SJF 等待4、未知估计 SJF 等待19，避免只检查一条 PASS。

### 5.10 Challenge 2：公平性、边界与真实进程回归

![图12 用户运行两个Challenge的完整测试汇总](images/23-challenges-user.png)

**图12：真实实验截图。** 2026-12-09 复测截图。FIFO/SJF 的无限循环场景记录为预期的非抢占饥饿，不能算作 waitkill 通过；CFS 的 priority、forktest、waitkill 和长窗口测试通过。此轮 CFS 比值为 `1.000、1.989、3.013、4.032、5.067`，下文另保留12月8日的原始计数，不混用两次数据。

受控的15000个运行 tick、权重1～5测试得到：

```text
[Challenge boundaries] FIFO/SJF/CFS PASS
[CFS 15000 ticks] 1000 2000 3000 4000 5000 PASS
[Challenge tests] ALL PASS
```

上面三行来自同一完整日志的不同位置，中间的逐任务对照记录已在5.9中分析。边界断言覆盖稳定SJF排序、burst平滑更新、FIFO非队首删除与复用、CFS零/极大权重、空队列、唤醒基线及长期记账。公平性测试逐 tick 检查 `min_vruntime` 不倒退。

**真实 CFS 用户进程的长窗口输出：**

```text
main: pid 3, acc 1432000, time 10130
main: pid 4, acc 2820000, time 10150
main: pid 5, acc 4364000, time 10170
main: pid 6, acc 5820000, time 10200
main: pid 7, acc 7316000, time 10220
main: wait pids over
sched result: 1 2 3 4 5
all user-mode processes have quit.
init check memory pass.
```

五个任务归一化计算量为 `1.000、1.969、3.047、4.064、5.109`，最终整数化输出为1～5。这里的 acc 是用户循环计数，存在短窗口和输出开销；它与受控 tick 的精确份额是两种不同测量。

| 算法 | 原版 priority | forktest 与内存回收 | 原版 waitkill |
|---|---|---|---|
| FIFO | 正常退出；不要求按权重分配 | 通过 | 8秒有界超时，记录非抢占饥饿 |
| SJF | 正常退出；依赖估计而非权重 | 通过 | 8秒有界超时，记录非抢占饥饿 |
| 教学版 CFS | 正常退出；长窗口接近权重比例 | 通过 | 通过，最终内存检查成功 |

原版 waitkill 的第一个子进程执行 `while(1)` 且不主动让出。FIFO/SJF 不会因为时钟 tick 抢占它，负责 kill 的另一个子进程无法运行；因此该场景是已验证的策略限制，不记作回归通过。CFS 可以请求抢占，能够让终止路径继续执行。该差异说明非抢占策略不能承担任意不受控的交互任务。

完整验证记录见 [最终 Challenge 汇总](evidence/challenge-final-summary.log)、[CFS waitkill](evidence/cfs-waitkill.log)、[FIFO 超时现场](evidence/fifo-waitkill-nonpreempt.log)、[SJF 超时现场](evidence/sjf-waitkill-nonpreempt.log)。

### 5.11 测试结论与边界

本次加入 Challenge 后的最终构建与官方复测通过，补充测试显示 RR 的等份额行为和 Stride 的按优先级增长行为符合课程目标。正式代码保留默认 Stride 和原版 2000 阈值；较长窗口只用于独立补充验证。

仍需限定结论：系统是单核教学模型；Stride 回绕比较有窗口条件；`acc` 不是精确 CPU 时间；本次没有进行长时间随机压力、完整性能基准或多核验证。报告记录这些边界，以免把“课程测试通过”等同于“通用生产级调度器已经完成”。



## 六、实验总结与收获

### 6.1 对操作系统的理解

| 实验知识点 | 对应 OS 原理 | 联系与差异 |
|------------|--------------|------------|
| `PROC_RUNNABLE` 与队列成员关系 | 运行、就绪、阻塞状态 | 教学内核合并了运行/就绪枚举，需要结合 `current` 与队列解释状态 |
| `sched_class` 五个接口 | 机制与策略分离 | 框架负责切换流程，算法负责队列和选择；不等于直接复刻某个生产内核 |
| RR 时间片 | 抢占式时间片轮转 | tick 设置请求，实际切换发生在允许调度的路径；并非任意内核位置都抢占 |
| Stride 与 priority | 比例份额调度、公平性 | 优先级在此表示权重，不是绝对高低优先级抢占等级；有限时间仍有误差 |
| 斜堆 | 优先队列与最小值选择 | 适合组织按累计量选择的候选集，复杂度与链表 RR 不同 |
| `local_intr_save/restore` | 临界区互斥 | 单核关中断可防止本核中断交错，但不能替代多核锁 |
| `proc_run` / `switch_to` | 上下文切换、地址空间切换 | PCB 上下文与 trapframe 保存的现场层次不同 |
| `do_wait` / `do_exit` | 僵尸进程、父子同步、资源回收 | 用户程序结束不代表 PCB/栈/页表立即全部释放，还需等待回收路径 |
| COW 依赖迁移 | 地址空间共享、按需复制 | 调度不是独立模块，fork 与用户内存写入正确性会影响测试结果 |

本次最重要的认识是：调度算法只有嵌入完整的进程生命周期中才有实际意义。队列状态、页表、陷入现场和内存回收必须共同满足约束；单独理解一个“选择最小值”的函数不足以理解系统为何能持续运行。

### 6.2 OS 原理中重要但本实验未充分覆盖的知识点

1. **多核调度与负载均衡：** 包括迁移、每核队列、缓存亲和性和跨核同步。
2. **实时调度：** 如截止时间、最坏执行时间、可调度性分析以及优先级反转处理。
3. **动态反馈策略：** 如多级反馈队列、任务交互性识别、优先级老化与饥饿避免。
4. **复杂 I/O 与唤醒公平性：** 本实验没有系统评估长期睡眠进程重新进入 Stride 后的补偿策略。
5. **生产级性能指标：** 包括响应时间分布、尾延迟、迁移成本、缓存/TLB 效应和能耗。
6. **完整并发正确性证明：** 当前边界断言与运行测试不能覆盖所有状态交错。

### 6.3 开发与验证经验

**第一，提示词应先约束接口和状态不变量。** 例如“实现 RR”过于宽泛，而“队尾入队、pick_next 不出队、出队后节点自环、rq 与 proc_num 一致”能够直接限制错误实现的空间。

**第二，迁移不能只搜索待填注释。** 本次除显式函数缺失外，还发现 SLOB 修复、COW 接口、用户态 RV64 参数传递和汇编切换等依赖。如果只补 `YOUR CODE`，可能编译成功却在生命周期回归中失败。

**第三，实际工具链比旧文档假设更重要。** 新 GCC 对指令扩展、类型使用更严格，新 QEMU/OpenSBI 暴露了入口和页表问题。应读取真实版本并定位问题，而不是通过关闭错误检查掩盖它们。

**第四，官方评分和行为验证互补。** 60/60 表明规定测试通过；短窗口的比例偏差仍需要解释，32 子进程的回收问题也需要额外测试才能发现。不能用一条 PASS 替代所有验证。

**第五，报告必须保留真实失败与证据。** 本报告保留原始环境截图、原始日志节选与独立绘制的说明图，并保留短窗口偏差。这样报告才能被其他成员复核，而不是只展示看似完美的结果。

### 6.4 最终完成情况

| 项目 | 状态 |
|------|------|
| 前序依赖迁移与框架更新 | 完成 |
| RR 调度模块 | 完成 |
| Stride 调度模块 | 完成 |
| 当前工具链编译与 QEMU 启动 | 通过 |
| 官方评分 | 60/60 |
| 调度边界与进程回归 | 通过 |
| Challenge 1：FIFO / SJF 与定量对照 | 已实现并验证；非抢占死循环限制单独记录 |
| Challenge 2：教学版 CFS | 已实现；边界、公平性与用户进程回归通过 |



