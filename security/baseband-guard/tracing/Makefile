# Phoenix Stage 12: vc-teahouse/Baseband-guard @ 028ff7fd509e2104596da7cc1ef8e6ce2a0c9082
# (https://github.com/vc-teahouse/Baseband-guard) — the exact
# source the 6.6 Voice Stage 8 build integrated. Phoenix
# adaptations are marked "Phoenix Stage 12" below.
ccflags-y += -I$(srctree)/security/selinux -I$(srctree)/security/selinux/include
ccflags-y += -I$(objtree)/security/selinux -include $(srctree)/include/uapi/asm-generic/errno.h

obj-y += selinux.o