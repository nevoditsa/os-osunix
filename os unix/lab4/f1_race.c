// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/workqueue.h>
#include <linux/proc_fs.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/atomic.h>
#include <linux/delay.h>
#include <linux/version.h>

#define F1_STAGES 5

enum f1_state {
    F1_PENDING = 0,
    F1_RUNNING,
    F1_DONE,
};

struct f1_stage {
    struct work_struct queue_work;
    const char *name;
    atomic_t state;
    int seq;
};

static const char * const names_stage[F1_STAGES] = {
    "START",
    "LAP1",
    "PIT_STOP",
    "OVERTAKE",
    "FINISH",
};

static struct f1_stage stages[F1_STAGES];
static DEFINE_MUTEX(f1_lock);
static atomic_t flag = ATOMIC_INIT(0);
static int current_stage = -1;

static void work_handler(struct work_struct *queue_work)
{
    struct f1_stage *st = container_of(queue_work, struct f1_stage, queue_work);
    mutex_lock(&f1_lock);
    atomic_set(&st->state, F1_RUNNING);
    current_stage = st->seq - 1;
    mutex_unlock(&f1_lock);
    pr_info("[F1] Stage %s RUNNING (seq=%d)\n", st->name, st->seq);
    msleep(1000);
    mutex_lock(&f1_lock);
    atomic_set(&st->state, F1_DONE);
    mutex_unlock(&f1_lock);
    pr_info("[F1] Stage %s DONE (seq=%d)\n", st->name, st->seq);
    if (st->seq < F1_STAGES && !atomic_read(&flag)) {
        schedule_work(&stages[st->seq].queue_work);
    }
}

static ssize_t f1_proc_read(struct file *file, char __user *buf, size_t count, loff_t *ppos) {
    char kbuf[512];
    int len = 0;
    int i;
    (void)file;
    mutex_lock(&f1_lock);
    len += scnprintf(kbuf + len, sizeof(kbuf) - len, "F1 RACE STATUS\n");
    len += scnprintf(kbuf + len, sizeof(kbuf) - len, "stage       state      seq\n");
    for (i = 0; i < F1_STAGES; i++) {
        const char *state_str;
        int st = atomic_read(&stages[i].state);
        switch (st) {
        case F1_PENDING: state_str = "PENDING"; break;
        case F1_RUNNING: state_str = "RUNNING"; break;
        case F1_DONE:    state_str = "DONE";    break;
        default:         state_str = "unknown";       break;
        }
        len += scnprintf(kbuf + len, sizeof(kbuf) - len, "%-11s %-10s %d\n",
                         stages[i].name, state_str, stages[i].seq);
    }
    len += scnprintf(kbuf + len, sizeof(kbuf) - len, "current: %s\n",
                     current_stage >= 0 ? stages[current_stage].name : "none");
    mutex_unlock(&f1_lock);
    return simple_read_from_buffer(buf, count, ppos, kbuf, len);
}

static const struct proc_ops f1_proc_ops = {
    .proc_read = f1_proc_read,
};

static int __init f1_init(void)
{
    int i;
    atomic_set(&flag, 0);
    current_stage = -1;
    for (i = 0; i < F1_STAGES; i++) {
        stages[i].name = names_stage[i];
        stages[i].seq = i + 1;
        atomic_set(&stages[i].state, F1_PENDING);
        INIT_WORK(&stages[i].queue_work, work_handler);
    }
    if (!proc_create("f1_race", 0, NULL, &f1_proc_ops)) {
        pr_err("Failed to create /proc/f1_race\n");
        return -ENOMEM;
    }
    pr_info("[F1] Module loaded, first stage\n");
    schedule_work(&stages[0].queue_work);
    return 0;
}

static void __exit f1_exit(void) {
    int i;
    atomic_set(&flag, 1);
    remove_proc_entry("f1_race", NULL);
    for (i = 0; i < F1_STAGES; i++) {
        cancel_work_sync(&stages[i].queue_work);
    }
    pr_info("[F1] Module unloaded\n");
}

module_init(f1_init);
module_exit(f1_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("nevod");
MODULE_DESCRIPTION("Горизонтально масштабируемый сервис"); 
