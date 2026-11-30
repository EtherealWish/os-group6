# Lab5 实验报告　用户进程

第 6 组

## 一、实验目的与分工

Lab4 已经能创建和切换内核线程。Lab5 在这套机制上增加用户进程，让它有自己的地址空间，能够发起系统调用，也能创建子进程并等待其退出。我们用内嵌的 `exit` 程序走通了第一次进入用户态、父子进程运行和资源回收这条线，再用双层 GDB 观察一次系统调用前后的特权级和寄存器变化。

| 姓名 | 学号 | 负责内容 |
|---|---|---|
| 董朝阳（组长） | 2411870 | 系统调用入口与分发、让出与终止、整合构建和课程评分，另做 COW 扩展 |
| 张旭 | 2411292 | 用户程序装载与首次进入用户态，检查 ELF 段权限、BSS、页表、用户栈和初始 Trap frame，说明用户程序的预加载时机 |
| 王炳環 | 2412219 | 进程复制、等待与退出回收，检查父子隔离、退出码和资源回收 |

## 二、实验环境

在 WSL2 Ubuntu 24.04.5 下构建，目标平台为 RV64 Sv39。交叉工具链是 SiFive GCC 10.2.0 和 Binutils 2.35，模拟器使用 QEMU 4.1.1、OpenSBI v0.4，虚拟机配置为 virt 单核、128 MiB。双层调试使用宿主 GDB 15.1 和 RISC-V 交叉 GDB 10.1。

代码以 2026 年课程的 Lab5 框架为基础，沿用 Lab4 的进程初始化、上下文切换和调度框架。物理页分配使用课程自检对应的 First-Fit，PCB 等小对象通过 `kmalloc()` 分配。

## 三、从开机到第一个用户进程退出

`kern_init()` 初始化内存和 Trap 入口，随后调用 `proc_init()`，把启动时的执行流登记为 idle，再创建 init。idle 发起调度后，init 在 `init_main()` 中调用 `kernel_thread(user_main, NULL, 0)`，创建负责启动用户程序的线程。

```text
kern_init → proc_init → cpu_idle → schedule
  → init_main → kernel_thread(user_main)
  → user_main → kernel_execve → do_execve → load_icode
  → forkrets → __trapret → sret → 用户程序 _start
```

`user_main` 先以 S 态线程运行。`do_execve()` 为当前进程装入 ELF，换上用户页表和初始 Trap frame。整个过程沿用原来的 PCB、PID 和父子关系。

默认程序 `exit` 从 `_start` 进入用户库，再调用自己的 `main()`。程序通过 `ecall` 使用 `fork`、`wait` 和 `exit`。退出发生后，init 回收剩余的子进程，并检查进程链表和内存占用有没有回到创建用户线程之前的数值。

## 四、四个模块的实现

### 1. 系统调用和 Trap 返回

一次调用从 `user/libs/syscall.c` 开始。用户库把调用号放进 `a0`，参数放进 `a1` 至 `a5`，再执行 `ecall`。`trapentry.S` 保存进入内核时的现场，`trap()` 在分发期间把当前帧挂到 `current->tf`，内核的 `syscall()` 就能从这里读到调用号和参数。调用号按 64 位检查。分发表越界或对应槽位为空时，`syscall()` 把 `-E_INVAL` 写入 `tf->gpr.a0`。合法调用的结果也写回这个字段。

在 `exception_handler()` 中，U 态 `ecall` 会让 `tf->epc` 加 4。这样 `sret` 回到用户态后执行的是下一条指令。COW 写故障修好页表后要重试原来的 store，因此保留触发故障的指令地址。

内核里的 `sys_*` 主要负责把寄存器参数转成已有的内核接口。比如 `sys_fork()` 把当前 Trap frame 和帧里保存的用户 SP 交给 `do_fork()`。`sys_wait()` 把 PID 和写回地址交给 `do_wait()` 检查。`sys_getpid()` 可以直接读 `current->pid`，`sys_putc()` 转给控制台，`sys_pgdir()` 输出当前进程的页表。进程接口检查各自需要的参数和状态。

```c
void syscall(void)
{
    struct trapframe *tf = current->tf;
    uint64_t number = tf->gpr.a0;
    uint64_t args[] = {
        tf->gpr.a1, tf->gpr.a2, tf->gpr.a3, tf->gpr.a4, tf->gpr.a5,
    };
    int ret = -E_INVAL;
    if (number < NUM_SYSCALLS && syscalls[number] != NULL)
    {
        ret = syscalls[number](args);
    }
    tf->gpr.a0 = ret;
}
```

`SAVE_ALL` 用 `csrrw sp, sscratch, sp` 交换两个寄存器。从 U 态陷入时，`sscratch` 里存的是内核栈顶，因此交换后 CPU 改用内核栈，原用户 SP 暂存在 `sscratch`。从 S 态陷入时，交换得到的 `sp` 为 0，入口从 `sscratch` 取回原内核 SP。随后减小 `sp` 分配 Trap frame，把原 SP 写进帧，并清零 `sscratch`。

```asm
    csrrw sp, sscratch, sp
    bnez sp, _save_context

_restore_kernel_sp:
    csrr sp, sscratch
_save_context:
    addi sp, sp, -36 * REGBYTES
```

`RESTORE_ALL` 从帧里读出 `sstatus` 和 `sepc`。当 `SPP=0` 时，`sp + 36 × REGBYTES` 算出分配这份帧之前的内核栈顶，写入 `sscratch`，供下一次 U 态陷入使用。当 `SPP=1` 时，`sscratch` 设为 0。下面代码中的 `s0`、`s1` 分别保存读出的 `sstatus`、`sepc`。

```asm
    andi t0, s0, SSTATUS_SPP
    bnez t0, 1f
    addi t0, sp, 36 * REGBYTES
    j 2f
1:
    li t0, 0
2:
    csrw sscratch, t0
    csrw sstatus, s0
    csrw sepc, s1
```

课程注入的系统调用检查给了一份初始 `epc=0x1000` 的帧。它先将 `a0` 设为 `SYS_getpid`，检查 `epc` 变为 `0x1004`，返回值等于当前 PID。随后把调用号改为 0，检查返回 `-E_INVAL`。

```c
assert(tf.epc == 0x1004);
assert((int)tf.gpr.a0 == current->pid);
tf.gpr.a0 = 0;
exception_handler(&tf);
assert((int)tf.gpr.a0 == -E_INVAL);
```

### 2. 装入 ELF 并首次进入用户态

`user_main()` 选择内核镜像中的用户程序，普通启动选择 `exit`，评分时由构建参数指定用例。`kernel_execve()` 调用 `do_execve()`，成功后用 `forkrets(current->tf)` 进入 Trap 返回路径。Lab4 的 `kernel_thread()` 给子线程准备的是 S 态运行现场，这里装载成功后换成了 U 态现场。

`load_icode()` 读取 `PT_LOAD` 段，检查文件范围，按 ELF 标志建立 VMA 和用户页表。处理各段时记录 `e_entry` 是否落在可执行段内，装完后检查这个结果。每个新页先清零，再复制它与文件数据重叠的部分。因此 `p_memsz` 超出 `p_filesz` 的字节保持为零，覆盖了 BSS。用户栈独立登记为可读写区间，初始映射栈顶下方四页。

如果段从页面中间开始，`first` 取页起点和段起点中较大的地址，`last` 取页末尾和文件数据末尾中较小的地址。只有 `first < last` 时才拷贝。目标页内偏移是 `first - va`，源文件偏移是 `p_offset + (first - p_va)`。

`load_icode()` 按页分配和复制的代码如下。

```c
uintptr_t end = ph.p_va + ph.p_memsz;
uintptr_t file_end = ph.p_va + ph.p_filesz;
for (uintptr_t va = ROUNDDOWN(ph.p_va, PGSIZE); va < end; va += PGSIZE)
{
    struct Page *page = pgdir_alloc_page(mm->pgdir, va, perm);
    if (page == NULL)
    {
        ret = -E_NO_MEM;
        goto failed;
    }
    unsigned char *dst = page2kva(page);
    memset(dst, 0, PGSIZE);
    uintptr_t first = va < ph.p_va ? ph.p_va : va;
    uintptr_t last = va + PGSIZE < file_end ? va + PGSIZE : file_end;
    if (first < last)
    {
        memcpy(dst + (first - va), binary + ph.p_offset + (first - ph.p_va),
               last - first);
    }
}
```

装载成功后，帧中的 `sp` 为 `USTACKTOP`，`epc` 为 ELF 的 `e_entry`，`SPP=0`，`SPIE=1`。恢复现场时，`__trapret` 把 `epc` 写入 `sepc`。执行 `sret` 后，CPU 以 U 态在用户栈上开始执行 ELF 入口。

```c
memset(tf, 0, sizeof(*tf));
tf->gpr.sp = USTACKTOP;
tf->epc = elf.e_entry;
tf->status = SSTATUS_SPIE | SSTATUS_SUM;
```

`do_execve()` 在旧页表下读取 ELF 并建立新映像。装载成功后，才切换 `satp`、刷新 TLB 和指令流，再释放旧地址空间。截断 ELF 会在装载阶段返回错误，原程序可以继续运行。

`testbss` 先检查全局数组初值为零，再写入并读回。两项检查完成后，用例执行越界写入，触发原因码为 15 的存储页故障。补充用例还先交给 `exec` 一份截断的 ELF，确认旧程序继续运行，再装入有效 ELF，由父进程等到新程序的退出码 77。

```text
Making sure bss works right...
Yes, good.  Now doing a wild write off the end...
testbss may pass.
user exception: cause 15, epc 0x8005d2, address 0xc02000
```

### 3. 复制进程

`do_fork()` 先为子进程准备 PCB 和内核栈，再调用 `copy_mm()` 和 `copy_thread()`。完整准备好后才分配 PID、登记哈希表和亲属链、把子进程设为可运行。中间步骤出错时，按已取得的资源回收，调度器看不到半建成的子进程。

`copy_thread()` 把父进程的 Trap frame 复制到子进程栈上，并把子帧的 `a0` 设为 0。父进程从系统调用得到的是 `do_fork()` 返回的子 PID，所以父子从同一个 `fork()` 调用点继续执行时，能用返回值分开走。父进程陷入后 `epc` 已前移，子帧复制的是这个地址，所以两边返回后都从 `ecall` 的下一条指令开始。子进程的 `context.ra` 则先指向 `forkret`，第一次被调度时从那里接上 Trap 返回。

```c
static void
copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf)
{
    uintptr_t stack_top = proc->kstack + KSTACKSIZE;
    proc->tf = (struct trapframe *)stack_top - 1;
    *proc->tf = *tf;
    proc->tf->gpr.a0 = 0;
    // A new kernel thread leaves the frame above its working stack.
    proc->tf->gpr.sp = (tf->status & SSTATUS_SPP) && esp == 0
                        ? (uintptr_t)proc->tf : esp;

    // 首次切换进入 forkret，由 forkrets 使用新栈上的帧执行 Trap 返回。
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)proc->tf;
}
```

`copy_mm()` 决定地址空间如何继承。父进程有用户地址空间时，`CLONE_VM` 路径共用一个 `mm_struct` 并增加其引用。普通 fork 建立独立的 `mm_struct` 和根页表，由 `dup_mmap()` 复制 VMA，再由 `copy_range()` 建立子进程的页映射。本组实现用 COW 延迟复制可写页。子进程有自己的页表，可以与父进程先共享同一物理页，写入时再分开。补充用例中子进程把变量从 7 改到 19，父进程最后仍读到 7。

### 4. 退出、等待和调度

`do_exit()` 先切回启动页表，再解除当前进程对用户地址空间的引用，最后一个引用消失时释放用户映射和页表。随后记录 `exit_code`，把进程设为 `PROC_ZOMBIE`，唤醒正在等子进程的父进程，并把尚未回收的子进程交给 init。退出线程用自己的内核栈完成最后一次调度，PCB 和内核栈由等待方回收。

```c
struct mm_struct *mm = current->mm;
if (mm != NULL)
{
    current->pgdir = boot_pgdir_pa;
    switch_pgdir(boot_pgdir_pa);
    current->mm = NULL;
    if (mm_count_dec(mm) == 0)
    {
        release_mm(mm);
    }
}

current->state = PROC_ZOMBIE;
current->exit_code = error_code;
struct proc_struct *parent = current->parent;
if (parent->wait_state == WT_CHILD)
{
    wakeup_proc(parent);
}
```

`do_wait()` 可以等待指定 PID，也可以等待任一子进程。有子进程但暂时没有僵尸可收时，父进程设为 `PROC_SLEEPING`，以 `WT_CHILD` 标记等待，唤醒后再检查。有退出码缓冲区时，找到僵尸后先写回退出码，成功后再摘掉哈希和亲属链接，释放内核栈及 PCB。写回失败会保留僵尸，父进程换用合法地址后可以再次等待。

`do_wait()` 找到僵尸后的分支如下。

```c
if (child != NULL && child->state == PROC_ZOMBIE)
{
    if (code_store != NULL)
    {
        int ret = copy_to_user(current->mm, code_store, &child->exit_code,
                               sizeof(*code_store));
        if (ret != 0)
        {
            local_intr_restore(intr_flag);
            return ret;
        }
    }
    unhash_proc(child);
    remove_links(child);
    put_kstack(child);
    kfree(child);
    local_intr_restore(intr_flag);
    return 0;
}
```

补充测试用三种无效地址检查 `waitpid()` 的错误返回。换成合法地址后取到退出码 77，再等待同一个 PID 时得到 `-E_BAD_PROC`。这几条断言把写回失败、成功回收和回收后的状态连在一起。

```c
int status = 0;
assert(waitpid(pid, (void *)0x7fff0000) == -E_INVAL);
assert(waitpid(pid, (void *)0x7fffbffe) == -E_INVAL);
assert(waitpid(pid, (void *)&main) == -E_INVAL);
assert(waitpid(pid, &status) == 0 && status == 77);
assert(shared_value == 7);
assert(waitpid(pid, NULL) == -E_BAD_PROC);
```

`do_yield()` 设置 `need_resched`，在返回用户态前由 Trap 路径触发调度。时钟中断也会提出重调度请求。`do_kill()` 给目标设置 `PF_EXITING`，并唤醒处在可中断等待中的进程。目标在返回用户态前或在等待路径中检查标志并进入退出流程。课程用 `yield`、`spin`、`exit` 检查这些行为。

```c
int do_yield(void)
{
    current->need_resched = 1;
    return 0;
}

/* do_kill() 节选，目标已通过检查。 */
if (!(proc->flags & PF_EXITING))
{
    proc->flags |= PF_EXITING;
    if (proc->wait_state & WT_INTERRUPTED)
    {
        wakeup_proc(proc);
    }
    ret = 0;
}
```

## 五、规格和提示词

提示词按 Lab0.5 的四段式整理。`[PROMPT]` 交代负责的任务，`[RELY]` 列出已有接口和需要先读的代码，`[GUARANTEE]` 约定接口与修改范围，`[SPECIFICATION]` 写清调用前的条件、执行后的状态和用来检验它的用例。三位组员分别编写实现和测试两轮的提示词。

| 练习 | 规格里着重写的行为 | 对应检查 |
|---|---|---|
| 系统调用 | U 态 `ecall` 后 PC 前移 4 字节，合法编号按 ABI 传参和返回，非法编号得到错误码 | 注入断言、`hello`、`pgdir`、双层 GDB |
| 首次装载 | 段权限与 ELF 一致，BSS 清零，`sret` 到达 ELF 入口。装载失败后继续运行旧程序 | 默认 `exit`、`testbss`、截断与有效 ELF |
| 复制进程 | 父进程得到子 PID，子进程得到 0。两边看到同一份初始数据，后续写入彼此独立 | `forktest`、父子变量检查、分配失败回收 |
| 进程控制 | 退出者释放用户地址空间。父进程写回退出码后回收栈和 PCB。让出和终止通过实际调度生效 | `exit`、`yield`、`spin`、`waitkill`、`forktree` |
| 扩展一 · COW | fork 后先共享可写页，首次写入时分离，最后一份引用撤销时归还 | 对照物理页号、写权限和引用数，检查失败前后的页与进程状态 |
| 扩展二 · 预加载 | 分开说明 ELF 字节进入物理内存和用户页表映射建立的时刻 | 对照 Makefile、QEMU 装载地址和装载函数 |

`testbss` 检查装载后的内存内容，ELF 入口和用户栈则通过 `load_icode()` 准备的 Trap frame 核对。回收用例先让父进程读取退出码，再由 init 检查空闲页数和内核小对象的使用量。

## 六、编译与运行

在仓库根目录执行下列命令。构建前让 `PATH` 指向 RV64 交叉工具链和 QEMU 4.1.1。

```sh
make -C code clean
make -C code -j4
make -C code qemu
make -C code grade
```

默认启动加载 `exit`，运行结束后由 init 检查资源。

```text
kernel_execve: pid = 2, name = "exit".
exit pass.
init check memory pass.
```

课程评分注入进程创建、系统调用和进程控制检查，再运行 13 个用户程序，得分 **130/130**。补充的分配失败测试覆盖 4 个堆分配点和 6 个物理页分配点，断言失败后的进程链接、空闲物理页数和内核小对象占用回到测试前的状态。两组生命周期用例分别检查等待中的父进程被终止、多层进程树的回收，最后均通过 init 内存自检。

```text
Total Score: 130/130
grade_exit=0

EDGE: 4 heap and 6 page failure points restored resources and process links.
EDGE: fork isolation, unmapped and cross-page pointers, failed and successful exec passed.

kill parent ok.
kill child1 ok.
init check memory pass.
```

## 七、双层 GDB 调试

### 1. 跟踪一次 `sys_putc`

客体用交叉 GDB 加载内核符号，再通过 `add-symbol-file obj/__user_exit.out` 补上用户程序符号。宿主 GDB 通过 `--args` 启动带调试符号的 QEMU。两边记录的是同一条用户 `ecall`。

```text
GUEST ecall: pc=0x800136 syscall=30 arg=73 sp=0x7ffffee0
HOST delegated to S: scause=8 sepc=0x800136 stvec=0xffffffffc0200dec prior_pc=0x800136
GUEST syscall: kernel_sp=0xffffffffc04bcec0 saved_user_sp=0x7ffffee0 EPC=0x80013a SPP=0
HOST sret runtime: priv=1 SPP=0 SPIE=1 sepc=0x80013a
HOST sret completed: priv=0 sepc=0x80013a
GUEST resumed: pc=0x80013a a0=0 sp=0x7ffffee0
```

`ecall` 位于 `0x800136`，`a0=30` 对应 `SYS_putc`。QEMU 把这次异常委托给 S 态，写入 `scause=8` 和原 `sepc=0x800136`，按已有的 `stvec` 进入内核。内核将 `epc` 加 4。执行 `sret` 后，客体在 U 态从 `0x80013a` 继续，用户 SP 恢复为 `0x7ffffee0`，返回值为 0。

QEMU 的 TCG 先把客体指令翻译成宿主可执行的代码。`trans_ecall` 生成异常 helper 调用，执行到 helper 后由 `riscv_cpu_do_interrupt` 根据 `medeleg` 进入 S 态。`trans_sret` 生成 `helper_sret` 调用，helper 再按 `SPP`、`SPIE` 和 `sepc` 恢复状态。内核启动线程时已经执行过同一条 `sret`，翻译块被复用后，运行期 helper 仍然会执行。Lab2 的双层 GDB 也在 TCG 下运行，当时跟踪的是 TLB 未命中后发生的地址翻译，这次跟踪的是指令的译码和实际执行效果。

### 2. 从哪里复现断点

客体调试可以从 `code/` 下的 `make debug` 和 `make gdb` 开始。用 `add-symbol-file obj/__user_exit.out` 补上用户符号，再从反汇编定位 `sys_putc` 的 `ecall`。命中后用 `x/i $pc` 确认指令，用 `info registers a0 a1 sp pc` 记录陷入前状态。返回侧在 `__trapret` 的 `sret` 停下，记录 `sepc`、`sscratch` 和 `a0`，单步后核对 PC 和用户 SP。停点地址从本次镜像的反汇编取得。

### 3. 调试中遇到的问题

- **GDB 要单独载入用户符号。** 只加载 `bin/kernel` 时，GDB 的符号表没有用户库文件。装入 `obj/__user_exit.out` 后，再用反汇编找到这次镜像的 `ecall` 地址。
- **客体单步和宿主断点看到的位置不同。** 客体单步停在 Trap 入口首条指令之后，宿主优化还会让部分内联函数的变量不可见。根据反汇编核对入口范围，在 QEMU 的异常委托分支读取 CSR，再用 `helper_sret` 对照返回时的特权级。
- **迁移后干净构建出错。** Lab2 的 `free_area` 定义为内部符号，Lab5 的头文件用 `extern` 声明。按框架统一定义后，又遇到 `print_pgdir` 只有声明的链接问题。补上用户页表区间和权限的输出后，`pgdir` 用例通过。
- **用户调用封装的参数和返回值宽度需要统一。** 排查时发现旧封装固定读取五个变参，并以 `sd` 把寄存器值写进 `int` 对象。改为显式传递五个实参，按 `a0` 至 `a5` 约束寄存器，在 C 中把返回值转为 `int`。课程程序和 `sys_putc` 的 GDB 记录都能检查这条路径。

用 AI 辅助梳理链接报错和 QEMU 的异常调用路径，再按构建输出、反汇编和 CSR 记录核对。

## 八、扩展练习

### 扩展一　写时复制（COW）

普通 fork 后，父子各自有页表。对原来可写的用户页，`copy_range()` 先让子 PTE 指向同一物理页，清除 `PTE_W` 并设置 `PTE_COW`。等子进程的映射全部建好，再同样修改父 PTE，并使对应的 TLB 翻译失效。这样中途分配失败时，可以按子 VMA 回收已经建好的映射，父 PTE 仍保持分配前的状态。

| 原来的页状态 | 发生的操作 | 结果 |
|---|---|---|
| 私有可写 | fork 成功 | 父子共用原物理页，引用加 1，两边都暂时写保护 |
| 共享 COW | 父进程或子进程再次 fork | 新进程继续引用原物理页，引用再加 1 |
| 共享 COW | 某一方写入且引用数大于 1 | 给写入方分配并复制一页，旧页引用减 1，其他进程继续用旧页 |
| 单引用 COW | 持有者写入 | 使用原物理页，恢复其写权限 |
| 真正的只读页 | fork 或写入 | fork 时可共享，写入按权限错误处理 |
| 共享 COW | 分离时分配失败 | 保留原页内容和映射。用户写故障按内存不足退出，内核写回返回错误 |
| 任意用户映射 | 进程退出或替换映像 | 解除引用，最后一个引用撤掉才释放物理页 |

从用户态写入共享页时，store 缺页进入 `cow_resolve()`。它检查当前 VMA 允许写入，并根据实际 PTE 区分 COW 页和真只读页。处理成功后保留原指令地址，让 CPU 重试写入。内核通过 `copy_to_user()` 写回退出码时也要遵守这套规则。跨页写回先检查并准备整个范围，准备失败时数据字节保持原值。

`cow_resolve()` 通过 VMA 和 PTE 权限检查后，按物理页引用数处理写入。下面摘录的是这两个分支。

```c
struct Page *old = pte2page(*pte);
if (page_ref(old) == 1)
{
    *pte = (*pte | PTE_W) & ~PTE_COW;
    tlb_invalidate(mm->pgdir, va);
    ret = 0;
    goto out;
}

struct Page *page = alloc_page();
if (page == NULL)
{
    ret = -E_NO_MEM;
    goto out;
}
memcpy(page2kva(page), page2kva(old), PGSIZE);
ret = page_insert(mm->pgdir, page, va, (*pte & PTE_USER) | PTE_W);
if (ret != 0)
{
    free_page(page);
}
```

指导书提到的 Dirty COW 涉及写权限判断与映射更新之间的一致性。本实验在单核临界区中检查 VMA 和 PTE、处理分离并更新映射。内核用例比较父、子、孙的 PPN，检查分配失败、跨页写回和单引用恢复。用户用例通过 `fork()` 比较父子写入后的值，并检查只读代码页的写入结果。最后由 init 检查资源回收。

```text
COW: shared PPNs, nested fork, immutable text and fork rollback passed.
COW: store OOM, cross-page copyout, singleton promotion and reclaim passed.
COW: parent and child stores isolated; user text remained read-only.
```

### 扩展二　用户程序在什么时候被预加载

**ELF 的字节在 QEMU 装入内核镜像时就进了物理内存。用户进程的页映射在运行到 `load_icode()` 时才建立。** 默认的 `exit` 经历以下三个阶段。

| 时刻 | 这一阶段做了什么 |
|---|---|
| 构建内核 | `user/exit.c` 和用户库链接成 `obj/__user_exit.out`。内核链接时用 `--format=binary` 把它作为数据放进镜像，并可用生成的符号找到开始位置和大小。 |
| QEMU 启动 | `-device loader` 把 `bin/ucore.img` 放到物理地址 `0x80200000`。嵌在镜像里的 ELF 字节也随之进入内存。 |
| 执行到 `user_main()` | `KERNEL_EXECVE(exit)` 把这份 ELF 交给装载器。内核按 ELF 的用户虚拟地址映射各段和栈，最后在 `sret` 后从 `e_entry` 开始执行。 |

`0x80200000` 是 QEMU 客体的**物理地址**，用来放内核镜像。`user.ld` 则从用户虚拟地址 `0x800020` 开始安排代码，执行时以 ELF 头里的 `e_entry` 为入口。

下面摘录内核链接、QEMU 装载和用户链接地址的关键行。

```makefile
$(kernel): $(KOBJS) $(USER_BINS)
	@echo + ld $@
	$(V)$(LD) $(LDFLAGS) -T tools/kernel.ld -o $@ $(KOBJS) --format=binary $(USER_BINS) --format=default

qemu: $(UCOREIMG) $(SWAPIMG) $(SFSIMG)
	$(V)$(QEMU) \
		-machine virt \
		-nographic \
		-bios default \
		-device loader,file=$(UCOREIMG),addr=0x80200000
```

`user.ld` 的入口和代码起始地址如下。

```ld
ENTRY(_start)
. = 0x800020;
```

平时用 Linux 等操作系统启动程序，内核通常在 `exec` 时从文件系统打开 ELF，建立文件映射，部分页等到实际访问时再调入。动态链接的程序还会由解释器装载所需的共享库。Lab5 把测试程序固定在内核镜像里，内核可以直接从这段字节装载需要的页，因而能先练习用户进程和系统调用，再接入文件系统、动态链接和通用按需分页。

## 九、与操作系统原理的联系

- **地址空间与保护。** VMA 表示一段地址范围及其用途，PTE 决定当前映射和硬件访问权限。父子可以各有一套页表，同时共享某些物理页，只有写到共享的可写页时才分离。
- **特权级和上下文。** `ecall`、`sret` 跨越 U/S 边界，用 Trap frame 保存完整现场。调度发生在线程之间，`switch_to()` 通过 context 恢复线程自己的栈和返回位置。
- **进程状态和资源所有权。** 子进程退出后先释放不再使用的用户地址空间，成为僵尸后保留退出码。父进程通过 wait 取回结果，并回收子进程的 PCB 和内核栈。
- **后续课程内容。** 本实验使用内嵌 ELF 和预先分配的用户页。文件系统装载、动态链接、交换与一般的按需分页，以及多核同步，属于后续实验的内容。
