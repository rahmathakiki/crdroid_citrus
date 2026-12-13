// SPDX-License-Identifier: GPL-2.0
/*
 * ring0rw: kernel-side read/write of another process's user memory.
 *
 * Device: /dev/ring0rw (mode 0600, root only)
 * ioctl RING0RW_READ / RING0RW_WRITE with struct ring0rw_req.
 */
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mm.h>
#include <linux/pid.h>
#include <linux/sched.h>
#include <linux/sched/task.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/types.h>

#define RING0RW_MAX_CHUNK	4096

struct ring0rw_req {
	__s32	pid;
	__u32	len;
	__u64	addr;	/* target address in the target process */
	__u64	buf;	/* user buffer in the caller */
};

#define RING0RW_IOC_MAGIC	'R'
#define RING0RW_READ		_IOWR(RING0RW_IOC_MAGIC, 1, struct ring0rw_req)
#define RING0RW_WRITE		_IOWR(RING0RW_IOC_MAGIC, 2, struct ring0rw_req)

static int ring0rw_transfer(struct ring0rw_req *req, bool write)
{
	struct pid *pid;
	struct task_struct *tsk;
	unsigned int gup = FOLL_FORCE | (write ? FOLL_WRITE : 0);
	u8 *bounce;
	u32 done = 0;
	int ret = 0;

	if (!req->len)
		return 0;

	bounce = kmalloc(RING0RW_MAX_CHUNK, GFP_KERNEL);
	if (!bounce)
		return -ENOMEM;

	pid = find_get_pid(req->pid);
	if (!pid) {
		ret = -ESRCH;
		goto out_free;
	}
	tsk = get_pid_task(pid, PIDTYPE_PID);
	put_pid(pid);
	if (!tsk) {
		ret = -ESRCH;
		goto out_free;
	}

	while (done < req->len) {
		u32 chunk = min_t(u32, RING0RW_MAX_CHUNK, req->len - done);
		int n;

		if (write) {
			if (copy_from_user(bounce, u64_to_user_ptr(req->buf + done), chunk)) {
				ret = -EFAULT;
				break;
			}
			n = access_process_vm(tsk, req->addr + done, bounce, chunk, gup | FOLL_WRITE);
		} else {
			n = access_process_vm(tsk, req->addr + done, bounce, chunk, gup);
		}

		if (n <= 0) {
			ret = n ? n : -EFAULT;
			break;
		}

		if (!write && copy_to_user(u64_to_user_ptr(req->buf + done), bounce, n)) {
			ret = -EFAULT;
			break;
		}
		done += n;
		if (n < chunk)
			break;
	}

	put_task_struct(tsk);
	req->len = done;
	ret = done ? 0 : ret;

out_free:
	kfree(bounce);
	return ret;
}

static long ring0rw_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
	struct ring0rw_req req;

	if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
		return -EFAULT;

	switch (cmd) {
	case RING0RW_READ:
		if (ring0rw_transfer(&req, false))
			return -EIO;
		break;
	case RING0RW_WRITE:
		if (ring0rw_transfer(&req, true))
			return -EIO;
		break;
	default:
		return -ENOTTY;
	}

	if (copy_to_user((void __user *)arg, &req, sizeof(req)))
		return -EFAULT;
	return 0;
}

static const struct file_operations ring0rw_fops = {
	.owner		= THIS_MODULE,
	.unlocked_ioctl	= ring0rw_ioctl,
	.compat_ioctl	= ring0rw_ioctl,
};

static struct miscdevice ring0rw_dev = {
	.minor	= MISC_DYNAMIC_MINOR,
	.name	= "ring0rw",
	.fops	= &ring0rw_fops,
	.mode	= 0600,
};

static int __init ring0rw_init(void)
{
	return misc_register(&ring0rw_dev);
}

static void __exit ring0rw_exit(void)
{
	misc_deregister(&ring0rw_dev);
}

module_init(ring0rw_init);
module_exit(ring0rw_exit);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Ring 0 process memory read/write");
