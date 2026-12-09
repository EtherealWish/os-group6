import subprocess, tempfile, shutil, re
from pathlib import Path

root=Path(__file__).resolve().parent.parent
logs=root/'logs'
logs.mkdir(exist_ok=True)
here=Path(__file__).resolve().parent
def run(args, cwd, logfile, timeout=90):
    with logfile.open('w') as f:
        p=subprocess.run(args,cwd=cwd,stdout=f,stderr=subprocess.STDOUT,timeout=timeout)
    if p.returncode:
        raise RuntimeError(f'{args}: exit {p.returncode}\n{logfile.read_text()[-3000:]}')

with tempfile.TemporaryDirectory(prefix='lab6-verify-') as tmp:
    tree=Path(tmp)/'source'
    shutil.copytree(root,tree,ignore=shutil.ignore_patterns('obj','bin','logs','.git'))
    shutil.copyfile(here/'test_lab6_edges.c', tree/'kern/schedule/test_lab6_edges.c')
    f=tree/'kern/schedule/sched.c'
    f.write_text(f.read_text().replace('    list_init(&timer_list);',
        '    extern void test_lab6_edges(void);\n    test_lab6_edges();\n    list_init(&timer_list);'))

    def boot(name):
        target=Path(tmp)/(name+'.log')
        run(['qemu-system-riscv64','-machine','virt','-nographic','-bios','default','-kernel','bin/ucore.img'],tree,target,45)
        text=target.read_text()
        shutil.copyfile(target,logs/target.name)
        assert '[Test Lab6 edge cases] PASS' in text
        assert 'init check memory pass.' in text
        assert 'kernel panic' not in text and 'user panic' not in text
        result=re.search(r'sched result:([^\n]+)',text)
        print(name, 'PASS',result.group(0) if result else '',flush=True)
        return text

    run(['make','-j2'],tree,Path(tmp)/'build.log')
    boot('stride-priority-local')
    run(['make','build-forktest'],tree,Path(tmp)/'build.log')
    boot('stride-forktest')
    run(['make','build-waitkill'],tree,Path(tmp)/'build.log')
    boot('stride-waitkill')
    # Longer run isolates short-test startup/console overhead; only temp copy changes.
    p=tree/'user/priority.c'
    p.write_text(p.read_text().replace('#define MAX_TIME  2000','#define MAX_TIME  10000'))
    run(['make','build-priority'],tree,Path(tmp)/'build.log')
    boot('stride-priority-10s')
    run(['make','clean'],tree,Path(tmp)/'build.log')
    run(['make','-j2','DEFS+=-DLAB6_USE_RR'],tree,Path(tmp)/'build.log')
    boot('rr-priority-10s')
print('All supplemental tests passed.',flush=True)
