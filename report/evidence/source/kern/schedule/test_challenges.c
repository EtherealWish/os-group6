#include <defs.h>
#include <proc.h>
#include <sched.h>
#include <default_sched.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>

#ifdef LAB6_CHALLENGE_TEST
//lab6 challenge tests 2411870: actual class callbacks, deterministic tick replay.
// Not wall-clock process timings: arrivals and CPU demand are controlled inputs.
static struct proc_struct jobs[5];
static void fresh(struct proc_struct *p, int id, int estimate, int weight) {
    memset(p, 0, sizeof(*p));
    list_init(&p->run_link);
    skew_heap_init(&p->lab6_run_pool);
    p->pid = id;
    p->lab6_priority = weight;
    p->sched_burst_estimate = estimate;
}

static void replay(struct sched_class *s, const char *label,
                   const int *arrivals, const int *bursts, bool perfect_estimate) {
    struct run_queue q;
    memset(&q, 0, sizeof(q)); s->init(&q);
    int used[5] = {0}, first[5], completed[5] = {0};
    int done = 0, t = 0, running = -1, previous = -1, switches = 0;
    for (int i = 0; i < 5; i++) {
        fresh(&jobs[i], i, perfect_estimate ? bursts[i] : 5, 1);
        first[i] = -1;
    }
    while (done < 5 && t < 1000) {
        for (int i = 0; i < 5; i++)
            if (arrivals[i] == t) s->enqueue(&q, &jobs[i]);
        if (running >= 0 && jobs[running].need_resched) {
            jobs[running].need_resched = 0;
            s->enqueue(&q, &jobs[running]); running = -1;
        }
        if (running < 0) {
            struct proc_struct *p = s->pick_next(&q);
            if (!p) { t++; continue; }
            running = p->pid; s->dequeue(&q, p);
            if (first[running] < 0) first[running] = t;
            if (previous != running) switches++;
            previous = running;
        }
        s->proc_tick(&q, &jobs[running]);
        used[running]++; t++;
        if (used[running] == bursts[running]) {
            completed[running] = t; done++; running = -1;
        }
    }
    assert(done == 5 && q.proc_num == 0);
    int wait = 0, turn = 0, response = 0;
    for (int i = 0; i < 5; i++) {
        assert(used[i] == bursts[i] && first[i] >= arrivals[i]);
        int tr = completed[i] - arrivals[i], re = first[i] - arrivals[i];
        assert(tr >= bursts[i]);
        wait += tr - bursts[i]; turn += tr; response += re;
        cprintf("JOB %s %s id=%d arrival=%d burst=%d first=%d end=%d\n",
                label, s->name, i, arrivals[i], bursts[i], first[i], completed[i]);
    }
    cprintf("METRIC %s %s n=5 wait_sum=%d turn_sum=%d response_sum=%d dispatch=%d\n",
            label, s->name, wait, turn, response, switches);
}

static void boundaries(void) {
    struct run_queue q;
    struct sched_class *s = &sjf_sched_class;
    memset(&q, 0, sizeof(q)); s->init(&q);
    assert(s->pick_next(&q) == NULL);
    fresh(&jobs[0], 0, 8, 1); fresh(&jobs[1], 1, 2, 1); fresh(&jobs[2], 2, 2, 1);
    for (int i = 0; i < 3; i++) s->enqueue(&q, &jobs[i]);
    assert(s->pick_next(&q) == &jobs[1]); s->dequeue(&q, &jobs[1]);
    assert(s->pick_next(&q) == &jobs[2]); s->dequeue(&q, &jobs[2]);
    s->dequeue(&q, &jobs[0]);
    jobs[0].sched_burst_ticks = 4; sjf_finish_burst(&jobs[0]);
    assert(jobs[0].sched_burst_estimate == 6 && jobs[0].sched_burst_ticks == 0);
    for (int i = 0; i < 100; i++) s->proc_tick(&q, &jobs[0]);
    assert(!jobs[0].need_resched);
    s = &fifo_sched_class; s->init(&q);
    for (int i = 0; i < 3; i++) s->enqueue(&q, &jobs[i]);
    s->dequeue(&q, &jobs[1]); // non-head removal and reuse
    s->enqueue(&q, &jobs[1]);
    assert(s->pick_next(&q) == &jobs[0]);
    s->dequeue(&q, &jobs[0]); s->dequeue(&q, &jobs[2]); s->dequeue(&q, &jobs[1]);
    s = &cfs_sched_class; s->init(&q);
    q.min_vruntime = 100ULL << 20;
    fresh(&jobs[0], 0, 5, 0); fresh(&jobs[1], 1, 5, 1);
    s->enqueue(&q, &jobs[0]);
    assert(jobs[0].sched_vruntime == q.min_vruntime);
    assert(s->pick_next(&q) == &jobs[0]); s->dequeue(&q, &jobs[0]);
    uint64_t before = jobs[0].sched_vruntime;
    s->proc_tick(&q, &jobs[0]);
    assert(jobs[0].sched_vruntime == before + (1ULL << 20));
    jobs[0].lab6_priority = 0xffffffffU;
    before = jobs[0].sched_vruntime;
    s->proc_tick(&q, &jobs[0]);
    assert(jobs[0].sched_vruntime == before + 1024);
    // Sleeping process cannot return with unlimited credit.
    s->enqueue(&q, &jobs[1]);
    assert(jobs[1].sched_vruntime == q.min_vruntime);
    s->dequeue(&q, &jobs[1]);
    assert(s->pick_next(&q) == NULL && q.proc_num == 0);
    cprintf("[Challenge boundaries] FIFO/SJF/CFS PASS\n");
}

static void cfs_fairness(void) {
    struct run_queue q;
    struct sched_class *s = &cfs_sched_class;
    memset(&q, 0, sizeof(q)); s->init(&q);
    int counts[5] = {0};
    for (int i = 0; i < 5; i++) {
        fresh(&jobs[i], i, 5, i + 1); s->enqueue(&q, &jobs[i]);
    }
    struct proc_struct *p = NULL;
    for (int t = 0; t < 15000; t++) {
        if (!p || p->need_resched) {
            if (p) { p->need_resched = 0; s->enqueue(&q, p); }
            p = s->pick_next(&q); assert(p); s->dequeue(&q, p);
        }
        uint64_t old_min = q.min_vruntime;
        s->proc_tick(&q, p); counts[p->pid]++;
        assert(q.min_vruntime >= old_min);
    }
    for (int i = 0; i < 5; i++) {
        assert(counts[i] >= 1000 * (i+1) - 15 && counts[i] <= 1000 * (i+1) + 15);
        if (jobs[i].rq) s->dequeue(&q, &jobs[i]);
    }
    assert(q.proc_num == 0);
    cprintf("[CFS 15000 ticks] %d %d %d %d %d PASS\n",
            counts[0], counts[1], counts[2], counts[3], counts[4]);
}

void test_lab6_challenges(void) {
    boundaries(); cfs_fairness();
    const int all[5] = {0,0,0,0,0}, stagger[5] = {0,2,4,6,8};
    const int burst[5] = {20,2,4,1,3};
    struct sched_class *classes[] = {&fifo_sched_class, &sjf_sched_class,
        &default_sched_class, &stride_sched_class, &cfs_sched_class};
    for (int i = 0; i < 5; i++) {
        replay(classes[i], "batch", all, burst, 1);
        replay(classes[i], "stagger", stagger, burst, 1);
    }
    replay(&sjf_sched_class, "unknown", all, burst, 0);
    cprintf("[Challenge tests] ALL PASS\n");
}
#endif
