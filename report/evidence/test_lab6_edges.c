#include <defs.h>
#include <proc.h>
#include <sched.h>
#include <default_sched.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>

static void fresh(struct proc_struct *p, uint32_t stride, uint32_t priority)
{
    memset(p, 0, sizeof(*p));
    list_init(&p->run_link);
    skew_heap_init(&p->lab6_run_pool);
    p->lab6_stride = stride;
    p->lab6_priority = priority;
}

void test_lab6_edges(void)
{
    struct run_queue q;
    struct proc_struct a, b, c;
    struct sched_class *s = &default_sched_class;
    memset(&q, 0, sizeof(q));
    s->init(&q);
    assert(s->pick_next(&q) == NULL);
    fresh(&a, 0, 1); fresh(&b, 0, 1); fresh(&c, 0, 1);
    a.time_slice = -1; b.time_slice = MAX_TIME_SLICE + 1;
    c.time_slice = 2;
    s->enqueue(&q, &a); s->enqueue(&q, &b); s->enqueue(&q, &c);
    assert(q.proc_num == 3 && a.rq == &q);
    assert(a.time_slice == MAX_TIME_SLICE && b.time_slice == MAX_TIME_SLICE);
    assert(c.time_slice == 2 && s->pick_next(&q) == &a);
    s->dequeue(&q, &a); s->enqueue(&q, &a);
    assert(s->pick_next(&q) == &b);
    s->dequeue(&q, &b); s->dequeue(&q, &c); s->dequeue(&q, &a);
    assert(q.proc_num == 0 && s->pick_next(&q) == NULL);
    assert(a.rq == NULL && list_empty(&a.run_link));
    a.time_slice = 0; a.need_resched = 0;
    s->proc_tick(&q, &a);
    assert(a.time_slice == 0 && a.need_resched);

    s = &stride_sched_class;
    s->init(&q);
    assert(s->pick_next(&q) == NULL);
    fresh(&a, 0xfffffff0U, 1); fresh(&b, 0x10U, 2);
    s->enqueue(&q, &b); s->enqueue(&q, &a);
    assert(s->pick_next(&q) == &a);
    assert(a.lab6_stride == 0x7fffffefU);
    s->dequeue(&q, &a);
    assert(s->pick_next(&q) == &b);
    s->dequeue(&q, &b);
    assert(q.proc_num == 0 && q.lab6_run_pool == NULL);
    fresh(&a, 0, 0);
    s->enqueue(&q, &a);
    assert(s->pick_next(&q) == &a && a.lab6_stride > 0);
    s->dequeue(&q, &a);
    fresh(&a, 0, 0xffffffffU);
    s->enqueue(&q, &a);
    assert(s->pick_next(&q) == &a && a.lab6_stride == 1);
    s->dequeue(&q, &a);

    // Multiple heap removals, including a non-root, followed by reuse.
    fresh(&a, 0, 1); fresh(&b, 10, 2); fresh(&c, 20, 3);
    s->enqueue(&q, &a); s->enqueue(&q, &b); s->enqueue(&q, &c);
    s->dequeue(&q, &b);
    assert(q.proc_num == 2);
    assert(s->pick_next(&q) == &a); s->dequeue(&q, &a);
    assert(s->pick_next(&q) == &c); s->dequeue(&q, &c);
    s->enqueue(&q, &b); s->dequeue(&q, &b);
    assert(q.proc_num == 0 && q.lab6_run_pool == NULL);
    cprintf("[Test Lab6 edge cases] PASS\n");
}
