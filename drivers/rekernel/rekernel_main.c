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
 * File name: rekernel_main.c
 * Description: Re:Kernel module init/exit. Brings up the netlink transport, then
 *              registers the binder / signal / netfilter / async cleanup hooks (and
 *              tears them down in reverse on exit).
 * Author: nep_timeline@outlook.com
 * Last Modification:  2026/06/28
 */
#include "rekernel_internal.h"

/* Phoenix 4.14: built-in, so module_init() is a device_initcall
 * (after binder's device_initcall by link order) and module_exit()
 * is never called. The binder/signal hooks are direct calls wired
 * in binder.c / binder_alloc.c / signal.c (see rekernel_hooks.h);
 * register_binder()/register_signal() are therefore no-ops that
 * keep upstream's init ordering and error paths intact. Events
 * stay gated on rekernel_netlink_ready(), so a failed init leaves
 * the hooks inert. */

static int __init start_rekernel(void)
{
	pr_info("Thank you for choosing Re:Kernel!\n");
#ifdef DEBUG
	pr_info("Debug mode is enabled!\n");
#endif

	if (rekernel_netlink_start() != LINE_SUCCESS)
		return LINE_ERROR;

	pr_info("Re-Kernel start hooking!\n");

	if (register_binder() != LINE_SUCCESS) {
		pr_err("%s: Failed to hook binder!\n", __func__);
		goto stop_netlink;
	}

	if (register_signal() != LINE_SUCCESS) {
		pr_err("%s: Failed to hook signal!\n", __func__);
		goto unregister_binder_hook;
	}

	if (register_netfilter() != LINE_SUCCESS) {
		pr_err("%s: Failed to hook netfilter!\n", __func__);
		goto unregister_signal_hook;
	}

#ifdef CLEAN_UP_ASYNC_BINDER
	if (register_binder_cleanup() != LINE_SUCCESS) {
		pr_err("%s: Failed to hook binder async cleanup!\n", __func__);
		goto unregister_netfilter_hook;
	}
#endif

	pr_info("Re-Kernel hooked!\n");
	return LINE_SUCCESS;

#ifdef CLEAN_UP_ASYNC_BINDER
unregister_netfilter_hook:
#endif
	unregister_netfilter();
unregister_signal_hook:
	unregister_signal();
unregister_binder_hook:
	unregister_binder();
stop_netlink:
	rekernel_netlink_stop();
	return LINE_ERROR;
}

static void __exit exit_rekernel(void)
{
	pr_info("Re-Kernel closing...\n");
#ifdef CLEAN_UP_ASYNC_BINDER
	unregister_binder_cleanup();
#endif
	unregister_netfilter();
	unregister_signal();
	unregister_binder();
	rekernel_netlink_stop();
}

module_init(start_rekernel);
module_exit(exit_rekernel);

MODULE_LICENSE("GPL");
