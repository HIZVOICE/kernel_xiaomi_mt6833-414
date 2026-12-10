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
 * File name: rekernel_signal.c
 * Description: Re:Kernel signal hook. Emits an event when a fatal signal is
 *              delivered to a frozen task.
 *
 * Phoenix 4.14: upstream registers this on the GKI vendor hook
 * android_vh_do_send_sig_info (trace/hooks/signal.h), which does
 * not exist on this 4.14 tree. Stage 9 instead calls
 * rekernel_signal_hook() directly from __send_signal() in
 * kernel/signal.c (after prepare_signal() accepts the signal and
 * the legacy-queue short-circuit, sighand lock held — the same
 * delivery point the vendor hook observes). The handler body is
 * upstream's, unchanged; it is atomic-safe (flag reads +
 * GFP_ATOMIC genl multicast).
 */
#include <linux/signal.h>
#include "rekernel_internal.h"

void rekernel_signal_hook(int sig, struct task_struct *killer, struct task_struct *dst)
{
	if (!dst || !killer)
		return;

	if (line_is_frozen(dst) &&
			(sig == SIGKILL
			|| sig == SIGTERM
			|| sig == SIGABRT
			|| sig == SIGQUIT)) {
#ifdef DEBUG
		pr_info("[Re-Kernel] Process Signal! signal=%d\n", sig);
#endif
		if (rekernel_netlink_ready()) {
			char binder_kmsg[PACKET_SIZE];
			int len = scnprintf(binder_kmsg, sizeof(binder_kmsg), "type=Signal,signal=%d,killer_pid=%d,killer=%d,dst_pid=%d,dst=%d;", sig, task_tgid_nr(killer), task_uid(killer).val, task_tgid_nr(dst), task_uid(dst).val);
			sendMessage(binder_kmsg, len);
		}
	}
}

int register_signal(void)
{
	/* Phoenix 4.14: hook is a direct call from kernel/signal.c. */
	return LINE_SUCCESS;
}

void unregister_signal(void)
{
	/* Phoenix 4.14: built-in; nothing to unregister. */
}
