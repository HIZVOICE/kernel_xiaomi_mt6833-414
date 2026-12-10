#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
#
# resolve_btfids.py -- resolve .BTF_ids slots in a linked vmlinux.
#
# Why this exists (phoenix Stage 13, 2026-12-10): the phoenix
# 4.14 + BPF-5.10-backport tree carries the BTF runtime
# (kernel/bpf/btf.c, sysfs_btf.c, DEBUG_INFO_BTF Kconfig, the
# .BTF/.BTF_ids linker-script sections and the gen_btf() helper
# in scripts/link-vmlinux.sh) but the upstream host tool
# tools/bpf/resolve_btfids was never brought over, and this
# tree's tools/lib/bpf predates the libbpf BTF APIs the
# upstream tool needs. scripts/link-vmlinux.sh runs
# ${RESOLVE_BTFIDS} vmlinux whenever CONFIG_DEBUG_INFO_BTF=y,
# so without a resolver the BTF build cannot finish -- and the
# IDs matter at runtime: kernel/bpf/btf.c resolves
# bpf_ctx_convert_btf_id[0] through btf_type_by_id() in
# btf_parse_vmlinux(), and BTF_SET lists (e.g. bpf_lsm_hooks)
# are binary-searched by btf_id_set_contains(), so sets must
# be sorted and counted, not just filled.
#
# This is a stdlib-only reimplementation of the upstream
# resolve_btfids semantics for this tree's BTF format
# (include/uapi/linux/btf.h: kinds up to BTF_KIND_DATASEC):
#   * parse the .BTF section (header, type section, string
#     section) into a (kind, name) -> type-id map;
#   * for every __BTF_ID__<kind>__<name>__<seq> symbol, write
#     the looked-up u32 type id into its .BTF_ids slot;
#   * for every __BTF_ID__set__<name> symbol, sort its ids
#     ascending and write the entry count (BTF_SET layout:
#     u32 cnt followed by cnt u32 ids; the set symbol's size
#     covers cnt + ids, see include/linux/btf_ids.h).
# Any unresolved name is a hard error (exit 1), matching the
# upstream tool: a silently-zero ID would break BPF ctx
# conversion / LSM attach checks at runtime.
#
# Usage:
#   resolve_btfids.py <vmlinux>          resolve in place
#   resolve_btfids.py --check <vmlinux>  verify only (no write):
#                                        every slot holds the
#                                        correct non-zero id and
#                                        every set is sorted with
#                                        a correct count
#
# The top Makefile points RESOLVE_BTFIDS at
# "python3 $(srctree)/tools/bpf/resolve_btfids/resolve_btfids.py".

import re
import struct
import sys

BTF_MAGIC = 0xEB9F

# BTF kinds (include/uapi/linux/btf.h in this tree; DECL_TAG /
# TYPE_TAG / ENUM64 handled defensively even though this
# tree's BTF_KIND_MAX is DATASEC).
KIND_INT = 1
KIND_ARRAY = 3
KIND_STRUCT = 4
KIND_UNION = 5
KIND_ENUM = 6
KIND_FWD = 7
KIND_TYPEDEF = 8
KIND_FUNC = 12
KIND_FUNC_PROTO = 13
KIND_VAR = 14
KIND_DATASEC = 15
KIND_DECL_TAG = 17
KIND_ENUM64 = 19

KIND_BY_PREFIX = {
    "struct": KIND_STRUCT,
    "union": KIND_UNION,
    "enum": KIND_ENUM,
    "typedef": KIND_TYPEDEF,
    "func": KIND_FUNC,
    "var": KIND_VAR,
}

ID_SYMBOL_RE = re.compile(
    r"^__BTF_ID__(struct|union|enum|typedef|func|var)__(.+)$")
SET_SYMBOL_RE = re.compile(r"^__BTF_ID__set__(.+)$")


def fail(msg):
    print("resolve_btfids: ERROR: %s" % msg, file=sys.stderr)
    sys.exit(1)


class Elf(object):
    """Minimal ELF64 little-endian reader (vmlinux is ELF64 LE)."""

    def __init__(self, data):
        self.data = bytearray(data)
        if len(data) < 64 or data[:4] != b"\x7fELF":
            fail("not an ELF file")
        if data[4] != 2:
            fail("not an ELF64 file (EI_CLASS=%d)" % data[4])
        if data[5] != 1:
            fail("not a little-endian ELF file (EI_DATA=%d)" % data[5])
        (self.shoff,) = struct.unpack_from("<Q", data, 0x28)
        (self.shentsize,) = struct.unpack_from("<H", data, 0x3A)
        (self.shnum,) = struct.unpack_from("<H", data, 0x3C)
        (self.shstrndx,) = struct.unpack_from("<H", data, 0x3E)
        if self.shentsize != 64:
            fail("unexpected section header size %d" % self.shentsize)
        self.sections = []
        for i in range(self.shnum):
            off = self.shoff + i * 64
            (name, shtype, flags, addr, offset, size, link, info,
             align, entsize) = struct.unpack_from("<IIQQQQIIQQ", data, off)
            self.sections.append({
                "index": i, "name_off": name, "type": shtype,
                "flags": flags, "addr": addr, "offset": offset,
                "size": size, "link": link, "info": info,
                "align": align, "entsize": entsize, "name": "",
            })
        if self.shstrndx >= self.shnum:
            fail("bad e_shstrndx %d" % self.shstrndx)
        shstr = self.sections[self.shstrndx]
        for sec in self.sections:
            sec["name"] = self._str_at(shstr["offset"] + sec["name_off"])
        self.by_name = {}
        for sec in self.sections:
            if sec["name"]:
                self.by_name.setdefault(sec["name"], sec)

    def _str_at(self, off):
        end = self.data.find(b"\x00", off)
        if end < 0:
            fail("unterminated string at offset %d" % off)
        return bytes(self.data[off:end]).decode("utf-8", "replace")

    def section_bytes(self, sec):
        return bytes(self.data[sec["offset"]:sec["offset"] + sec["size"]])

    def symbols(self):
        symtab = self.by_name.get(".symtab")
        if symtab is None:
            fail("no .symtab section (stripped vmlinux?)")
        strtab = self.sections[symtab["link"]]
        entsize = symtab["entsize"] or 24
        if entsize != 24:
            fail("unexpected symtab entry size %d" % entsize)
        out = []
        for i in range(symtab["size"] // entsize):
            off = symtab["offset"] + i * entsize
            (name_off, info, other, shndx, value,
             size) = struct.unpack_from("<IBBHQQ", self.data, off)
            if name_off == 0:
                continue
            out.append({
                "name": self._str_at(strtab["offset"] + name_off),
                "shndx": shndx, "value": value, "size": size,
            })
        return out

    def file_offset(self, sym):
        if sym["shndx"] >= self.shnum:
            fail("symbol %s has bad section index %d"
                 % (sym["name"], sym["shndx"]))
        sec = self.sections[sym["shndx"]]
        delta = sym["value"] - sec["addr"]
        if delta < 0 or delta + 4 > sec["size"]:
            fail("symbol %s does not point inside section %s"
                 % (sym["name"], sec["name"]))
        return sec["offset"] + delta

    def read_u32(self, off):
        return struct.unpack_from("<I", self.data, off)[0]

    def write_u32(self, off, val):
        struct.pack_into("<I", self.data, off, val)


def parse_btf(blob):
    """Return ((kind, name) -> id map, type count)."""
    if len(blob) < 24:
        fail(".BTF section too small (%d bytes)" % len(blob))
    magic, version, flags, hdr_len, type_off, type_len, str_off, \
        str_len = struct.unpack_from("<HBBIIIII", blob, 0)
    if magic != BTF_MAGIC:
        fail("bad BTF magic 0x%04x" % magic)
    types_start = hdr_len + type_off
    types_end = types_start + type_len
    strs_start = hdr_len + str_off
    if types_end > len(blob) or strs_start + str_len > len(blob):
        fail("BTF sections out of bounds")

    def btf_str(off):
        if off >= str_len:
            fail("BTF string offset %d out of range" % off)
        end = blob.find(b"\x00", strs_start + off)
        if end < 0 or end >= strs_start + str_len:
            fail("unterminated BTF string at offset %d" % off)
        return blob[strs_start + off:end].decode("utf-8", "replace")

    id_map = {}
    type_id = 0
    max_kind = 0
    pos = types_start
    while pos < types_end:
        if pos + 12 > types_end:
            fail("truncated BTF type at offset %d" % pos)
        name_off, info, size_type = struct.unpack_from("<III", blob, pos)
        pos += 12
        kind = (info >> 24) & 0x1F
        vlen = info & 0xFFFF
        type_id += 1
        if kind > max_kind:
            max_kind = kind
        if kind == KIND_INT:
            pos += 4
        elif kind == KIND_ARRAY:
            pos += 12
        elif kind in (KIND_STRUCT, KIND_UNION):
            pos += vlen * 12
        elif kind == KIND_ENUM:
            pos += vlen * 8
        elif kind == KIND_FUNC_PROTO:
            pos += vlen * 8
        elif kind == KIND_VAR:
            pos += 4
        elif kind == KIND_DATASEC:
            pos += vlen * 12
        elif kind == KIND_DECL_TAG:
            pos += 4
        elif kind == KIND_ENUM64:
            pos += vlen * 12
        elif kind in (2, KIND_FWD, KIND_TYPEDEF, 9, 10, 11,
                      KIND_FUNC, 16, 18):
            pass
        else:
            fail("unknown BTF kind %d at type id %d" % (kind, type_id))
        if pos > types_end:
            fail("BTF type id %d overruns the type section" % type_id)
        if name_off:
            name = btf_str(name_off)
            if name:
                id_map.setdefault((kind, name), type_id)
                if kind == KIND_FWD:
                    # libbpf's btf__find_by_name_kind matches a
                    # struct/union lookup against a forward
                    # declaration of the same flavour (kind_flag
                    # 0 = struct, 1 = union); mirror that so a
                    # BTF_ID(struct, X) resolves even when pahole
                    # only emitted the FWD form.
                    fwd_kind = KIND_UNION if (info >> 31) & 1 \
                        else KIND_STRUCT
                    id_map.setdefault((fwd_kind, name), type_id)
    if pos != types_end:
        fail("BTF type section walk ended at %d, expected %d"
             % (pos, types_end))
    # This tree's BTF parser caps kinds at BTF_KIND_DATASEC
    # (include/uapi/linux/btf.h BTF_KIND_MAX); a newer pahole
    # emitting e.g. BTF_KIND_FLOAT would make the kernel
    # reject the whole BTF blob at runtime, so fail the build
    # here instead of shipping a silently BTF-less kernel.
    if max_kind > KIND_DATASEC:
        fail("BTF kind %d exceeds BTF_KIND_MAX (DATASEC=%d) of "
             "this tree; pahole too new?" % (max_kind, KIND_DATASEC))
    return id_map, type_id


def split_id_symbol(name):
    """__BTF_ID__<kind>__<name>__<seq> -> (kind, name) or None."""
    m = ID_SYMBOL_RE.match(name)
    if not m:
        return None
    kind = KIND_BY_PREFIX[m.group(1)]
    rest = m.group(2)
    # Strip the trailing __<counter> added by __ID().
    head, sep, tail = rest.rpartition("__")
    if sep and tail.isdigit() and head:
        rest = head
    return kind, rest


def main(argv):
    check_only = False
    args = []
    for a in argv[1:]:
        if a == "--check":
            check_only = True
        else:
            args.append(a)
    if len(args) != 1:
        print("usage: resolve_btfids.py [--check] <vmlinux>",
              file=sys.stderr)
        return 2
    path = args[0]
    with open(path, "rb") as f:
        elf = Elf(f.read())

    btf_sec = elf.by_name.get(".BTF")
    if btf_sec is None or btf_sec["size"] == 0:
        fail("no .BTF section in %s (DEBUG_INFO_BTF build?)" % path)
    ids_sec = elf.by_name.get(".BTF_ids")
    if ids_sec is None or ids_sec["size"] == 0:
        fail("no .BTF_ids section in %s" % path)

    id_map, type_count = parse_btf(elf.section_bytes(btf_sec))
    print("resolve_btfids: .BTF %d bytes, %d types"
          % (btf_sec["size"], type_count))

    id_syms = []
    set_syms = []
    for sym in elf.symbols():
        parsed = split_id_symbol(sym["name"])
        if parsed is not None:
            id_syms.append((sym, parsed[0], parsed[1]))
        elif SET_SYMBOL_RE.match(sym["name"]):
            set_syms.append(sym)
    if not id_syms:
        fail("no __BTF_ID__ symbols found (nothing to resolve)")

    # BTF_SET ranges (file offset of the cnt slot, entry count).
    # After a set is sorted its member symbols no longer hold
    # "their" id individually -- the set is searched as a
    # whole -- so --check verifies set members as a multiset.
    set_ranges = []
    for sym in set_syms:
        if sym["size"] < 4 or sym["size"] % 4 != 0:
            fail("set symbol %s has bad size %d"
                 % (sym["name"], sym["size"]))
        set_ranges.append((elf.file_offset(sym), sym["size"] // 4 - 1,
                           sym["name"]))

    def set_of(off):
        for soff, cnt, sname in set_ranges:
            if soff + 4 <= off < soff + 4 + 4 * cnt:
                return soff, cnt, sname
        return None

    # Resolve every ID slot. Collect every unresolved name
    # before failing so one build log lists all of them (the
    # usual cause is a BTF_ID naming a function that is only a
    # static-inline stub in this config, which pahole does not
    # encode -- e.g. should_fail_alloc_page without
    # CONFIG_FAIL_PAGE_ALLOC).
    set_expected = {}
    missing = []
    for sym, kind, name in id_syms:
        want = id_map.get((kind, name))
        if want is None:
            missing.append("%s (kind %d, name %r)"
                           % (sym["name"], kind, name))
            continue
        off = elf.file_offset(sym)
        owner = set_of(off)
        if check_only:
            if owner is not None:
                set_expected.setdefault(owner[2], []).append(want)
            elif elf.read_u32(off) != want:
                fail("symbol %s holds id %d, expected %d (%r)"
                     % (sym["name"], elf.read_u32(off), want, name))
        else:
            elf.write_u32(off, want)
    if missing:
        fail("BTF types not found for %d symbol(s): %s"
             % (len(missing), "; ".join(missing)))
    print("resolve_btfids: %s %d BTF ids"
          % ("verified" if check_only else "resolved", len(id_syms)))

    # BTF_SET lists: sort ids ascending, write the count.
    for sym in set_syms:
        if sym["size"] < 4 or sym["size"] % 4 != 0:
            fail("set symbol %s has bad size %d"
                 % (sym["name"], sym["size"]))
        cnt = sym["size"] // 4 - 1
        off = elf.file_offset(sym)
        ids = [elf.read_u32(off + 4 + 4 * i) for i in range(cnt)]
        if check_only:
            if elf.read_u32(off) != cnt:
                fail("set %s count is %d, expected %d"
                     % (sym["name"], elf.read_u32(off), cnt))
            # Zero entries are legitimate BTF_ID_UNUSED slots
            # (e.g. btf_sleepable_lsm_hooks with BPF_LSM off);
            # they sort first and never match a real btf_id.
            if ids != sorted(ids):
                fail("set %s is not sorted: %s"
                     % (sym["name"], ids[:8]))
            want_ids = sorted(set_expected.get(sym["name"], []))
            nonzero = [i for i in ids if i != 0]
            if want_ids and nonzero != want_ids:
                fail("set %s holds %s, expected %s"
                     % (sym["name"], nonzero[:8], want_ids[:8]))
        else:
            ids.sort()
            elf.write_u32(off, cnt)
            for i, val in enumerate(ids):
                elf.write_u32(off + 4 + 4 * i, val)
        print("resolve_btfids: %s set %s (%d ids)"
              % ("verified" if check_only else "sorted",
                 sym["name"], cnt))

    if not check_only:
        with open(path, "wb") as f:
            f.write(elf.data)
    print("resolve_btfids: OK (%s)" % path)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
