/*
 * Phoenix Stage 9 provenance: Sakion-Team/Re-Kernel LKM-Source @
 * ac08296174d7fb2801c0eee1084f067a34f8a0fe ("fix linux version
 * check"), the exact source the 6.6 Voice Stage 8 build used
 * (BUILD-REPORT-Stage8: Sakion-Team/Re-Kernel @ac08296, shipped
 * as rekernel.ko in the ramdisk). Phoenix AK3 is image-only, so
 * Stage 9 builds Re-Kernel built-in (=y). 4.14 adaptations are
 * marked "Phoenix 4.14" below; everything else is upstream.
 */
/*
 * Copyright (c) Sakion Team. All rights reserved.
 *
 * File name: rekernel_binder.c
 * Description: Re:Kernel binder hooks. Binder alloc/preset/reply/
 *              transaction hooks emit events when a frozen target
 *              is about to be woken. Standard Binder
 *              allocation/write-done tracepoints
 *              (CLEAN_UP_ASYNC_BINDER) arrange deferred cleanup
 *              of superseded async transactions marked
 *              TF_UPDATE_TXN.
 *
 * Phoenix 4.14 adaptations (this tree has no GKI vendor hooks —
 * include/trace/hooks/binder.h is absent at c0585c1 — and its
 * binder core structs lived in binder.c, not binder_internal.h):
 *  - The four android_vh_binder_* vendor hooks become direct
 *    calls from binder.c / binder_alloc.c at the equivalent
 *    points (see include/linux/rekernel_hooks.h). Handler bodies
 *    are upstream's; the alloc handler takes the 5.10-variant
 *    arguments (size, alloc, is_async) that
 *    binder_alloc_new_buf_locked() has at the call site.
 *  - Non-exported binder symbols are direct externs instead of
 *    a kprobe on kallsyms_lookup_name: binder_alloc_free_buf()
 *    (binder_alloc.h), binder_stats and binder_proc_dec_tmpref()
 *    (de-static'd in binder.c, declared in binder_internal.h).
 *    Built-in code does not need the LKM's symbol hunt, and this
 *    removes the KALLSYMS_ALL / inlining fragility of resolving
 *    statics by name.
 *  - binder_proc has no is_frozen / outstanding_txns on 4.14
 *    (both arrived with the 5.16 BINDER_FREEZE ioctl). The
 *    is_frozen checks are dropped (line_is_frozen() on the task
 *    covers freeze state here) and the outstanding_txns
 *    accounting is dropped; the node->local_strong_refs guard,
 *    which is the refcount-safety condition, is kept.
 *  - Struct layouts come from binder_internal.h, which Stage 9
 *    now populates with the definitions moved verbatim out of
 *    binder.c (same layouts, no semantic change).
 */
#include <linux/version.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/list.h>
#include <linux/rbtree.h>
#include <linux/hashtable.h>
#include <linux/tracepoint.h>
#include <linux/workqueue.h>
#include "../android/binder_internal.h"
#include "../android/binder_alloc.h"
#include "rekernel_internal.h"

#ifdef CLEAN_UP_ASYNC_BINDER
static struct workqueue_struct *binder_cleanup_wq;
static struct tracepoint *binder_alloc_buf_tp;
static struct tracepoint *binder_write_done_tp;
static DEFINE_HASHTABLE(binder_cleanup_pending, 6);
static DEFINE_SPINLOCK(binder_cleanup_lock);

struct binder_cleanup_work {
	struct work_struct work;
	struct hlist_node entry;
	struct task_struct *sender;
	struct binder_proc *proc;
	/* Identity only: the worker must rediscover this transaction in the queue. */
	struct binder_transaction *transaction;
	int transaction_id;
	binder_uintptr_t node_ptr;
	binder_uintptr_t node_cookie;
	int node_id;
	bool write_done;
};

/* Stable UAPI value; some older vendor headers do not name this flag. */
#define REKERNEL_TF_UPDATE_TXN 0x40
#endif

/*
 * Phoenix 4.14: called from binder_alloc_new_buf_locked() in
 * binder_alloc.c after the total size is computed and padded,
 * before the async-space check, with alloc->mutex held (the same
 * point and locking as the GKI vendor hook). The body is
 * upstream's 5.10-variant handler.
 */
void rekernel_binder_alloc_hook(size_t size, struct binder_alloc *alloc, int is_async)
{
	struct task_struct *p = NULL;

	if (!alloc)
		return;

	if (is_async
		&& (alloc->free_async_space < 3 * (size + sizeof(struct binder_buffer))
		|| (alloc->free_async_space < WARN_AHEAD_SPACE))) {
		rcu_read_lock();
		p = find_task_by_vpid(alloc->pid);
		rcu_read_unlock();
		if (p != NULL && line_is_frozen(p)) {
#ifdef DEBUG
			pr_info("[Re-Kernel] Binder Free buffer full! from=%d | target=%d\n", task_uid(current).val, task_uid(p).val);
#endif
			if (rekernel_netlink_ready()) {
				char binder_kmsg[PACKET_SIZE];
				int len = scnprintf(binder_kmsg, sizeof(binder_kmsg), "type=Binder,bindertype=free_buffer_full,oneway=1,from_pid=%d,from=%d,target_pid=%d,target=%d,rpc_name=%s,code=%d;", task_tgid_nr(current), task_uid(current).val, task_tgid_nr(p), task_uid(p).val, "FREE_BUFFER_FULL", -1);
				sendMessage(binder_kmsg, len);
			}
		}
	}
}

static struct hlist_head *binder_procs = NULL;
static struct mutex *binder_procs_lock = NULL;

/*
 * Phoenix 4.14: called from binder_open() in binder.c right after
 * the new proc joins binder_procs. Upstream's <6.6 preset
 * signature; the pointers are recorded once, as upstream.
 */
void rekernel_binder_preset_hook(struct hlist_head *hhead, struct mutex *lock)
{
	if (binder_procs == NULL)
		binder_procs = hhead;

	if (binder_procs_lock == NULL)
		binder_procs_lock = lock;
}

/*
 * Phoenix 4.14: called from binder_transaction() in binder.c on
 * the reply path once target_proc is resolved and refcounted.
 * Body is upstream's.
 */
void rekernel_binder_reply_hook(struct binder_proc *target_proc, struct binder_proc *proc,
	struct binder_thread *thread, struct binder_transaction_data *tr)
{
	if (target_proc
		&& (NULL != target_proc->tsk)
		&& (NULL != proc->tsk)
		&& (task_uid(target_proc->tsk).val <= MAX_SYSTEM_UID)
		&& (proc->pid != target_proc->pid)
		&& line_is_frozen(target_proc->tsk)) {
#ifdef DEBUG
		pr_info("[Re-Kernel] Sync Binder Reply! from=%d | target=%d\n", task_uid(proc->tsk).val, task_uid(target_proc->tsk).val);
#endif
		if (rekernel_netlink_ready()) {
			char binder_kmsg[PACKET_SIZE];
			int len = scnprintf(binder_kmsg, sizeof(binder_kmsg), "type=Binder,bindertype=reply,oneway=0,from_pid=%d,from=%d,target_pid=%d,target=%d,rpc_name=%s,code=%d;", task_tgid_nr(proc->tsk), task_uid(proc->tsk).val, task_tgid_nr(target_proc->tsk), task_uid(target_proc->tsk).val, "SYNC_BINDER_REPLY", -1);
			sendMessage(binder_kmsg, len);
		}
	}
}

static long line_copy_from_user_compatible(void *dst, const void __user *src, size_t size)
{
	/* Phoenix 4.14: pre-6.1 path, as upstream. */
	return copy_from_user(dst, src, size);
}

/*
 * Phoenix 4.14: called from binder_transaction() in binder.c on
 * the non-reply path once target_proc is resolved and
 * refcounted, while tr->data.ptr.buffer still points at the
 * sender's userspace parcel (the copy into the target buffer
 * happens later). Body is upstream's.
 */
void rekernel_binder_trans_hook(struct binder_proc *target_proc, struct binder_proc *proc,
	struct binder_thread *thread, struct binder_transaction_data *tr)
{
	char buf_data[INTERFACETOKEN_BUFF_SIZE];
	size_t buf_data_size;
	char buf[INTERFACETOKEN_BUFF_SIZE] = {0};
	int i = 0;
	int j = 0;

	if (!(tr->flags & TF_ONE_WAY) /* sync binder */
		&& target_proc
		&& (NULL != target_proc->tsk)
		&& (NULL != proc->tsk)
		&& (task_uid(target_proc->tsk).val > MIN_USERAPP_UID)
		&& (proc->pid != target_proc->pid)
		&& line_is_frozen(target_proc->tsk)) {
#ifdef DEBUG
		pr_info("[Re-Kernel] Sync Binder Transaction! from=%d | target=%d\n", task_uid(proc->tsk).val, task_uid(target_proc->tsk).val);
#endif
		if (rekernel_netlink_ready()) {
			char binder_kmsg[PACKET_SIZE];
			int len = scnprintf(binder_kmsg, sizeof(binder_kmsg), "type=Binder,bindertype=transaction,oneway=0,from_pid=%d,from=%d,target_pid=%d,target=%d,rpc_name=%s,code=%d;", task_tgid_nr(proc->tsk), task_uid(proc->tsk).val, task_tgid_nr(target_proc->tsk), task_uid(target_proc->tsk).val, "SYNC_BINDER", -1);
			sendMessage(binder_kmsg, len);
		}
	}

	if ((tr->flags & TF_ONE_WAY) /* async binder */
		&& target_proc
		&& (NULL != target_proc->tsk)
		&& (NULL != proc->tsk)
		&& (task_uid(target_proc->tsk).val > MIN_USERAPP_UID)
		&& (proc->pid != target_proc->pid)
		&& line_is_frozen(target_proc->tsk)) {
		buf_data_size = tr->data_size > INTERFACETOKEN_BUFF_SIZE ? INTERFACETOKEN_BUFF_SIZE : tr->data_size;
		if (!line_copy_from_user_compatible(buf_data, (char*)tr->data.ptr.buffer, buf_data_size)) {
			if (buf_data_size > PARCEL_OFFSET) {
				char *p = (char *)(buf_data) + PARCEL_OFFSET;
				j = PARCEL_OFFSET + 1;
				while (i < INTERFACETOKEN_BUFF_SIZE && j < buf_data_size && *p != '\0') {
					buf[i++] = *p;
					j += 2;
					p += 2;
				}
				if (i == INTERFACETOKEN_BUFF_SIZE) buf[i-1] = '\0';
			}
#ifdef DEBUG
			pr_info("[Re-Kernel] ASync Binder Transaction! from=%d | target=%d\n", task_uid(proc->tsk).val, task_uid(target_proc->tsk).val);
#endif
			if (rekernel_netlink_ready()) {
				char binder_kmsg[PACKET_SIZE];
				int len = scnprintf(binder_kmsg, sizeof(binder_kmsg), "type=Binder,bindertype=transaction,oneway=1,from_pid=%d,from=%d,target_pid=%d,target=%d,rpc_name=%s,code=%d;", task_tgid_nr(proc->tsk), task_uid(proc->tsk).val, task_tgid_nr(target_proc->tsk), task_uid(target_proc->tsk).val, buf, tr->code);
				sendMessage(binder_kmsg, len);
			}
		}
	}
}

#ifdef CLEAN_UP_ASYNC_BINDER
static bool binder_can_update_transaction(struct binder_transaction* t1, struct binder_transaction* t2)
{
	if (!t1 || !t2 || !t1->buffer || !t2->buffer ||
	    !t1->buffer->target_node || !t2->buffer->target_node ||
	    !t1->to_proc || !t2->to_proc)
		return false;
	if ((t1->flags & t2->flags & (TF_ONE_WAY | REKERNEL_TF_UPDATE_TXN)) !=
	    (TF_ONE_WAY | REKERNEL_TF_UPDATE_TXN))
		return false;
	/* Only buffers without embedded Binder objects or FDs can be detached. */
	if (t1->buffer->offsets_size != 0 || t2->buffer->offsets_size != 0)
		return false;
	if (t1->to_proc->tsk == t2->to_proc->tsk && t1->code == t2->code &&
		t1->flags == t2->flags && t1->buffer->pid == t2->buffer->pid &&
		t1->buffer->target_node->ptr == t2->buffer->target_node->ptr &&
		t1->buffer->target_node->cookie == t2->buffer->target_node->cookie)
		return true;
	return false;
}

static struct binder_node *binder_cleanup_find_node_ilocked(struct binder_cleanup_work *cleanup)
{
	struct rb_node *rb = cleanup->proc->nodes.rb_node;

	while (rb) {
		struct binder_node *node = rb_entry(rb, struct binder_node, rb_node);

		if (cleanup->node_ptr < node->ptr)
			rb = rb->rb_left;
		else if (cleanup->node_ptr > node->ptr)
			rb = rb->rb_right;
		else
			return node->debug_id == cleanup->node_id &&
				node->cookie == cleanup->node_cookie ? node : NULL;
	}
	return NULL;
}

static void binder_cleanup_put_proc(struct binder_proc *proc)
{
	/* Phoenix 4.14: direct extern (de-static'd in binder.c)
	 * instead of upstream's kallsyms-resolved pointer + manual
	 * tmpref fallback. Same semantics: drop tmp_ref, free the
	 * proc if it is dead and threadless. */
	binder_proc_dec_tmpref(proc);
}

static void binder_cleanup_worker(struct work_struct *work)
{
	struct binder_cleanup_work *cleanup = container_of(work, struct binder_cleanup_work, work);
	struct binder_proc *proc = cleanup->proc;
	struct binder_node *node;
	struct binder_transaction *candidate = NULL, *latest;
	struct binder_work *w, *next;
	LIST_HEAD(outdated);

	if (!cleanup->write_done)
		goto out;

	for (;;) {
		spin_lock(&proc->inner_lock);
		/* Phoenix 4.14: no proc->is_frozen (5.16 BINDER_FREEZE
		 * state); line_is_frozen() covers task freeze here. */
		if (proc->is_dead || !line_is_frozen(proc->tsk))
			goto unlock_proc;
		node = binder_cleanup_find_node_ilocked(cleanup);
		if (!node)
			goto unlock_proc;
		/*
		 * The node is live only while inner_lock is held. A nonblocking
		 * trylock avoids reversing Binder's node -> inner lock dependency.
		 * On contention, drop inner_lock and look up the node again.
		 */
		if (spin_trylock(&node->lock))
			break;
		spin_unlock(&proc->inner_lock);
		cond_resched();
	}

	/* Allocation precedes validation. Only a still-queued candidate counts. */
	list_for_each_entry(w, &node->async_todo, entry) {
		struct binder_transaction *t;

		if (w->type != BINDER_WORK_TRANSACTION)
			continue;
		t = container_of(w, struct binder_transaction, work);
		if (t == cleanup->transaction && t->debug_id == cleanup->transaction_id) {
			candidate = t;
			break;
		}
	}
	if (!candidate)
		goto unlock_node;

	/* Writes may batch updates, and different senders can finish out of order. */
	latest = candidate;
	list_for_each_entry(w, &node->async_todo, entry) {
		struct binder_transaction *t;

		if (w->type != BINDER_WORK_TRANSACTION)
			continue;
		t = container_of(w, struct binder_transaction, work);
		if (binder_can_update_transaction(t, candidate))
			latest = t;
	}
	list_for_each_entry_safe(w, next, &node->async_todo, entry) {
		struct binder_transaction *t;

		if (w == &latest->work)
			break;
		if (w->type != BINDER_WORK_TRANSACTION)
			continue;
		t = container_of(w, struct binder_transaction, work);
		if (!binder_can_update_transaction(t, latest))
			continue;
		/* Phoenix 4.14: no proc->outstanding_txns accounting
		 * (5.16 freeze-era field). The local_strong_refs guard
		 * below is the refcount-safety condition and is kept. */
		if (node->local_strong_refs <= 1)
			break;
		/*
		 * A zero-offset buffer only owns a target-node strong reference.
		 * The newest update keeps that reference non-final, matching the
		 * early return in binder_dec_node_nilocked(node, 1, 0).
		 */
		node->local_strong_refs--;
		t->buffer->target_node = NULL;
		t->buffer->transaction = NULL;
		list_move_tail(&w->entry, &outdated);
#ifdef DEBUG
		pr_info("[Re-Kernel] free_outdated txn %d supersedes %d\n", latest->debug_id, t->debug_id);
#endif
	}
unlock_node:
	spin_unlock(&node->lock);
unlock_proc:
	spin_unlock(&proc->inner_lock);
	list_for_each_entry_safe(w, next, &outdated, entry) {
		struct binder_transaction *t = container_of(w, struct binder_transaction, work);

		list_del_init(&w->entry);
		binder_alloc_free_buf(&proc->alloc, t->buffer);
		kfree(t);
		atomic_inc(&binder_stats.obj_deleted[BINDER_STAT_TRANSACTION]);
	}
out:
	binder_cleanup_put_proc(proc);
	kfree(cleanup);
}

static void line_binder_transaction_alloc_buf(void *data, struct binder_buffer *buffer)
{
	struct binder_transaction *t = buffer->transaction;
	struct binder_node *node = buffer->target_node;
	struct binder_proc *proc;
	struct binder_cleanup_work *cleanup;

	if (!t || !node || !t->to_proc || buffer->offsets_size != 0 ||
	    (t->flags & (TF_ONE_WAY | REKERNEL_TF_UPDATE_TXN)) !=
	    (TF_ONE_WAY | REKERNEL_TF_UPDATE_TXN))
		return;
	proc = t->to_proc;
	if (!proc->tsk || !line_is_frozen(proc->tsk))
		return;
	cleanup = kmalloc(sizeof(*cleanup), GFP_ATOMIC);
	if (!cleanup)
		return;
	cleanup->proc = proc;
	cleanup->sender = current;
	cleanup->transaction = t;
	cleanup->transaction_id = t->debug_id;
	cleanup->node_ptr = node->ptr;
	cleanup->node_cookie = node->cookie;
	cleanup->node_id = node->debug_id;
	cleanup->write_done = false;
	INIT_WORK(&cleanup->work, binder_cleanup_worker);
	spin_lock(&proc->inner_lock);
	/* Phoenix 4.14: no proc->is_frozen; see worker note. */
	if (proc->is_dead) {
		spin_unlock(&proc->inner_lock);
		kfree(cleanup);
		return;
	}
	/* The live transaction protects proc until we take our own reference. */
	proc->tmp_ref++;
	spin_unlock(&proc->inner_lock);
	spin_lock(&binder_cleanup_lock);
	hash_add(binder_cleanup_pending, &cleanup->entry, (unsigned long)current);
	spin_unlock(&binder_cleanup_lock);
}

static void line_binder_write_done(void *data, int ret)
{
	struct binder_cleanup_work *cleanup;
	struct hlist_node *next;

	spin_lock(&binder_cleanup_lock);
	hash_for_each_possible_safe(binder_cleanup_pending, cleanup, next, entry,
		(unsigned long)current) {
		if (cleanup->sender != current)
			continue;
		hash_del(&cleanup->entry);
		/* A failing write can still have accepted earlier commands. */
		cleanup->write_done = true;
		queue_work(binder_cleanup_wq, &cleanup->work);
	}
	spin_unlock(&binder_cleanup_lock);
}

static void binder_cleanup_find_tracepoints(struct tracepoint *tp, void *data)
{
	if (!strcmp(tp->name, "binder_transaction_alloc_buf"))
		binder_alloc_buf_tp = tp;
	else if (!strcmp(tp->name, "binder_write_done"))
		binder_write_done_tp = tp;
}
#endif

int register_binder(void)
{
	/* Phoenix 4.14: the four binder hooks are direct calls from
	 * binder.c / binder_alloc.c, wired at compile time; there is
	 * nothing to register. Kept so rekernel_main.c keeps
	 * upstream's init ordering and error paths. */
	return LINE_SUCCESS;
}

void unregister_binder(void)
{
	/* Phoenix 4.14: built-in; nothing to unregister. */
}

#ifdef CLEAN_UP_ASYNC_BINDER
int register_binder_cleanup(void) {
	int rc = LINE_SUCCESS;

	/* Phoenix 4.14: binder_alloc_free_buf / binder_stats /
	 * binder_proc_dec_tmpref are direct externs (see header
	 * note), so upstream's kprobe-on-kallsyms_lookup_name
	 * resolution and Rust-Binder probe are gone. The two
	 * standard binder tracepoints exist on this tree
	 * (drivers/android/binder_trace.h). */
	for_each_kernel_tracepoint(binder_cleanup_find_tracepoints, NULL);
	if (!binder_alloc_buf_tp || !binder_write_done_tp) {
		pr_err("binder async cleanup: missing %s tracepoint\n",
			!binder_alloc_buf_tp ? "binder_transaction_alloc_buf" : "binder_write_done");
		return -ENOENT;
	}

	binder_cleanup_wq = alloc_workqueue("rekernel_binder_cleanup", WQ_UNBOUND | WQ_MEM_RECLAIM, 1);
	if (!binder_cleanup_wq)
		return -ENOMEM;

	/* Install the completion callback before collecting any allocations. */
	rc = tracepoint_probe_register(binder_write_done_tp, line_binder_write_done, NULL);
	if (rc != LINE_SUCCESS)
		goto destroy_cleanup_wq;
	rc = tracepoint_probe_register(binder_alloc_buf_tp, line_binder_transaction_alloc_buf, NULL);
	if (rc != LINE_SUCCESS)
		goto unregister_write_done;

	return LINE_SUCCESS;

unregister_write_done:
	tracepoint_probe_unregister(binder_write_done_tp, line_binder_write_done, NULL);
	tracepoint_synchronize_unregister();
destroy_cleanup_wq:
	pr_err("register binder async cleanup tracepoints failed, rc=%d\n", rc);
	destroy_workqueue(binder_cleanup_wq);
	binder_cleanup_wq = NULL;
	return rc;
}

void unregister_binder_cleanup(void) {
	struct binder_cleanup_work *cleanup;
	struct hlist_node *next;
	int bucket;

	tracepoint_probe_unregister(binder_alloc_buf_tp, line_binder_transaction_alloc_buf, NULL);
	tracepoint_synchronize_unregister();
	tracepoint_probe_unregister(binder_write_done_tp, line_binder_write_done, NULL);
	tracepoint_synchronize_unregister();
	/* In-flight writes without write_done must only release their references. */
	hash_for_each_safe(binder_cleanup_pending, bucket, next, cleanup, entry) {
		hash_del(&cleanup->entry);
		queue_work(binder_cleanup_wq, &cleanup->work);
	}
	destroy_workqueue(binder_cleanup_wq);
	binder_cleanup_wq = NULL;
}
#endif
