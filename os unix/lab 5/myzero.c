// SPDX-License-Identifier: GPL-2.0-only
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/highmem.h>
#include <linux/slab.h>

#define DEV_NAME   "myzero"
#define DEV_SIZE   (1024 * 1024)
#define SEC_SIZE   512

static int major_id;
static struct gendisk *dev_disk;
static struct blk_mq_tag_set tag_set;

static blk_status_t queue_rq_handler(struct blk_mq_hw_ctx *hctx, const struct blk_mq_queue_data *bd) {
    struct request *rq = bd->rq;
    struct req_iterator iter;
    struct bio_vec bvec;
    (void)hctx;
    if (req_op(rq) != REQ_OP_READ) {
        pr_err("[myzero] Operation not supported\n");
        blk_mq_end_request(rq, BLK_STS_IOERR);
        return BLK_STS_OK;
    }
    blk_mq_start_request(rq);
    rq_for_each_segment(bvec, rq, iter) {
        void *addr = kmap_local_page(bvec.bv_page);
        memset(addr + bvec.bv_offset, 0, bvec.bv_len);
        kunmap_local(addr);
    }
    blk_mq_end_request(rq, BLK_STS_OK);
    return BLK_STS_OK;
}

static const struct blk_mq_ops mq_ops = {
    .queue_rq = queue_rq_handler,
};

static const struct block_device_operations blk_fops = {
    .owner = THIS_MODULE,
};

static int __init myzero_init(void) {
    int ret;
    pr_info("[myzero] Module loading\n");
    major_id = register_blkdev(0, DEV_NAME);
    if (major_id < 0) {
        pr_err("[myzero] Failed to register block device\n");
        return major_id;
    }
    memset(&tag_set, 0, sizeof(tag_set));
    tag_set.ops = &mq_ops;
    tag_set.nr_hw_queues = 1;
    tag_set.queue_depth = 128;
    tag_set.numa_node = NUMA_NO_NODE;
    tag_set.flags = 0;
    ret = blk_mq_alloc_tag_set(&tag_set);
    if (ret) {
        pr_err("[myzero] Failed to alloc tag set: %d\n", ret);
        goto err_unregister;
    }
    dev_disk = blk_mq_alloc_disk(&tag_set, NULL, NULL);
    if (IS_ERR(dev_disk)) {
        ret = PTR_ERR(dev_disk);
        pr_err("[myzero] Failed to alloc disk: %d\n", ret);
        goto err_tag_set;
    }
    dev_disk->major = major_id;
    dev_disk->first_minor = 0;
    dev_disk->minors = 1;
    dev_disk->fops = &blk_fops;
    snprintf(dev_disk->disk_name, DISK_NAME_LEN, "%s", DEV_NAME);
    set_capacity(dev_disk, DEV_SIZE / SEC_SIZE);
    ret = add_disk(dev_disk);
    if (ret) {
        pr_err("[myzero] Failed to add disk: %d\n", ret);
        goto err_disk;
    }
    pr_info("[myzero] /dev/%s created (%d bytes)\n", DEV_NAME, DEV_SIZE);
    return 0;

err_disk:
    put_disk(dev_disk);
err_tag_set:
    blk_mq_free_tag_set(&tag_set);
err_unregister:
    unregister_blkdev(major_id, DEV_NAME);
    return ret;
}

static void __exit myzero_exit(void)
{
    del_gendisk(dev_disk);
    put_disk(dev_disk);
    blk_mq_free_tag_set(&tag_set);
    unregister_blkdev(major_id, DEV_NAME);
    pr_info("[myzero] Module unloaded\n");
}

module_init(myzero_init);
module_exit(myzero_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("nevod");
MODULE_DESCRIPTION("Имитатор /dev/zero");
