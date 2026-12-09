"""Build isolated Linux copies; exercise real scheduler callbacks and user tasks."""
import json
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
logs = root / 'logs'
logs.mkdir(exist_ok=True)

def run(args, tree, name, timeout=120):
    with (logs / name).open('w') as f:
        result = subprocess.run(args, cwd=tree, stdout=f, stderr=subprocess.STDOUT, timeout=timeout)
    text = (logs / name).read_text(errors='replace')
    if result.returncode:
        raise RuntimeError(f'{args}: exit {result.returncode}\n{text[-4000:]}')
    return text

def boot(tree, name, marker):
    text = run(['qemu-system-riscv64', '-machine', 'virt', '-nographic', '-bios',
                'default', '-kernel', 'bin/ucore.img'], tree, name, 70)
    assert marker in text and 'init check memory pass.' in text, text[-3000:]
    assert 'kernel panic' not in text and 'user panic' not in text
    print(name, 'PASS', flush=True)
    return text

with tempfile.TemporaryDirectory(prefix='lab6-challenges-') as tmp:
    tree = Path(tmp) / 'source'
    shutil.copytree(root, tree, ignore=shutil.ignore_patterns('obj', 'bin', 'logs', '.git', 'report'))
    run(['make', '-j4', 'DEFS+=-DLAB6_CHALLENGE_TEST'], tree, 'challenge-build.log')
    replay = boot(tree, 'challenge-replay.log', '[Challenge tests] ALL PASS')
    rows = []
    for m in re.finditer(r'METRIC (\w+) (\w+) n=(\d+) wait_sum=(\d+) turn_sum=(\d+) response_sum=(\d+) dispatch=(\d+)', replay):
        case, policy, n, wait, turn, response, dispatch = m.groups()
        rows.append(dict(case=case, policy=policy, wait=int(wait)/int(n),
                         turnaround=int(turn)/int(n), response=int(response)/int(n), dispatch=int(dispatch)))
    assert len(rows) == 11
    # Independent known-answer checks, rather than merely parsing PASS.
    fifo = next(r for r in rows if r['case']=='batch' and r['policy']=='FIFO_scheduler')
    sjf = next(r for r in rows if r['case']=='batch' and r['policy']=='SJF_scheduler')
    unknown = next(r for r in rows if r['case']=='unknown')
    assert fifo['wait']==19 and fifo['turnaround']==25
    assert sjf['wait']==4 and sjf['turnaround']==10
    assert unknown['wait']==fifo['wait']
    (logs / 'challenge-metrics.json').write_text(json.dumps(rows, indent=2))
    for policy in ['fifo', 'sjf', 'cfs']:
        run(['make', 'clean'], tree, 'challenge-clean.log')
        run(['make', '-j4', f'SCHED={policy}'], tree, f'{policy}-build.log')
        boot(tree, f'{policy}-priority.log', 'sched result:')
        for program, marker in [('forktest','forktest pass.'), ('waitkill','kill child1 ok.')]:
            run(['make', f'build-{program}', f'SCHED={policy}'], tree, f'{policy}-{program}-build.log')
            if program == 'waitkill' and policy in ['fifo', 'sjf']:
                name = f'{policy}-waitkill-nonpreempt.log'
                with (logs/name).open('w') as f:
                    try:
                        subprocess.run(['qemu-system-riscv64','-machine','virt','-nographic',
                                        '-bios','default','-kernel','bin/ucore.img'],
                                       cwd=tree,stdout=f,stderr=subprocess.STDOUT,timeout=8)
                    except subprocess.TimeoutExpired:
                        pass
                    else:
                        raise AssertionError('Non-preemptive infinite loop unexpectedly terminated')
                raw=(logs/name).read_text()
                assert 'child 1.' in raw and 'kill child1 ok.' not in raw and 'panic' not in raw
                print(policy, 'waitkill: EXPECTED non-preemptive starvation (8s bound)', flush=True)
            else:
                boot(tree, f'{policy}-{program}.log', marker)
    priority = tree / 'user/priority.c'
    priority.write_text(priority.read_text().replace('#define MAX_TIME  2000', '#define MAX_TIME  10000'))
    run(['make', 'build-priority', 'SCHED=cfs'], tree, 'cfs-long-build.log')
    text = boot(tree, 'cfs-priority-10s.log', 'sched result:')
    counts = [int(m.group(1)) for m in re.finditer(r'main: pid \d+, acc (\d+), time \d+', text)]
    assert len(counts)==5, text
    ratios = [x/counts[0] for x in counts]
    assert all(abs(ratios[i]-(i+1)) < 0.9 for i in range(5)), ratios
    print('CFS actual user-work ratios:', [round(x,3) for x in ratios], flush=True)
    print('Challenge metrics:', json.dumps(rows), flush=True)
print('ALL CHALLENGE CHECKS PASSED', flush=True)
