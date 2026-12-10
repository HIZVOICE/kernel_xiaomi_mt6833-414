# Voice-A v5 — Phoenix 4.14 kernel for camellia (SukiSU variant)

**Voice-A v5** is the SukiSU-based variant of the Phoenix 4.14 kernel
line for the **Redmi Note 10 5G (camellia, MediaTek MT6833)**,
maintained by HIZVOICE. It is the same kernel as **Voice-A v4**
(Phoenix Stage 17, the FinaSU variant) with the root driver swapped —
the v4/v5 pairing mirrors the old Voice-A v2 (FinaSU) / v3 (SukiSU)
pairing. Pick the variant by which root manager you run; every other
feature (Stages 5–16) is identical.

- Kernel release string: `4.14.357-openela-rc1-VoiceA-v5`
  (`uname -r` shows this for normal processes; see the BPF gate below)
- Root: **SukiSU-Ultra 41150** (`645ef986`, v4.3.0-r2) + **SUSFS
  v2.3.0**; manager: **SukiSU Nova v3.0.0** (`com.sukisu.nova`)
- Status of this branch head (Phoenix Stage 18): **DEBUG build — not
  phone-tested yet.** Driver-swap variant on top of Stage 17; the
  inherited Stage 16 CPU overclock is an **EXPERIMENT** with no phone
  pass (see below). Do not treat this as a release until the phone
  test on the release page passes.
- The FinaSU variant remains available as **Voice-A v4** (Stage 17,
  pre-release `phoenix-debug-20261210-cb37f79-s17branding`) and is this
  build's fallback.

> House rules for this project: nothing counts as working until it runs
> on the phone; one change at a time; no logs means no fix. Every build
> is hosted as a GitHub debug pre-release (zip + SHA-256 + full changelog
> + phone-test checklist + CI run link) and listed under
> [Debug builds](https://hizvoice.github.io/#debug) until it earns a
> promotion on the phone.

## Base and the Android 17 BPF recipe

This tree is the **phoenix** 4.14 line: the aLpHa-Git-69 flyme tree
(itself on the Artslon 4.14.357 OpenELA base) carrying Tim Zimmermann's
**BPF-5.10 backport** — the eBPF feature level Android 17's BPF loader
expects from a 5.10 kernel, backported onto 4.14.357-openela-rc1.

Android's BPF daemons check the kernel release string. The phoenix
recipe keeps that gate green on 4.14:

- eBPF defconfig set (`BPF`, `BPF_SYSCALL`, `CGROUP_BPF`, `BPF_JIT`,
  `BPF_EVENTS`, `NET_CLS_BPF`, `NET_ACT_BPF`, `LWTUNNEL_BPF`,
  `NETFILTER_XT_MATCH_BPF`, diag + `SOCK_CGROUP_DATA`, …) built in.
- `kernel/sys.c` `newuname`: root processes named `bpfloader`,
  `netbpfload` or `netd` are told the release is **`5.10.239`**. The
  SUSFS uname spoof applies to everything else — the BPF daemons
  (`bpfloader`/`netbpfload`/`netd`/`uprobestats`) are explicitly exempt,
  so a SUSFS uname rule can never break the Android 17 BPF gate.
- **BTF** (`CONFIG_DEBUG_INFO_BTF`, Stage 13) is generated at link time
  with pahole v1.22, so `/sys/kernel/btf/vmlinux` exists for CO-RE eBPF
  and BPF tooling.

The Voice-A v5 branding (`CONFIG_LOCALVERSION="-VoiceA-v5"`) changes only
the real release string. It does not affect the 5.10.239 spoof above:
the spoof replaces the release for the BPF daemons at `uname` time,
whatever the built-in string says.

## Features (Phoenix Stages 1–18) and honest test status

Phone-proven means it passed on Hizvoice's Redmi Note 10 5G (CherishOS
5.3, Android 14). Everything else is CI-gated debug work awaiting its
phone test — this README does not claim otherwise.

| Stage | Feature | Test status |
|---|---|---|
| 0 | Phoenix BPF-5.10 base + eBPF defconfig + 5.10.239 gate; FTS8722 + NT36672C panels | base of the phone-proven chain |
| 1 | SUSFS v2.3.0 (kernel patch, BPF-exempt uname precedence) | **phone-proven** (with Stage 2 r4) |
| 2 (r4) | FinaSU 33174 root: tracepoint backend + r4 inline `setresuid` single call site, deterministic crowning | **phone-proven** on the FinaSU line (v4); v5 replaces this driver (Stage 18) |
| 3 | SukiSU-Ultra 41150 root variant on the Stage 1+2+5 base (dispatcher `setresuid` single path, Nova manager) | debug history (SukiSU Stages 6–11 zips also published); superseded as chain base by Stage 11 v1, re-applied as Stage 18 |
| 5 | RAM pack (zram lz4 + ZSTD, VM tuning, BFQ), Gaming pack (schedutil 500 µs ramp, GED/FPSGO, thermal +3 °C inside hard caps), fast-charge (driver-enforced 2.5 A, ≤45 °C JEITA cap) | **phone-proven** (full Stage 5 stack incl. fast charge) |
| 6 | NET pack: BBR default, fq_codel default qdisc, full IPSet, nftables (+ `nft_socket.c` backport-API port) | debug, not phone-tested |
| 7 | KSM (compiled in, runtime-off) + power-efficient workqueue default + `CONFIG_JUMP_LABEL=y` | debug, not phone-tested |
| 8 | ramoops: 1 MB pstore buffer at `0x60000000`; zip now delivers the built `mt6833.dtb` as `dtb.img` | debug, not phone-tested |
| 9 | Re-Kernel v11.7 built in (binder/signal/network freeze events over generic netlink) | debug, not phone-tested |
| 10 | Governors: Reflex v0.4.0 default, Vorpal v2.2 selectable, schedutil kept; KProfiles 6.0.0 (`kp_mode`) | debug, not phone-tested |
| 11 v1/v2 | FinaSU restore on the Stage 10 set, then NoMount v2.3.1 built in (mount-free VFS redirection; needs the NoMount metamodule userspace-side) | debug, not phone-tested (v2 = FinaSU-line one-flash test target; NoMount itself is driver-agnostic and carried into v5) |
| 12 | BBG Baseband Guard LSM (after SELinux; denies protected-partition writes from root domains; boot/recovery stay writable) | debug, not phone-tested |
| 13 | BTF: `DEBUG_INFO_BTF` with completed link plumbing + in-tree `resolve_btfids` | debug, not phone-tested |
| 14 | CAKE qdisc backport (opt-in via `tc … cake`; fq_codel stays default) | debug, not phone-tested |
| 15 | Droidspaces container config set (namespaces, cgroups, NAT networking). **SYSVIPC held** — see below | debug, not phone-tested |
| 16 | **CPU OC EXPERIMENT**: A76 2.203→2.5 GHz, A55 2.0→2.3 GHz at **stock voltage** (FY segment only) | **experiment — no OC phone pass exists on any camellia line** |
| 17 | Branding: Voice-A v4 (`-VoiceA-v4` LOCALVERSION, branded zip) — the FinaSU variant. No functional change | debug, not phone-tested |
| 18 | **Voice-A v5 SukiSU variant**: Stage 3 driver swap re-applied on the Stage 17 head — SukiSU-Ultra 41150 + Nova manager, r4 inline `setresuid` removed (SukiSU dispatcher is the single path), `-VoiceA-v5` branding. Stages 5–16 features unchanged | debug, not phone-tested |

Both variants are live debug builds: **v4 = FinaSU 33174** (manager
`me.yuki.fina`), **v5 = SukiSU-Ultra 41150** (manager `com.sukisu.nova`).
They share the Stage 1 SUSFS patch, the BPF-5.10 recipe and every
Stage 5–16 feature; only the root driver, its `setresuid` hook design
and the manager differ. The Stage 3 / SukiSU-based Stages 6–11 zips
remain published as debug history.

### Stage 16 OC — read before flashing

The Stage 16 tops (A76 2.5 GHz @ 1.0500 V, A55 2.3 GHz @ 1.0000 V) run
at stock max voltage with all thermal hard caps unchanged (117 °C
sysrst, 85 °C skin target). Near the top of these tables the silicon
gains roughly 100 MHz per 25–31 mV, so 2.5 GHz would normally want
~1.13 V — it deliberately gets 1.0500 V. A crash/reboot under sustained
load is the expected failure mode (the voltage wall), not a brick:
recovery/fastboot survive and the fallback restores stock clocks. The
pre-agreed response is to step clocks down (A76 2.5→2.4→2.3, A55
2.3→2.2→2.1), never voltage up. GPU clocks are stock. The OC applies
to FY-segment chips only; B20G/B24G units keep stock tops.

### Stage 15 SYSVIPC hold

`CONFIG_SYSVIPC` stays off by design: on this tree `sysvsem`/`sysvshm`
sit under `#ifdef CONFIG_SYSVIPC` mid-`task_struct` with no kABI
reserve padding, so enabling it would shift `task_struct` offsets (and
MODVERSIONS CRCs) against the stock-header layout prebuilt ROM vendor
modules expect. IPC namespaces work via POSIX_MQUEUE instead; SysV
sem/shm/msg syscalls return ENOSYS inside containers. Enabling SYSVIPC
later needs its own layout-preserving stage, not a config flip.

## Building

Toolchain: **ZyC Clang 22.0.0git-20250928** (the Stage 0-proven recipe;
`build.sh` fetches it). BTF generation needs **pahole 1.16–1.23** on
`PATH` (CI builds v1.22 from source; pahole ≥1.24 may emit
`BTF_KIND_FLOAT`, which this tree's BTF parser rejects).

```sh
# SukiSU-Ultra driver (pinned) + phoenix 4.14 compat + SUSFS wiring,
# as CI does (upstream renamed to SukiSU-Nova; the pin still resolves
# there and the v4.3.0-r2 tag is re-created locally):
git clone https://github.com/SukiSU-Nova/SukiSU-Nova.git KernelSU
git -C KernelSU checkout 645ef9860b9b7f900bb5d1b27e224f2c311d39c0
git -C KernelSU tag v4.3.0-r2 645ef9860b9b7f900bb5d1b27e224f2c311d39c0
git -C KernelSU apply "$PWD/sukisu-compat-4.14-phoenix.patch"
git -C KernelSU apply "$PWD/susfs-sukisu-main.patch"
ln -sfn ../KernelSU/kernel drivers/kernelsu

export PATH="$HOME/toolchains/ZyC-clang-22.0.0/bin:$PATH"
export CC=clang LD=ld.lld
make O=out ARCH=arm64 camellia_defconfig
make O=out ARCH=arm64 headers_install   # SukiSU preinit needs UAPI headers
make -j"$(nproc)" O=out ARCH=arm64 CC=clang LLVM=1 LLVM_IAS=1 \
  CROSS_COMPILE=aarch64-linux-gnu- CROSS_COMPILE_ARM32=arm-linux-gnueabi- \
  KCFLAGS="-Wno-error=default-const-init-var-unsafe" \
  KSU_EXPECTED_SIZE=0x35c \
  KSU_EXPECTED_HASH=947ae944f3de4ed4c21a7e4f7953ecf351bfa2b36239da37a34111ad29993eef \
  KSU_PACKAGE_NAME=com.sukisu.nova \
  Image.gz dtbs mediatek/mt6833.dtb
```

(The Voice-A v4 FinaSU recipe lives on the Stage 17 head / in
`phoenix-stage17.yml`: FinaSU `fbf8e003` + `finasu-compat-4.14.patch`.)

The supported build path is CI: `.github/workflows/phoenix-stage18.yml`
runs the full VERIFY gate set (pre-build source gates, fail-fast
resolved-`.config` gates, post-build object/System.map/image gates,
dtb.img delivery proof) before packaging. `build.sh` is the local
shortcut (it does not run the gates, and its zip omits `dtb.img` — use
the CI zip for flashing).

## Flashing and fallbacks

Builds ship as AnyKernel3 zips (`AnyKernel3-camellia-VoiceA-v5.zip`)
carrying `Image.gz` + `dtb.img` (the built `mt6833.dtb`; LK still
merges the stock dtbo overlay). Flash from recovery. **Back up the
current boot image first** and verify the zip SHA-256 against the
release page.

- Manager: install **SukiSU_Nova_v3.0.0_35000-arm64-v8a-release.apk**
  (SHA-256 `1202adb835a64d8b3df703da7884a2966f8728c131cffb29fb5f48d31d81ac85`).
  **Uninstall the FinaSU manager (`me.yuki.fina`) and any
  `com.sukisu.ultra` manager first** — they do not work with this
  kernel. The manager shows kernel 41150 against its own 35000
  numbering; that is cosmetic (same signing cert, UAPI 6).
- NoMount needs its metamodule: flash `NoMount-v2.3.1-release-785.zip`
  in the Nova manager and select NoMount as the mount engine.
- Fallback chain: Stage 18 (v5) → **Voice-A v4 zip**
  (`phoenix-debug-20261210-cb37f79-s17branding` — identical Stages
  5–16 feature set on the FinaSU driver, same `dtb.img` content, so
  kernel + dtb revert together and any failure difference isolates
  the driver swap; reinstall the FinaSU manager when falling back) →
  Stage 15 zip (stock clocks, isolates the OC) → phone-proven Stage 5
  fast-charge zip (`phoenix-debug-20261209-a9bb2801-s5charge`) +
  backed-up boot image (Stage 5's zip carries no `dtb.img`, so a full
  revert restores the boot backup).

Debug pre-releases live on this repo's
[Releases](https://github.com/HIZVOICE/kernel_xiaomi_mt6833-414/releases)
page and as cards under [Debug builds](https://hizvoice.github.io/#debug).
A debug build graduates only when the phone says so.

## Credits

- **aLpHa-Git-69** — phoenix 4.14 tree this line is built on
- **Tim Zimmermann** — BPF-5.10 backport (the Android 17 recipe)
- **Artslon** — Flyme 4.14 base (OpenELA 4.14.357)
- **LyraVoid / FinaSU** (Voice-A v4) + **SukiSU-Nova / SukiSU-Ultra**
  (Voice-A v5) + **SUSFS** — root + hiding stack (v2.3.0)
- **Sakion-Team / Re-Kernel** v11.7 — freeze events
- **ZQZCC / NoMount** v2.3.1 (metamodule: maxsteeel) — mount-free injection
- **vc-teahouse / Baseband-guard** — BBG LSM
- **CAKE** — upstream Linux v4.19 `sch_cake` backport
- Governors donor: manipvlator sm6150 tree (Reflex/Vorpal) +
  beakthoven **KProfiles** 6.0.0
- **Addster09 / AnyKernel3** — installer scaffold (pinned in CI)
- **ZyCromerZ / Clang 22** — toolchain

Kernel source is GPL-2.0 (see `COPYING`); the patches and stage work
above keep their upstream authorship. Maintained by **HIZVOICE** for
the Redmi Note 10 5G (camellia).
