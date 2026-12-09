# Lab6 小组提示词

第 6 组 · 进程调度

| 成员 | 学号 | 负责内容 |
|---|---|---|
| 董朝阳（组长） | 2411870 | 前序依赖迁移、调度框架、构建启动兼容、集成评分与扩展测试 |
| 张旭 | 2411292 | RR；Challenge 1 的 FIFO、SJF 与定量对照 |
| 王炳環 | 2412219 | Stride；Challenge 2 的教学版 CFS 与公平性验证 |

三个必做模块和两个 Challenge 分别成节。源码路径相对于 `lab6_new`；关键代码直接引用当前源码，运行证据链接到报告随附日志。

## 一、调度框架准备与 Lab5 依赖迁移

**负责人：董朝阳（2411870）。**

### 模块功能描述

Lab5 已完成用户进程运行和系统调用，Lab6 在其基础上引入调度类。迁移必须保留 Lab6 的新接口，同时补齐内存、进程、异常、COW、用户态参数传递和汇编切换依赖。目标是让同一公共框架承载不同策略，而不是继续用旧版全局进程表遍历替代新算法。

| 范围 | 功能与验收约束 |
|---|---|
| `alloc_proc()` | PCB 清零，初始化队列与堆节点；新进程不提前入队 |
| `interrupt_handler()` | 安排下一次时钟、累计 ticks、转发当前进程节拍 |
| `sched_init()` | 绑定调度类并初始化运行队列，默认 Stride |
| `wakeup_proc()` / `schedule()` | 维护可运行状态与队列成员关系；idle 不进普通队列 |
| 前序依赖 | 保持用户态调用约定、COW、退出回收与内存计数正确 |
| 验收 | 干净构建、内存自检、官方评分、forktest 和 waitkill |

### 最终提示词

```text
[PROMPT]

请审查 Lab5 到 Lab6 的迁移边界，先建立 proc、trap、vmm/pmm、syscall、
汇编入口和调度类之间的依赖表，再提交最小必要改动。保留 Lab6 的接口与
测试约定，不使用 Lab5 目录整体覆盖，也不通过空函数绕过前序依赖。

[RELY]

读取 kern/process/proc.[ch]、kern/trap/trap.c、trapentry.S、kern/schedule/sched.[ch]、
内存管理接口、用户态 syscall 封装和 Makefile；核对 Lab5 的 COW 与 SLOB 依赖。

[GUARANTEE]

保持 Lab6 调度类契约、系统调用编号和评分条件；保留原作者注释。
运行进程被选择后出队，睡眠/退出进程不重新入队，idle 不进入普通队列。

[SPECIFICATION]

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


### 实现迭代过程


#### 第一次迭代：补回前序依赖并接入框架

**本轮提示词：**

```text
初始编译在 trap.c 报 interrupt_handler 和 exception_handler 未声明。请对照
Lab5 实现列出依赖闭包，迁移异常、系统调用、内存和进程实现，保留 Lab6 的
调度字段、时间查询和优先级接口。完成 PCB 初始化、节拍转发和公共 schedule。
同时检查 RV64 用户参数是否被 lw 截断；不能添加空函数来通过编译。
```

**现象与处理：** 初始骨架缺少前序实现。迁移后，补充 `proc.h` 等声明、修正 `kva2page` 参数类型，并为工具链显式声明 Zicsr/Zifencei 指令扩展。用户态系统调用使用显式64位寄存器参数，避免旧式可变参数加载方式带来的截断风险。

**关键代码：** 公共调度在关中断区间内完成入队、选择、出队和必要的切换。下列为当前完整版本，其中 SJF 的 burst 更新在后续 Challenge 阶段接入。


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

**结果：** 缺失依赖得到补齐，构建继续推进；启动和生命周期正确性仍需后续验证，不能把链接成功当作实验完成。


#### 第二次迭代：定位固件入口与分页切换

**本轮提示词：**

```text
链接已完成但内核没有正常输出。请沿 QEMU → OpenSBI → entry.S → kern_init
逐段定位：核对下一阶段入口、开启 satp 时执行地址是否仍可访问、高地址跳转
和临时映射撤销时机。再检查 Sv39 非叶 PTE 的 U/A/D 保留位，不删除自检。
```

**现象与定位：** 原启动方式下 OpenSBI 的 Next Address 为0；切换为 `-kernel bin/ucore.img` 后入口正确，但分页开启时仍需要覆盖当前物理 PC。入口代码增加临时恒等映射，在跳到高地址后撤销。随后修正非叶 PTE 权限，只保留有效位，并同步将旧自检改为检查非叶 U/A/D 为零。

**结果：** 启动经过物理页、页表、SLOB 和虚拟内存自检，进入 `stride_scheduler` 与用户程序。该阶段修改的是启动和架构兼容假设，未改写调度评分条件。完整记录见 [启动日志](evidence/stride-final.log)。


#### 第三次迭代：退出回收与整合验收

**本轮提示词：**

```text
forktest 已打印成功，但最终空闲页检查失败。请追踪用户页、页表、内核栈、
PCB 和 SLOB 页的释放，比较 Lab5 已修复的分配器；不要只修改断言期望值。
修复后重新运行 forktest、waitkill 和官方评分，保留进程退出与内存检查输出。
```

**现象与修复：** 初版迁移遗漏了 Lab5 的 SLOB 空页回收及有效分配统计修复，导致大量进程退出后统计不一致。补齐块合并、空页归还和实时计数后，两项生命周期回归通过。

**验证结果（日志节选）：**

```text
forktest pass.
all user-mode processes have quit.
init check memory pass.
```

官方最终复测为 `Total Score: 60/60`。证据：[forktest](evidence/stride-forktest.log)、[waitkill](evidence/stride-waitkill.log)、[官方评分](evidence/grade-challenge-final.log)。


## 二、Round Robin 调度算法

**负责人：张旭（2411292）。**

### 模块功能描述

在 `kern/schedule/default_sched.c` 实现 `RR_init`、`RR_enqueue`、`RR_dequeue`、`RR_pick_next`、`RR_proc_tick`。使用双向链表队尾入队、队首选择；合法剩余时间片保留，耗尽或异常值重置。`pick_next` 不删除节点，`proc_tick` 不直接切换进程。出队后节点恢复自环，`rq` 和 `proc_num` 同步维护。

### 最终提示词

```text
[PROMPT]

请基于现有 sched_class 实现 RR，并先给出接口前置条件与后置条件。
不要假定调用者总会补齐初始化：RR_init 应使空队列、计数、堆指针及最大
时间片均处于合法状态。说明为什么链表节点自环与 memset 清零不是一回事。

[RELY]

基于 sched.h、proc.h、list.h 和 schedule() 的调用顺序；查看官方 RR 断言。
使用 priority.c、tools/test_lab6_edges.c 和 tools/verify_lab6.py 验证。

[GUARANTEE]

保留 RR_scheduler 名称和官方测试接口；不修改评分判断。
RR 不使用 lab6_priority 决定份额，单位为 tick 而非毫秒。

[SPECIFICATION]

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


### 实现迭代过程


#### 第一次迭代：实现五个回调并保持队列契约

**本轮提示词：**

```text
先明确 enqueue/pick_next/dequeue 的职责，再实现 RR。用 A、B、C 的入队、
运行、重新入队轨迹核对 FIFO 顺序；说明 list_add_before 作用于哨兵节点时
为什么是队尾插入。初始化必须独立建立最大时间片，不能只依赖 sched_init。
```

**实现要点：** 在初始化函数中显式设置最大时间片，使直接调用该类的单元测试同样成立。入队使用归属和空节点断言；只在时间片不合法时补满。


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

**阶段结果：** 五个接口接入公共框架。没有记录到一轮独立的“RR 算法错误修复”，后续重点是契约和行为验证。


#### 第二次迭代：空队列、剩余时间片和节点复用

**本轮提示词：**

```text
补充空队列、负/零/超上限时间片、合法剩余时间片的测试。先出队再入队，
验证队尾顺序与节点复用；检查计数归零和 rq 清空。连续处理零时间片时
不得递减为负数，proc_tick 只能置 need_resched。
```

**关键代码：**


```c
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && !list_empty(&proc->run_link));
    assert(rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}
```



```c
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0) proc->time_slice--;
    if (proc->time_slice == 0) proc->need_resched = 1;
}
```

**验证：** 边界断言检查了队列顺序、合法剩余片保留、非法值重置以及空队列返回 NULL。受测启动输出 `[Test Lab6 edge cases] PASS`；源码见 [边界测试](evidence/test_lab6_edges.c)。


#### 第三次迭代：等份额对照与全局回归

**本轮提示词：**

```text
在临时副本把 priority 的全局退出门限改为10000，与 Stride 使用同一组
1～5权重输入比较。报告实际 acc 和归一化计数，不因为输入权重不同就预期
RR 得到1:2:3:4:5。运行结束后恢复正式参数并核对生命周期检查。
```

**结果：** 2026-12-09 用户回看的 RR 长窗口日志中，五个 acc 为3916000、4092000、3904000、4012000、4024000；归一化约为1.000、1.045、0.997、1.025、1.028。最终输出 `sched result: 1 1 1 1 1`，支持等时间片分配的预期。不同批次的总循环数不用于直接比较吞吐率。

证据：[本轮 RR 长窗口](evidence/20261209/rr-priority-10s.log)、报告5.6节真实截图。


## 三、Stride Scheduling 调度算法

**负责人：王炳環（2412219）。**

### 模块功能描述

在 `kern/schedule/default_sched_stride.c` 使用 PCB 内嵌斜堆节点维护候选集合，选择累计 stride 最小的进程，增加与有效权重成反比的步长，再由框架立即出队。处理零权重、极大权重、计数回绕、非根删除和节点复用。回绕比较依赖有效差值小于半个模空间的窗口，不能声称对任意长时间睡眠都成立。

### 最终提示词

```text
[PROMPT]

请在不改变公共选择/出队契约的前提下实现 Stride。先用两个权重为 1、3
的进程推导累计值相近时，调度次数为何约为 1:3，再说明整数除法、短时
启动开销、睡眠和任务退出会破坏哪些推导前提。

[RELY]

读取 skew_heap.h、proc.h、sched.h、sched.c、default_sched_stride.c 和 priority.c。
复用斜堆插入/删除接口，测试使用 test_lab6_edges.c 与 verify_lab6.py。

[GUARANTEE]

保持 stride_scheduler 名称；默认构建使用 Stride，完整保留 RR。
pick_next 不出队，更新键后公共框架立即 dequeue，不继续按旧堆序操作。

[SPECIFICATION]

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


### 实现迭代过程


#### 第一次迭代：斜堆接入与权重步长

**本轮提示词：**

```text
明确比较器、内嵌节点与 PCB 转换关系，完成五个 Stride 回调。检查选中
进程更新累计值后立即出队的调用顺序。priority=0按1处理，极大priority使
整数商为0时令步长至少为1，避免任务累计量停滞。
```

**关键代码：**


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

**阶段结果：** 调度类完成绑定，选择与公共出队契约一致；比例与极端输入由后续测试分别验证。


#### 第二次迭代：回绕与堆节点边界

**本轮提示词：**

```text
用0xfffffff0与0x10构造回绕顺序，验证无符号直接比较的反例。检查
BIG_STRIDE小于2^31、比较器返回-1/0/1。增加非根删除、所有节点删除后
堆根为空、删除节点重新插入的断言，明确模差比较的窗口限制。
```

**关键代码：**


```c
static int proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *pa = le2proc(a, lab6_run_pool);
    struct proc_struct *pb = le2proc(b, lab6_run_pool);
    uint32_t delta = pa->lab6_stride - pb->lab6_stride;
    if (delta == 0) return 0;
    return (delta & 0x80000000U) ? -1 : 1;
}
```

**结果：** 边界集同时覆盖零/极大优先级、回绕和节点复用，输出通过。这一阶段是边界验证，没有记录到需要虚构的独立崩溃或修复轮次。证据：[边界测试源码](evidence/test_lab6_edges.c)。


#### 第三次迭代：解释短窗口并验证长期比例

**本轮提示词：**

```text
原版 priority 未严格输出1:2:3:4:5。先检查 MAX_TIME 的含义、任务启动
顺序及输出开销，不立即判定算法错误，也不改写期望结果。保留原版门限，
只在临时副本延长到10000，对比原始 acc、归一化值和整数化 sched result。
```

**观察与处理：** 原版使用全局 `gettime_msec()>MAX_TIME` 判断退出，不保证每个任务独立运行相同时长。不同运行出现过 `1 2 3 4 4`、`1 1 2 3 3` 和 `1 2 2 3 3`；这些记录保留为实际有限窗口结果。

**本轮长窗口结果：** 2026-12-09 回看日志的五个 acc 为1432000、2712000、3984000、5340000、6632000，最大/最小约4.631，整数化输出为 `1 2 3 4 5`。结果支持按权重增长的趋势，但不等于精确无误差份额。证据：[本轮 Stride 长窗口](evidence/20261209/stride-priority-10s.log)。


## 四、Challenge 1：FIFO、预测 SJF 与定量对照

**算法负责人：张旭（2411292）；集成与测试：董朝阳（2411870）。**

### 模块功能描述

新增 `fifo_sched_class` 和 `sjf_sched_class`。FIFO 按入队顺序选择，SJF 按下一次 CPU burst 的估计值稳定排序，均为非抢占策略。新进程估计初值为5 tick，在调度边界使用旧估计和实测 burst 的均值更新。固定负载测试直接调用实际内核回调，比较等待、周转、响应和派发计数；它不等同于真实进程墙钟基准。

### 最终提示词

```text
[PROMPT]

请在同一 ucore 调度框架内实现非抢占 FIFO 与预测 SJF。明确“先到”的含义
是进入就绪队列的顺序；SJF 按估计 CPU burst 排序，同值稳定处理。实际
系统不能预知任务长度，请给出初值、测量粒度和指数平滑更新规则，并说明
CPU burst 与整个进程生命周期的区别。不要通过隐藏抢占把 FIFO 变成 RR。

[RELY]

在 kern/schedule/sched_challenge.c 使用统一调度类和链表；PCB 保存估计与实测burst。
schedule 调用 sjf_finish_burst；test_challenges.c 重放受控事件；verify_challenges.py 做用户进程回归。

[GUARANTEE]

保持真正的非抢占语义；不把隐含时间片加到 FIFO/SJF。
准确时长仅由受控测试夹具提供，实际任务不预知长度；相同估计维持到达次序。

[SPECIFICATION]

设计三个对照：全部同时到达、短任务陆续到达、初始估计完全相同。用相同
需求量运行五种策略，记录每个任务的 arrival、first、finish、service，
计算 response=first-arrival、turnaround=finish-arrival、
waiting=turnaround-service。记录任务切换次数并说明是否计算首次派发。

让测试直接调用内核中的实际调度回调，给固定输入建立独立的手算基准。
另行运行真正的用户进程验证系统集成。若原版 waitkill 的死循环使非抢占
策略无法继续，记录有界超时并解释饥饿原因，不能把超时标成回归通过。
```


### 实现迭代过程


#### 第一次迭代：实现非抢占队列与 burst 预测

**本轮提示词：**

```text
复用队列初始化、插入、删除、队首选择。FIFO只做队尾插入；SJF按估计
稳定插入。时钟累计实际burst，调度边界平滑更新估计。说明睡眠进程此时
不再入队也需要完成估计更新；零tick测量不应直接将估计降为0。
```

**实现：** `nonpreempt_tick()` 只记账；`sjf_finish_burst()` 在公共 `schedule()` 中处理当前进程。下面代码以64位中间值计算均值，避免两个32位计数直接求和溢出。


```c
void sjf_finish_burst(struct proc_struct *p) {
    if (p->sched_burst_ticks) {
        uint64_t estimate = p->sched_burst_estimate ? p->sched_burst_estimate : 5;
        p->sched_burst_estimate = (estimate + p->sched_burst_ticks + 1) / 2;
    }
    p->sched_burst_ticks = 0;
}
```



```c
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

**结果：** 两个算法均可通过构建和有限任务运行，并保留了稳定排序和归属计数约束。


#### 第二次迭代：区分死循环饥饿与实现错误

**本轮提示词：**

```text
FIFO运行原版waitkill停在child 1。请阅读该用户程序，确认是否存在永不
yield的循环；不要为了通过测试加入隐含抢占。将无限循环场景设置有界
超时，并明确它是策略限制。另用有限任务和forktest检查真实退出与回收。
```

**实际问题：** 最初通用验证流程将所有策略的 waitkill 都当作必须正常结束的用例，FIFO 运行到无限循环后超时。检查发现该程序的另一个子进程必须获得 CPU 才能执行 kill，而非抢占策略不会强制让出。

**调整：** 测试改为8秒有界观察，并检查已经到达 `child 1.`、未出现成功终止标记且无 panic。FIFO/SJF 的此项结果写为预期饥饿，不列作 waitkill 通过；两者的 priority 和 forktest 则必须正常退出。

```text
fifo waitkill: EXPECTED non-preemptive starvation (8s bound)
sjf waitkill: EXPECTED non-preemptive starvation (8s bound)
```

证据：[FIFO现场](evidence/fifo-waitkill-nonpreempt.log)、[SJF现场](evidence/sjf-waitkill-nonpreempt.log)。


#### 第三次迭代：指标比较与估计失准对照

**本轮提示词：**

```text
固定服务需求[20,2,4,1,3]，分别测试全部同时到达、按[0,2,4,6,8]到达、
SJF估计全为5。记录arrival/first/finish/service并计算三种时间指标。
给FIFO和理想SJF建立独立手算断言，不只检查PASS；解释短任务未到达及
估计失准为何使SJF收益下降，避免据一组负载宣布某算法普遍最好。
```

**结果（受控 tick 重放）：**

| 负载 | FIFO 平均等待 | SJF 平均等待 | 结论 |
|---|---:|---:|---|
| 同时到达，准确估计 | 19 | 4 | 短任务优先缓解护航效应 |
| 分批到达，准确估计 | 15 | 14 | 已运行的长任务不会被新短任务抢占 |
| 同时到达，估计全为5 | 19 | 19 | 未知时长时不能得到理想 SJF 收益 |

脚本逐项断言 FIFO 等待19、理想 SJF 等待4、未知估计 SJF 等待19。五种算法的完整数据见 [指标JSON](evidence/challenge-metrics.json) 和 [逐任务日志](evidence/challenge-replay.log)。派发计数包含首次执行，不是实际切换耗时。


## 五、Challenge 2：教学版 CFS

**算法负责人：王炳環（2412219）；集成与测试：董朝阳（2411870）。**

### 模块功能描述

以64位 `sched_vruntime` 表示累计虚拟时间，每实际运行一个 tick 增加 `2^20 / weight`。队列按虚拟时间有序插入，选择最小值；`min_vruntime` 单调推进，新任务及睡眠唤醒时限制历史优势。权重限制在1～1024，目标周期至少12 tick，每次分配至少1 tick，超过公平粒度或时间片耗尽时请求重调度。

本实现使用有序链表、tick粒度和实验优先级映射，不实现完整 Linux 红黑树、nice 表、组调度、多核负载均衡及唤醒瞬间抢占。

### 最终提示词

```text
[PROMPT]

请实现单核教学版 CFS，先比较它和现有 Stride 的计费时机：实际执行时间
记账与每次选中固定收费，在主动让出或短 burst 场景下有什么不同？
保持 sched_class 五接口，使用独立的64位 vruntime 和单调 min_vruntime。

[RELY]

读取 sched_challenge.c、proc.h、sched.h 和公共 schedule；运行任务已出队。
结合经典 CFS 的虚拟运行时间与 min_vruntime 思想，复用已验证的队列辅助函数。

[GUARANTEE]

不能把 Stride 改名为 CFS；必须按实际运行 tick 记账。
明确教学简化和64位计数回绕未验证的边界；默认构建仍保留 Stride。

[SPECIFICATION]

请解释运行进程已出队时如何计算全体 runnable 的最小虚拟时间，以及
enqueue、pick_next、proc_tick 分别在哪些条件下推进或使用基线。构造
“任务睡眠很久后返回”和“运行过程中修改权重”的反例，防止历史信用
无限累积或使用过时权重。给出目标周期、最小粒度和请求抢占的准确条件。

先以有序链表实现可读版本，明确其复杂度与 Linux 红黑树版本的差异。
验证零权重、极大权重、空队列、非根移除、基线单调性和长期权重份额；
还必须通过真实用户进程的 priority、forktest 和 waitkill。不得宣称支持
本实现没有提供的多核负载均衡、组调度、纳秒记账或完整 Linux nice 语义。
```


### 实现迭代过程


#### 第一次迭代：虚拟运行时间与单调基线

**本轮提示词：**

```text
实现独立的64位vruntime，不能复用Stride的按选择次数计费。说明当前进程
已出队时如何结合当前值与等待队首推进min_vruntime；唤醒任务先限制到
基线，再按键插入。对空队列、零权重与极大权重明确处理。
```

**关键代码：** 入队将历史虚拟时间提升到队列基线，随后稳定插入。当前运行进程的键在队外更新，因此不会原地破坏有序链表。


```c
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

**阶段结果：** 队列结构与记账字段接入，后续分别检查份额和真实进程控制。没有记录到需要宣称的 CFS 独立算法修复。


#### 第二次迭代：权重时间片、抢占条件和边界断言

**本轮提示词：**

```text
选择最小vruntime任务，按当前有效权重总和计算目标周期份额，最低1tick。
运行时逐tick记账，时间片耗尽或领先队首超过粒度才置重调度请求。构造
零/极大权重、历史睡眠返回、运行中权重变化及基线不倒退的验证。
```

**关键代码：** 每次 tick 重新读取有效权重；权重变化影响后续记账，时间片在下一次选择时重新计算。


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

**已执行验证：** 边界断言检查零权重、极大权重、空队列和唤醒基线；同一测试对象由零权重切换为极大权重后检查下一 tick 增量。长期公平性循环逐 tick 检查基线不下降。这里是受控回调测试，不声称已覆盖所有用户态动态权重或睡眠交错。


#### 第三次迭代：公平性与实际用户进程验收

**本轮提示词：**

```text
对权重1～5执行15000tick受控测试，比较各任务获得的tick。再运行真实
priority、forktest、waitkill和10000门限priority。将精确tick份额与用户
循环acc分开报告，最后复测原有RR/Stride及官方评分，防止扩展破坏必做模块。
```

**受控测试结果：**

```text
[CFS 15000 ticks] 1000 2000 3000 4000 5000 PASS
[Challenge tests] ALL PASS
```

两行从完整日志中节选，中间逐任务指标另见原始记录。真实 CFS 用户进程的 priority、forktest、waitkill 均正常退出并通过内存检查。2026-12-08 的长窗口比值为1.000、1.969、3.047、4.064、5.109；2026-12-09用户截图复测为1.000、1.989、3.013、4.032、5.067，按批次独立记录。

**最终结果：** `ALL CHALLENGE CHECKS PASSED`；原有补充测试通过；官方评分仍为60/60。证据：[Challenge汇总](evidence/challenge-final-summary.log)、[CFS长窗口](evidence/cfs-priority-10s.log)、[CFS waitkill](evidence/cfs-waitkill.log)、[官方评分](evidence/grade-challenge-final.log)。


## 六、统一复现与结果边界

在 Ubuntu 的 `lab6_new` 根目录执行：

```bash
make clean
make -j4
make qemu
make grade
python3 tools/verify_lab6.py
python3 tools/verify_challenges.py
```

切换策略先清理目标文件，例如 `make clean` 后执行 `make SCHED=cfs`；可选值为 `stride`、`rr`、`fifo`、`sjf`、`cfs`。正式默认是 Stride。补充脚本在临时副本构建和运行，长期priority门限只在临时副本修改。



