/*
 * monitor.c - Multi-Container Memory Monitor (Linux Kernel Module)
 * * Integrated Tasks 4, 5, and 6:
 * - Periodic RSS monitoring via Timer (Task 4)
 * - Soft/Hard limit enforcement (Task 4)
 * - IOCTL Registration with PID Validation & Duplicate Checks (Task 5)
 * - Mutex-protected list access (Task 5)
 * - Resource cleanup on module unload & process exit (Task 6)
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/timer.h>
#include <linux/sched/mm.h>
#include <linux/sched/signal.h>
#include <linux/sched/task.h>
#include <linux/mm.h>
#include <linux/slab.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include "monitor_ioctl.h"

#define DEVICE_NAME "container_monitor"
#define CHECK_INTERVAL_SEC 1

/* ==============================================================
 * TASK 4: Node Structure
 * ============================================================== */
struct monitored_process {
    pid_t pid;
    char container_id[32];
    unsigned long soft_limit;
    unsigned long hard_limit;
    bool soft_warned;
    struct list_head list;
};

/* ==============================================================
 * TASK 5: Mutex and List Setup
 * ============================================================== */
static LIST_HEAD(monitored_list);
static DEFINE_MUTEX(monitor_lock);

/* Internal device and timer state */
static struct timer_list monitor_timer;
static dev_t dev_num;
static struct cdev c_dev;
static struct class *cl;

/* ---------------------------------------------------------------
 * RSS Helper (Memory Monitoring Logic)
 * --------------------------------------------------------------- */
static long get_rss_bytes(pid_t pid) {
    struct task_struct *task;
    struct mm_struct *mm;
    long rss_pages = 0;

    rcu_read_lock();
    task = pid_task(find_vpid(pid), PIDTYPE_PID);
    if (!task) { 
        rcu_read_unlock(); 
        return -1; 
    }
    get_task_struct(task);
    rcu_read_unlock();

    mm = get_task_mm(task);
    if (mm) { 
        rss_pages = get_mm_rss(mm); 
        mmput(mm); 
    }
    put_task_struct(task);
    return rss_pages * PAGE_SIZE;
}

/* ---------------------------------------------------------------
 * Event Reporting (Soft/Hard Limit Policies)
 * --------------------------------------------------------------- */
static void log_soft_limit_event(const char *container_id, pid_t pid, unsigned long limit_bytes, long rss_bytes) {
    printk(KERN_WARNING "[container_monitor] SOFT LIMIT EXCEEDED: container=%s pid=%d rss=%ld limit=%lu\n",
           container_id, pid, rss_bytes, limit_bytes);
}

static void kill_process(const char *container_id, pid_t pid, unsigned long limit_bytes, long rss_bytes) {
    struct task_struct *task;
    rcu_read_lock();
    task = pid_task(find_vpid(pid), PIDTYPE_PID);
    if (task) {
        send_sig(SIGKILL, task, 1);
    }
    rcu_read_unlock();

    printk(KERN_WARNING "[container_monitor] HARD LIMIT KILL: container=%s pid=%d rss=%ld limit=%lu\n",
           container_id, pid, rss_bytes, limit_bytes);
}

/* ---------------------------------------------------------------
 * Timer Callback (TASK 4 & 6: Periodic Checks and Auto-Cleanup)
 * --------------------------------------------------------------- */
static void timer_callback(struct timer_list *t) {
    struct monitored_process *entry, *tmp;
    long rss;

    mutex_lock(&monitor_lock);
    list_for_each_entry_safe(entry, tmp, &monitored_list, list) {
        rss = get_rss_bytes(entry->pid);
        
        // Task 6: Cleanup stale entries if process died
        if (rss == -1) { 
            list_del(&entry->list); 
            kfree(entry); 
            continue; 
        }

        // Task 4: Enforcement Policy
        if (rss > entry->hard_limit) {
            kill_process(entry->container_id, entry->pid, entry->hard_limit, rss);
            list_del(&entry->list); 
            kfree(entry);
        } else if (rss > entry->soft_limit && !entry->soft_warned) {
            log_soft_limit_event(entry->container_id, entry->pid, entry->soft_limit, rss);
            entry->soft_warned = true;
        }
    }
    mutex_unlock(&monitor_lock);

    mod_timer(&monitor_timer, jiffies + CHECK_INTERVAL_SEC * HZ);
}

/* ---------------------------------------------------------------
 * IOCTL Handler (TASK 5: Connection Bridge & Safety)
 * --------------------------------------------------------------- */
static long monitor_ioctl(struct file *f, unsigned int cmd, unsigned long arg) {
    struct monitor_request req;
    struct monitored_process *entry, *tmp, *new_node;
    struct pid *pid_struct;

    if (copy_from_user(&req, (struct monitor_request __user *)arg, sizeof(req)))
        return -EFAULT;

    if (cmd == MONITOR_REGISTER) {
        // Task 5: PID Validation
        pid_struct = find_get_pid(req.pid);
        if (!pid_struct) return -ESRCH;
        put_pid(pid_struct);

        mutex_lock(&monitor_lock);

        // Task 5: Duplicate Prevention
        list_for_each_entry(entry, &monitored_list, list) {
            if (entry->pid == req.pid) {
                entry->soft_limit = req.soft_limit_bytes;
                entry->hard_limit = req.hard_limit_bytes;
                entry->soft_warned = false;
                mutex_unlock(&monitor_lock);
                return 0;
            }
        }

        // New Node Allocation
        new_node = kmalloc(sizeof(*new_node), GFP_KERNEL);
        if (!new_node) {
            mutex_unlock(&monitor_lock);
            return -ENOMEM;
        }
        new_node->pid = req.pid;
        new_node->soft_limit = req.soft_limit_bytes;
        new_node->hard_limit = req.hard_limit_bytes;
        new_node->soft_warned = false;
        strncpy(new_node->container_id, req.container_id, 31);

        list_add(&new_node->list, &monitored_list);
        mutex_unlock(&monitor_lock);
        return 0;
    }

    if (cmd == MONITOR_UNREGISTER) {
        mutex_lock(&monitor_lock);
        list_for_each_entry_safe(entry, tmp, &monitored_list, list) {
            if (entry->pid == req.pid) {
                list_del(&entry->list);
                kfree(entry);
                mutex_unlock(&monitor_lock);
                return 0;
            }
        }
        mutex_unlock(&monitor_lock);
        return -ENOENT;
    }

    return -EINVAL;
}

static struct file_operations fops = {
    .owner = THIS_MODULE,
    .unlocked_ioctl = monitor_ioctl,
};

/* ---------------------------------------------------------------
 * Module Initialization
 * --------------------------------------------------------------- */
static int __init monitor_init(void) {
    if (alloc_chrdev_region(&dev_num, 0, 1, DEVICE_NAME) < 0) return -1;
    cl = class_create(THIS_MODULE, DEVICE_NAME);
    if (IS_ERR(cl)) { 
        unregister_chrdev_region(dev_num, 1); 
        return PTR_ERR(cl); 
    }
    if (IS_ERR(device_create(cl, NULL, dev_num, NULL, DEVICE_NAME))) {
        class_destroy(cl); 
        unregister_chrdev_region(dev_num, 1); 
        return -1;
    }
    cdev_init(&c_dev, &fops);
    if (cdev_add(&c_dev, dev_num, 1) < 0) {
        device_destroy(cl, dev_num); 
        class_destroy(cl);
        unregister_chrdev_region(dev_num, 1); 
        return -1;
    }

    timer_setup(&monitor_timer, timer_callback, 0);
    mod_timer(&monitor_timer, jiffies + CHECK_INTERVAL_SEC * HZ);
    
    printk(KERN_INFO "[container_monitor] Guard is online (Tasks 4, 5, 6 active).\n");
    return 0;
}

/* ---------------------------------------------------------------
 * Module Exit (TASK 6: Verification of Clean Teardown)
 * --------------------------------------------------------------- */
static void __exit monitor_exit(void) {
    struct monitored_process *entry, *tmp;

    // 1. Stop timer so it doesn't access the list while we free it
    del_timer_sync(&monitor_timer);

    // 2. Free all remaining list entries
    mutex_lock(&monitor_lock);
    list_for_each_entry_safe(entry, tmp, &monitored_list, list) {
        list_del(&entry->list);
        kfree(entry);
    }
    mutex_unlock(&monitor_lock);

    // 3. Clean up device and class
    cdev_del(&c_dev);
    device_destroy(cl, dev_num);
    class_destroy(cl);
    unregister_chrdev_region(dev_num, 1);
    
    printk(KERN_INFO "[container_monitor] Guard is offline (Teardown complete).\n");
}

module_init(monitor_init);
module_exit(monitor_exit);
MODULE_LICENSE("GPL");
