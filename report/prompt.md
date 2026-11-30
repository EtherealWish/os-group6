# Lab5 小组提示词

第 6 组

每位组员的实现和测试两轮后都附有关键代码和运行输出。

| 组员 | 学号 | 负责内容 |
|---|---|---|
| 董朝阳（组长） | 2411870 | 系统调用、让出与终止、集成评分、COW 扩展 |
| 张旭 | 2411292 | 首次装载用户程序、进入用户态、用户程序预加载问答 |
| 王炳環 | 2412219 | 复制进程、等待和退出回收 |

## 一、实验梳理

开始前先跟一遍默认程序 `exit` 的执行路线。需要分清内核线程怎样变成用户进程，父子为什么从同一个位置返回，进程退出和父进程回收分别做了什么。

```text
请读 Lab5 指导书和仓库里的 init.c、proc.c、trapentry.S。用默认的 exit 程序串起三段过程。

1. 从 kern_init 到 init 创建 user_main，说明哪些步骤仍在 S 态执行。指出用户地址空间和返回用户态的现场在哪里准备。
2. 从用户 ecall 到内核 syscall，再到 sret，标出 PC、SP 和调用参数在这一路上分别存在哪里。
3. 从父进程 fork 到子进程退出，分别指出父、子第一次返回的值，以及哪一方负责回收用户页、内核栈和 PCB。

用一条调用链连起上述过程。整理四个必做模块、GDB 分支任务和两道扩展练习各自的结果。
```

## 二、董朝阳（2411870）　系统调用、让出与终止

### 第一轮　实现和接入

```text
[PROMPT]

我负责系统调用入口和分发、yield、kill，以及把本组的代码整合起来。先让 hello 通过 SYS_putc 输出，再检查从用户栈切到内核栈、从 S 态回到 U 态这两步。迁移过程中遇到编译或链接错误时，按报错中的声明或符号定位。

[RELY]

- code/user/libs/syscall.c 和 code/libs/unistd.h 给出用户接口和调用号。这个实验用 a0 放调用号，a1 至 a5 放参数。
- code/kern/trap/trapentry.S 的 SAVE_ALL、RESTORE_ALL 负责寄存器和栈。code/kern/trap/trap.c 的 trap() 暂时把当前帧放到 current->tf。
- code/kern/syscall/syscall.c 负责 sys_* 分发。装载、复制、等待和退出的具体行为由 proc.c 中的 do_* 提供。
- 看 proc.c、sched.c 中 need_resched、PF_EXITING 和 wait_state 的使用位置。时钟中断提出重调度请求，Trap 返回用户态前处理这些状态。

[GUARANTEE]

沿用系统调用编号和 Trap frame 布局。sys_* 调用对应的 do_* 接口，读写用户内存的函数检查地址和权限。评分沿用课程注入器和断言。

[SPECIFICATION]

1. 一次正常调用。U 态程序按约定填好 a0 至 a5 后执行 ecall。exception_handler() 识别 CAUSE_USER_ECALL，将 tf->epc 加 4。syscall() 从 tf->gpr.a0 读取 64 位调用号，分发后将结果写回 tf->gpr.a0。
2. 非法调用号。调用号大于或等于 NUM_SYSCALLS 或对应槽位为 NULL 时，向 tf->gpr.a0 写入 -E_INVAL。用户侧用显式参数传入 a1 至 a5，再在 C 中把 a0 的返回值转成 int。
3. Trap 换栈。跟踪 sscratch 与 sp 交换后的值。U 态的原 SP 保存进帧，返回前给下一次 Trap 留好内核栈位置。S 态入口使用正在执行的内核栈，返回时 sscratch 为 0。
4. 进程控制。do_yield() 设置 need_resched，由 Trap 返回路径执行调度。do_kill() 为合法目标设置 PF_EXITING。等待状态带 WT_INTERRUPTED 时唤醒目标，并检查无效 PID 的错误返回。
```

异常处理更新 PC，分发函数从帧中读取参数并写回结果。

```c
/* exception_handler() 的 U 态 ecall 分支。 */
if (tf->cause == CAUSE_USER_ECALL)
{
    tf->epc += 4;
    syscall();
    return;
}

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

Trap 入口交换 SP 和 sscratch，再为 Trap frame 分配栈空间。

```asm
    csrrw sp, sscratch, sp
    bnez sp, _save_context

_restore_kernel_sp:
    csrr sp, sscratch
_save_context:
    addi sp, sp, -36 * REGBYTES
```

### 第二轮　评分和双层 GDB

```text
[PROMPT]

做一次干净构建和评分，再用 sys_putc 检查参数、换栈和返回地址。调试 QEMU 时，把翻译时看到的函数和实际执行时改变寄存器的函数分别记下来。

[RELY]

- code/tools/test_lab5.c 注入 Process Create、Syscall、Process Control 三项内核断言。
- hello、pgdir、yield 和 spin 分别用于看输出、页表显示、主动让出和时钟触发的调度。
- 客体 GDB 载入 bin/kernel，再用 add-symbol-file obj/__user_exit.out 加载默认用户程序的符号。宿主 GDB 调试带符号的 QEMU 4.1.1。断点地址从本次构建的反汇编中取。

[GUARANTEE]

用 code/ 下的 make grade 评分，记录总分、串口输出以及主客体 GDB 的停点。

[SPECIFICATION]

1. 先跑默认启动，再跑完整评分，记录实际总分和各用例结果。查看 SYS_getpid 的断言，确认返回值是当前 PID，epc 从 0x1000 变为 0x1004。再检查调用号 0 的 -E_INVAL 回写。
2. 在客体 ecall 前读 a0、a1、sp 和 pc。宿主先定位 ecall 的译码，再跟踪 QEMU 根据当前特权级和 medeleg 选择异常去向。记录写入的 scause、sepc 和取自 stvec 的入口。客体进入 syscall() 后，核对当前内核 SP 和帧中保存的用户 SP。
3. 在 sret 前后分别读 sepc、SPP、sscratch、返回值和用户 PC。宿主用 helper_sret 核对返回后的特权级。用原 ecall 地址对应两边的停点，比较返回地址与原 ecall 地址的差值。
4. 如果客体单步停在入口首条指令之后，就用入口范围、scause 和原 sepc 核对事件。遇到宿主优化导致局部变量读不到时，沿反汇编和异常委托分支找能稳定读出的状态。
```

评分记录是 **130/130**。双层调试跟踪的 `sys_putc` 从 `0x800136` 发出调用，内核处理后从 `0x80013a` 继续，恢复的用户 SP 为 `0x7ffffee0`。

```text
Total Score: 130/130
grade_exit=0

GUEST ecall: pc=0x800136 syscall=30 arg=73 sp=0x7ffffee0
HOST delegated to S: scause=8 sepc=0x800136 stvec=0xffffffffc0200dec prior_pc=0x800136
HOST sret completed: priv=0 sepc=0x80013a
GUEST resumed: pc=0x80013a a0=0 sp=0x7ffffee0
```

### 扩展一　写时复制

```text
[PROMPT]

普通 fork 已经能给子进程建立独立的地址空间。现在加写时复制，先共享原来的物理页，用第一次写入来触发分离。请把父、子、孙对页的引用关系列清楚，再看权限和回收。

[RELY]

copy_mm()、dup_mmap() 和 copy_range() 管子地址空间的建立。映射接口负责增减页引用。用户写故障进入 exception_handler()，内核写回用户数据通过 copy_to_user()。VMA 记录逻辑上允许的权限，PTE 记录这一刻允许的权限。

[GUARANTEE]

保留 fork 的父子返回值和 CLONE_VM 的共享含义。COW 标志只用于原本可写的用户映射。内核用例检查页引用、权限和失败回收，用户用例检查父子写隔离。

[SPECIFICATION]

1. 普通 fork 成功时，父子 PTE 指向同一物理页，暂时清除写位并标记 COW。子进程再次 fork 时，第三个映射也能引用同一页。建表中途失败时，对比父 PTE 和页引用数。
2. 写入时先区分真实只读页和暂时写保护的 COW 页。多引用的页给写入方分离一份，单引用的页直接恢复写权限。成功后可以重新执行触发故障的 store。
3. 对内核写回，检查跨页缓冲区的整个范围。准备失败时，确认原有数据仍在，待回收的子进程仍能用合法缓冲区再次等待。
4. 在临时副本中运行 COW 内核用例和用户用例。记录 PPN、写位、软件位和引用数在多代共享、首次写入、分配失败、最后释放时的变化。结合指导书的权限问题解释临界区覆盖了哪些操作。
```

内核用例检查多代共享、写时分离失败和单引用恢复，用户用例检查父子写隔离与真只读页的保护，最后由 init 检查资源归还。

为子进程安装共享页时，可写标志在这一处改为 COW。

```c
if ((*pte & (PTE_V | PTE_U)) == (PTE_V | PTE_U))
{
    uint32_t perm = *pte & (PTE_USER | PTE_COW);
    if (perm & PTE_W)
    {
        perm = (perm & ~PTE_W) | PTE_COW;
    }
    int ret = page_insert(to, pte2page(*pte), start, perm);
    if (ret != 0)
    {
        return ret;
    }
}
```

```text
COW: shared PPNs, nested fork, immutable text and fork rollback passed.
COW: store OOM, cross-page copyout, singleton promotion and reclaim passed.
COW: parent and child stores isolated; user text remained read-only.
```

## 三、张旭（2411292）　用户程序加载与首次进入用户态

### 第一轮　实现首个用户程序装载

```text
[PROMPT]

我负责把第一个用户程序装进去并让它从 U 态开始执行。先从 init_main 跟到 user_main，看默认的 exit ELF 是怎么传给装载器的。接着检查每个段映射到哪里，以及 sret 之后 CPU 从哪条指令、用哪个栈开始运行。

[RELY]

- code/kern/process/proc.c 的 alloc_proc() 和 kernel_thread() 建立 PCB 及初始内核线程，user_main() 通过 KERNEL_EXECVE 或 KERNEL_EXECVE2 选择用户 ELF。
- code/Makefile 把 obj/__user_*.out 嵌入镜像。code/libs/elf.h 和 code/tools/user.ld 用于确认 ELF 头、段头、入口以及各段的地址。
- 用 mm_map() 描述虚拟区间，用 pgdir_alloc_page() 为实际用户地址建映射。switch_pgdir() 和 forkrets() 分别处理页表切换和 Trap 返回衔接。
- do_wait() 由进程回收部分提供。init_main() 在子进程结束后用它收尾。

[GUARANTEE]

范围为 alloc_proc()、kernel_thread()、init_main()、user_main()、kernel_execve()、do_execve() 和 load_icode() 涉及的初始化与装载行为。使用当前页表、用户栈和 Trap 接口。成功后当前进程有完整的新映像。失败时能报告错误并收回本次分配，原映像仍可运行。

[SPECIFICATION]

1. 初始条件是 init 已经被调度。它创建 user_main 时，后者按内核线程运行。说明普通启动和 TEST 构建分别选择哪份 ELF，并沿函数调用找到开始装载的位置。
2. ELF 装载先检查头部。遍历 PT_LOAD 时核对段的文件范围和虚拟地址范围，再建立映射。每页清零后只复制 p_filesz 覆盖的字节。处理完各段后，确认 e_entry 落在某个可执行段内。用段起点和文件末尾都在页内的例子说明拷贝范围。
3. 为用户栈登记可读写区间，并初始映射栈顶下方四页。load_icode() 准备的新帧中，gpr.sp 为 USTACKTOP，epc 为 elf.e_entry，status 使用 SSTATUS_SPIE | SSTATUS_SUM，其中 SPP 为 0。沿 forkrets、__trapret、sret 追到 _start。
4. exec 从当前进程取得镜像时，要保证读完镜像所需的字节后才切换页表。检查装载失败、装载成功但仍需释放旧 mm、以及第一次装载没有旧用户 mm 时的处理。
```

装载器按页复制文件数据，并用 ELF 入口和用户栈顶构造 Trap frame。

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

/* load_icode() 准备用户 Trap frame。 */
memset(tf, 0, sizeof(*tf));
tf->gpr.sp = USTACKTOP;
tf->epc = elf.e_entry;
tf->status = SSTATUS_SPIE | SSTATUS_SUM;
```

### 第二轮　检查 ELF、栈和用户入口

```text
[PROMPT]

用默认 exit、testbss 和补充 exec 用例来检查装载。先看程序能否开始执行，再看代码、数据、栈的权限和失败后旧进程的行为。

[RELY]

- 下面附有默认启动的串口节选。代码中的 load_icode() 和 do_execve() 给出准备用户帧和更换页表的顺序。
- code/user/testbss.c 先检查全局数组零值，再写入、读回，最后做一次预期的越界写入。
- 下面的补充用例检查截断 ELF 和有效 ELF 两种装载结果。faultreadkernel 可以检查用户读内核地址时的隔离。

[GUARANTEE]

用 load_icode() 写入的帧说明首次进入用户态。用 sys_putc 的双层调试记录说明系统调用返回时恢复的 PC、SP 和返回值。

[SPECIFICATION]

1. 默认启动。确认串口显示 kernel_execve 选择 exit，用户程序结束并通过 init 的资源检查。用装载代码说明 sp、epc、SPP 分别在哪里设好。
2. BSS 与权限。说明 testbss 在哪一步检查到零，后续怎样验证普通读写，为什么最后的异常属于用例预期。再根据段权限和用户栈权限核对页表的 U、R、W、X。
3. 错误分支。截断的 ELF 返回预期错误，原程序还可以继续读取自己的变量。合法 ELF 装载成功后会执行新的程序，父进程等待时读到退出码 77。
4. 回答扩展练习二。对照 Makefile、user.ld 和 user_main，将用户 ELF 作为数据进入物理内存的时刻、装载器建立映射的时刻、第一条用户指令执行的时刻分开。比较常用系统从文件系统执行 ELF 的做法，解释本实验使用内嵌 ELF 的原因。
```

默认启动打印了 `kernel_execve: pid = 2, name = "exit".`，`testbss` 检查了零值和读回。补充用例里，失败的 exec 保留原程序，成功的 exec 由父进程取到退出码 77。

```text
kernel_execve: pid = 2, name = "exit".
exit pass.

Making sure bss works right...
Yes, good.  Now doing a wild write off the end...
testbss may pass.
user exception: cause 15, epc 0x8005d2, address 0xc02000
```

补充用例分别检查截断 ELF 的返回值和替换后取到的退出码。

```c
assert(exec("truncated", 9, &program, 16) == -E_INVAL_ELF);
int status = 0;
assert(waitpid(pid, &status) == 0 && status == 77);
```

预加载问答用到这两段构建规则。第一段把用户 ELF 作为数据链接进内核，第二段将生成的镜像装入物理内存。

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

## 四、王炳環（2412219）　进程复制、等待和退出回收

### 第一轮　实现 fork、wait 和 exit

```text
[PROMPT]

请按一个父进程创建子进程、子进程退出、父进程取回退出码的顺序处理我的部分。逐步注明谁持有页表和内核栈、失败时释放哪些资源，以及退出后的栈由谁回收。

[RELY]

- code/kern/process/proc.c 的 do_fork()、copy_mm()、copy_thread() 负责分配资源及子进程现场。set_links() 和 hash_proc() 把完整的 PCB 接入进程表。
- code/kern/mm/vmm.c 的 dup_mmap() 复制 VMA，code/kern/mm/pmm.c 的 copy_range() 建立子映射。共享物理页与写入分离沿用本组 COW 设计。
- do_exit()、do_wait() 和 init_main() 使用 parent、cptr、optr、yptr 维护亲属关系，用 WT_CHILD 标记等待。检查写回退出码前 user_mem_check() 和 copy_to_user() 的约定。
- sys_fork、sys_wait、sys_exit 从系统调用分发层传入实际参数。子进程的执行从已经更新过 epc 的父 Trap frame 继续。

[GUARANTEE]

创建成功后子进程具有 PID、可用栈、地址空间和完整执行现场，才能进入调度链。失败返回相应错误并释放手上已经取得的资源。退出码留给父进程或 init 取回，写回成功后再回收子进程。

[SPECIFICATION]

1. fork。前置条件是父进程在系统调用里有有效的 Trap frame。子帧基于它建立，a0 为 0，父进程得到子 PID。普通 fork 建立子页表，继承初始数据和权限。父进程有用户 mm 并指定 CLONE_VM 时，使用共享 mm 和相应引用计数。
2. 创建失败。分别在 PCB、内核栈、页表或映射准备时考虑失败。失败后释放已分配的资源，检查父进程的地址空间和亲属链。
3. 退出。退出进程先切回启动页表并解除 mm 引用，再设置 exit_code 和 PROC_ZOMBIE，唤醒等待它的父进程。还有子进程时由 init 接管。退出者的内核栈与 PCB 交给等待方回收。
4. 等待。分别处理指定 PID 和任意子进程。有子进程但没有可回收对象时睡眠，醒来重新挑选。找到僵尸后先写回退出码，成功才摘链并释放栈和 PCB。写回错误时仍可用另一个地址重试。
```

子帧把 `a0` 设为 0，等待方先写回退出码再回收 PCB。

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

/* do_wait() 的僵尸回收分支。 */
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

### 第二轮　验证进程关系和资源回收

```text
[PROMPT]

用课程程序检查父子两边的 fork 返回值和退出码，再补看被终止的等待者、多层进程树和创建失败。记录父进程收到的退出码和 init 回收后的资源计数。

[RELY]

- forktest 和 exit 是课程用例。额外的 waitkill 和 forktree 有独立串口记录。
- 补充用例用同一个变量检查父子隔离，用不同的退出码地址检查 wait 的写回顺序。
- init_main() 在用户进程全部结束后对照创建前的 nr_free_pages()、kallocated()、进程数和链表状态。

[GUARANTEE]

课程测试用 make grade。另在副本中运行补充用例和分配失败测试，记录父子各自读到的数据、退出码和回收计数。

[SPECIFICATION]

1. 先跑 forktest 和 exit。分别跟踪父进程看到的子 PID、子进程看到的 0，以及父进程取得的退出结果。
2. 看补充用例。子进程把变量从 7 改到 19，父进程最后仍读到 7。用未映射、跨页和只读地址调用 waitpid，检查 -E_INVAL。换成合法缓冲区后应取到退出码 77，再次等待已回收的 PID 时返回 -E_BAD_PROC。
3. 运行 waitkill 和 forktree。检查等待中的进程终止后子进程如何由 init 接管，多层关系是否都能收尾，最后看 init 的内存检查。
4. 读分配失败日志，说明每个阶段失败时哪些对象需要退回。检查进程链接、空闲物理页数和内核小对象数与失败前的值是否一致。
```

补充测试检查了 **4 个堆分配点和 6 个物理页分配点**，失败后进程链接和资源都恢复。进程树和等待用例最后也出现了 `init check memory pass.`。

```text
EDGE: 4 heap and 6 page failure points restored resources and process links.
EDGE: fork isolation, unmapped and cross-page pointers, failed and successful exec passed.

kill parent ok.
kill child1 ok.
init check memory pass.
```
