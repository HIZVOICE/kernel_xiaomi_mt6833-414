/* Phoenix Stage 12: vc-teahouse/Baseband-guard @ 028ff7fd509e2104596da7cc1ef8e6ce2a0c9082
 * (https://github.com/vc-teahouse/Baseband-guard) — the exact
 * source the 6.6 Voice Stage 8 build integrated (CONFIG_BBG=y,
 * baseband_guard after selinux in the LSM chain,
 * BBG_BLOCK_BOOT/BBG_BLOCK_RECOVERY off). Copied in-tree under
 * security/baseband-guard/; phoenix adaptations are marked
 * "Phoenix Stage 12" at each site.
 */
bool is_allowed_partition_dev_resolve(dev_t dev);