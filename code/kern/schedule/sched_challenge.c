#include <defs.h>
#include <list.h>
#include <proc.h>
#include <sched.h>
#include <default_sched.h>
#include <assert.h>

//lab6 challenge1 2411292: non-preemptive FIFO and predicted SJF.
static void queue_init(struct run_queue *q) {
    list_init(&q->run_list);
    q->proc_num = 0;
    q->max_time_slice = MAX_TIME_SLICE;
    q->lab6_run_pool = NULL;
    q->min_vruntime = 0;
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

static void queue_insert(struct run_queue *q, struct proc_struct *p,
                         list_entry_t *before) {
    assert(p->rq == NULL && list_empty(&p->run_link));
    list_add_before(before, &p->run_link);
    p->rq = q;
    q->proc_num++;
}

static void fifo_enqueue(struct run_queue *q, struct proc_struct *p) {
    queue_insert(q, p, &q->run_list);
}

static void nonpreempt_tick(struct run_queue *q, struct proc_struct *p) {
    // A tick accounts CPU use, but never requests involuntary preemption.
    if (p->sched_burst_ticks != 0xffffffffU) p->sched_burst_ticks++;
}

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

struct sched_class fifo_sched_class = {
    .name = "FIFO_scheduler", .init = queue_init, .enqueue = fifo_enqueue,
    .dequeue = queue_remove, .pick_next = queue_first, .proc_tick = nonpreempt_tick,
};
struct sched_class sjf_sched_class = {
    .name = "SJF_scheduler", .init = queue_init, .enqueue = sjf_enqueue,
    .dequeue = queue_remove, .pick_next = queue_first, .proc_tick = nonpreempt_tick,
};

//lab6 challenge2 2412219: tick-accounted, single-CPU teaching CFS.
// Sorted list substitutes for Linux's rbtree: insert O(n), pick/remove O(1).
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

struct sched_class cfs_sched_class = {
    .name = "CFS_teaching_scheduler", .init = queue_init, .enqueue = cfs_enqueue,
    .dequeue = queue_remove, .pick_next = cfs_pick, .proc_tick = cfs_tick,
};
