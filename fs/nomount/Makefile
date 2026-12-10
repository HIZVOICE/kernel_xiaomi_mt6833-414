# Makefile for NoMount
# Phoenix Stage 11: ZQZCC/NoMount my @
# 255d004eed8fe32fcd74d99be45a05ea663cf238 (v2.3.1), upstream
# kernel/src/Makefile with one Phoenix adaptation: the upstream
# per-file O3 flag is dropped (house rule: no O3 on camellia —
# the 6.6 Stage 2 O3 build hung the phone on the logo; nomount.o
# builds at the kernel default -O2 like everything else). The
# commit-count probe stays inert in-tree (the kernel repo remote
# does not match 'nomount'), so NOMOUNT_VERSION is the base "23".
# The xattr __get probe is live on phoenix: include/linux/xattr.h
# carries the __get handler member, so NM_HAS_XATTR__GET is set.

ifeq ($(filter /%,$(src)),)
NM_REAL_PATH := $(realpath $(srctree)/$(src))
else
NM_REAL_PATH := $(realpath $(src))
endif

NOMOUNT_COMMITS := $(shell \
    git -C '$(NM_REAL_PATH)' remote get-url origin 2>/dev/null | grep -qi 'nomount' && \
    git -C '$(NM_REAL_PATH)' rev-list --count HEAD 2>/dev/null)

ifneq ($(NOMOUNT_COMMITS),)
ccflags-y += -DNOMOUNT_COMMIT_COUNT=\"$(NOMOUNT_COMMITS)\"
endif

obj-$(CONFIG_NOMOUNT) += nomount.o
ccflags-y += -std=gnu11 -Wno-declaration-after-statement -fno-stack-protector # Phoenix 4.14: upstream O3 flag dropped (no O3 on camellia)

ifeq ($(shell grep -qE '\(\*[[:space:]]*__get\)' $(srctree)/include/linux/xattr.h 2>/dev/null && echo 1 || echo 0),1)
ccflags-y += -DNM_HAS_XATTR__GET
endif
