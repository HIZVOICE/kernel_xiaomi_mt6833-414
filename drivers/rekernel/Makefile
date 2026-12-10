# Phoenix Stage 9: Re-Kernel built-in. Upstream's LKM Makefile
# used obj-m; phoenix AK3 is image-only, so build =y. The
# composite object list is upstream's.
obj-$(CONFIG_REKERNEL) += rekernel.o
rekernel-y := rekernel_main.o rekernel_netlink.o rekernel_binder.o rekernel_signal.o rekernel_netfilter.o
