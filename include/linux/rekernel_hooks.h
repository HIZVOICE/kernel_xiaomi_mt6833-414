/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_REKERNEL_HOOKS_H
#define _LINUX_REKERNEL_HOOKS_H

/*
 * Re:Kernel hook entry points (Phoenix Stage 9).
 *
 * Upstream Re:Kernel registers these handlers on GKI vendor
 * hooks (android_vh_binder_*, android_vh_do_send_sig_info).
 * This 4.14 tree has no vendor-hook infrastructure, so the
 * handlers are called directly from the equivalent points:
 *
 *  - rekernel_binder_alloc_hook():  binder_alloc_new_buf_locked()
 *    in drivers/android/binder_alloc.c, after the total buffer
 *    size is computed, alloc->mutex held.
 *  - rekernel_binder_preset_hook(): binder_open() in
 *    drivers/android/binder.c, after the proc joins binder_procs.
 *  - rekernel_binder_reply_hook() / rekernel_binder_trans_hook():
 *    binder_transaction() in drivers/android/binder.c, once
 *    target_proc is resolved and refcounted, while
 *    tr->data.ptr.buffer still points at the sender's parcel.
 *  - rekernel_signal_hook(): __send_signal() in
 *    kernel/signal.c, after prepare_signal() accepts the
 *    signal, sighand lock held.
 *
 * All handlers are atomic-safe (flag reads, RCU task lookup,
 * GFP_ATOMIC generic-netlink multicast) and emit nothing until
 * the Re:Kernel generic-netlink family is registered. With
 * CONFIG_REKERNEL off every call site compiles to a no-op.
 */

#include <linux/types.h>

struct binder_alloc;
struct binder_proc;
struct binder_thread;
struct binder_transaction_data;
struct hlist_head;
struct mutex;
struct task_struct;

#ifdef CONFIG_REKERNEL
void rekernel_binder_alloc_hook(size_t size, struct binder_alloc *alloc,
				int is_async);
void rekernel_binder_preset_hook(struct hlist_head *hhead,
				 struct mutex *lock);
void rekernel_binder_reply_hook(struct binder_proc *target_proc,
				struct binder_proc *proc,
				struct binder_thread *thread,
				struct binder_transaction_data *tr);
void rekernel_binder_trans_hook(struct binder_proc *target_proc,
				struct binder_proc *proc,
				struct binder_thread *thread,
				struct binder_transaction_data *tr);
void rekernel_signal_hook(int sig, struct task_struct *killer,
			  struct task_struct *dst);
#else
static inline void rekernel_binder_alloc_hook(size_t size,
					      struct binder_alloc *alloc,
					      int is_async) {}
static inline void rekernel_binder_preset_hook(struct hlist_head *hhead,
					       struct mutex *lock) {}
static inline void rekernel_binder_reply_hook(struct binder_proc *target_proc,
					      struct binder_proc *proc,
					      struct binder_thread *thread,
					      struct binder_transaction_data *tr) {}
static inline void rekernel_binder_trans_hook(struct binder_proc *target_proc,
					      struct binder_proc *proc,
					      struct binder_thread *thread,
					      struct binder_transaction_data *tr) {}
static inline void rekernel_signal_hook(int sig,
					struct task_struct *killer,
					struct task_struct *dst) {}
#endif /* CONFIG_REKERNEL */

#endif /* _LINUX_REKERNEL_HOOKS_H */
