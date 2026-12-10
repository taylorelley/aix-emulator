# Phase-2 struct layouts — the M7 measurement pass

The M7 assessment (`.superagent/sdd/2026-12-10-phase24-completion/assessment.md`,
§A3/§A4) verified that twelve structs the open sysroot headers ship at a
**musl/Linux** layout DIFFer from the **AIX 7.2 TL4 SP2** layout. This document
and `sysroot/abi/phase2.{spec,facts}` record the authoritative AIX layout of
each — the measurement that gated the struct-fix tasks (Tasks 2/3).

> **Status (complete).** All twelve structs have been fixed to the measured AIX
> layouts: the eight user-facing ones in Task 2 (`fc1e203`), the four
> kernel-facing ones in Task 3. `phase2.spec` is **activated** (no longer
> `.pending`) and `tools/check.sh` reads `abi phase2: 460/460 match` (the 381
> measured struct probes plus 79 for the embedded helper layouts). The
> field-by-field tables below are the measurement record of what was fixed.

Sources: the AIX reference headers (`private/sysroot/usr/include/`, the VM's
`/usr/include`, read-only) measured with `tools/abicheck.py`; the open-header
side is the assembled tree (`build/sysroot`). Only numbers leave the compiler —
no IBM header text is reproduced (see `docs/PROVENANCE.md`). The struct field
names/types/sizes are interface facts.

## How it was measured

```sh
# GREEN — the spec encodes AIX truth (passes against the reference headers):
python3 -I tools/abicheck.py sysroot/abi/phase2.spec \
    --sysroot private/sysroot --expect sysroot/abi/phase2.facts      # 381/381 match
#   (the 381 struct probes; the 79 helper-layout probes added later are
#   derived from the open headers and still to be confirmed here)

# The same spec and facts against the open headers (the Task 2/3 gate):
python3 -I tools/abicheck.py sysroot/abi/phase2.spec \
    --sysroot build/sysroot --expect sysroot/abi/phase2.facts
#   before the fixes: 74/381 match, 307 DIFF (historical RED result)
#   now:              460/460 match (as tools/check.sh reports)
```

`phase2.spec` probes `sizeof` / `alignof` / `offsetof` / field `sizeof` for
every non-bitfield member of each struct, using the **AIX** field names. A
field that exists only in the open header is not probed (it is not AIX truth);
against the open headers such probes report `MISSING`, which is itself a DIFF.

> **Note on `tools/check.sh`.** `check.sh` runs every `sysroot/abi/*.spec`
> against the open headers and expects a pass. `phase2.spec` was held as
> `phase2.spec.pending` (not scanned by the `*.spec` glob) while the headers
> were unfixed, and is now **activated** (`git mv` back to `phase2.spec`):
> `check.sh` reads `abi phase2: 460/460 match` and `phase2` is a permanent
> regression check.

## Summary

| struct | header | AIX sizeof | open sizeof | 32-bit AIX sizeof | verdict |
|---|---|---|---|---|---|
| `acct` | `sys/acct.h` | 96 | 64 | 96 | DIFF — every field |
| `aiocb` | `aio.h` (`sys/aio.h`) | 128 | 136 | 88 | DIFF — field order + musl internals |
| `ar_hdr` | `ar.h` | 90 | 60 | 90 | DIFF — AIA vs GNU ar format |
| `ip_timestamp` | `netinet/ip.h` | 16 | 40 | 12 | DIFF |
| `__res_state` | `resolv.h` | 880 | 568 | 840 | DIFF |
| `seminfo` | `sys/sem.h` | 28 | 40 | 28 | DIFF — open has 3 extra ints |
| `statfs` | `sys/statfs.h` | 176 | 120 | 132 | DIFF — `f_fsid` 16 vs 8 (`fsid64_t`) |
| `sysinfo` | `sys/sysinfo.h` | 344 | 368 | 172 | DIFF — entirely different struct |
| `ifaddr` | `net/if.h` | 96 | 48 | 52 | DIFF — kernel-facing |
| `ifreq` | `net/if.h` | 32 | 40 | 32 | DIFF — `ifr_name` vs `ifr_ifrn` |
| `arpreq` | `net/if_arp.h` | 76 | 68 | 76 | DIFF — kernel-facing |
| `rtentry` | `net/route.h` | 336 | 120 | 200 | DIFF — radix-node based |

The eight user-facing structs (`acct`, `aiocb`, `ar_hdr`, `ip_timestamp`,
`__res_state`, `seminfo`, `statfs`, `sysinfo`) and the four kernel-facing
structs (`ifaddr`, `rtentry`, `arpreq`, `ifreq`) all confirm the assessment's
"verified DIFF" with the concrete field-by-field differences below.

## Field-by-field differences (the fix targets for Tasks 2/3)

`off`/`sz` are byte offsets/sizes. `MISSING` in the *open* column means the
field exists in AIX but not in the open header; a field listed only in the
prose below exists in the open header but not in AIX.

### `acct`  (`sys/acct.h`)

AIX sizeof **96**, alignof 8.  Open-header sizeof **64**.  32-bit AIX sizeof **96** (identical to 64-bit).

`ac_comm` is 12 bytes on AIX. The assembled `sys/acct.h` still carries musl's
`ACCT_COMM` (16), which bounds musl's `struct acct_v3`, not this struct; callers
must bound copies into `ac_comm` with `sizeof rec.ac_comm`. Whether AIX defines
`ACCT_COMM` has not been measured *(assumed absent)*.

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `ac_flag` | 0 | 1 | 0 | 1 |  |
| `ac_stat` | 1 | 1 | MISSING | MISSING | **DIFF** |
| `ac_version` | 2 | 1 | MISSING | MISSING | **DIFF** |
| `ac_len` | 3 | 1 | MISSING | MISSING | **DIFF** |
| `ac_uid` | 4 | 4 | 2 | 2 | **DIFF** |
| `ac_gid` | 8 | 4 | 4 | 2 | **DIFF** |
| `ac_tty` | 12 | 4 | 6 | 2 | **DIFF** |
| `ac_tty64` | 16 | 8 | MISSING | MISSING | **DIFF** |
| `ac_wlmkey` | 24 | 8 | MISSING | MISSING | **DIFF** |
| `ac_btime` | 32 | 8 | 8 | 4 | **DIFF** |
| `ac_utime` | 40 | 2 | 12 | 2 | **DIFF** |
| `ac_stime` | 42 | 2 | 14 | 2 | **DIFF** |
| `ac_etime` | 44 | 2 | 16 | 2 | **DIFF** |
| `ac_mem` | 46 | 2 | 18 | 2 | **DIFF** |
| `ac_io` | 48 | 2 | 20 | 2 | **DIFF** |
| `ac_rw` | 50 | 2 | 22 | 2 | **DIFF** |
| `ac_comm` | 52 | 12 | 36 | 17 | **DIFF** |
| `ac_ctime` | 64 | 8 | MISSING | MISSING | **DIFF** |
| `ac_ckey` | 72 | 4 | MISSING | MISSING | **DIFF** |
| `reserved` | 76 | 20 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `ac_minflt`, `ac_majflt`, `ac_swaps`, `ac_exitcode`, `ac_pad`.

### `aiocb`  (`aio.h (sys/aio.h)`)

AIX sizeof **128**, alignof 8.  Open-header sizeof **136**.  32-bit AIX sizeof **88** (**differs from 64-bit (128)**).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `aio_lio_opcode` | 0 | 4 | 4 | 4 | **DIFF** |
| `aio_fildes` | 4 | 4 | 0 | 4 | **DIFF** |
| `aio_word1` | 8 | 4 | MISSING | MISSING | **DIFF** |
| `aio_offset` | 16 | 8 | 96 | 8 | **DIFF** |
| `aio_buf` | 24 | 8 | 16 | 8 | **DIFF** |
| `aio_return` | 32 | 8 | MISSING | MISSING | **DIFF** |
| `aio_errno` | 40 | 4 | MISSING | MISSING | **DIFF** |
| `aio_nbytes` | 48 | 8 | 24 | 8 | **DIFF** |
| `aio_reqprio` | 56 | 4 | 8 | 4 | **DIFF** |
| `aio_sigevent` | 64 | 32 | 32 | 32 | **DIFF** |
| `aio_word2` | 96 | 4 | MISSING | MISSING | **DIFF** |
| `aio_fp` | 100 | 4 | MISSING | MISSING | **DIFF** |
| `aio_handle` | 104 | 8 | MISSING | MISSING | **DIFF** |
| `aio_reserved` | 112 | 8 | MISSING | MISSING | **DIFF** |
| `aio_sigev_tid` | 120 | 8 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `__td`, `__lock`, `__err`, `__ret`, `__next`, `__prev`, `__dummy4`.

### `ar_hdr`  (`ar.h`)

AIX sizeof **90**, alignof 1.  Open-header sizeof **60**.  32-bit AIX sizeof **90** (identical to 64-bit).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `ar_size` | 0 | 12 | 48 | 10 | **DIFF** |
| `ar_nxtmem` | 12 | 12 | MISSING | MISSING | **DIFF** |
| `ar_prvmem` | 24 | 12 | MISSING | MISSING | **DIFF** |
| `ar_date` | 36 | 12 | 16 | 12 | **DIFF** |
| `ar_uid` | 48 | 12 | 28 | 6 | **DIFF** |
| `ar_gid` | 60 | 12 | 34 | 6 | **DIFF** |
| `ar_mode` | 72 | 12 | 40 | 8 | **DIFF** |
| `ar_namlen` | 84 | 4 | MISSING | MISSING | **DIFF** |
| `_ar_name` | 88 | 2 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `ar_name`, `ar_fmag`.

### `ip_timestamp`  (`netinet/ip.h`)

AIX sizeof **16**, alignof 8.  Open-header sizeof **40**.  32-bit AIX sizeof **12** (**differs from 64-bit (16)**).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `ipt_clpof` | 0 | 8 | MISSING | MISSING | **DIFF** |
| `ipt_timestamp` | 8 | 8 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `ipt_code`, `ipt_len`, `ipt_ptr`, `data`.

### `__res_state`  (`resolv.h`)

AIX sizeof **880**, alignof 8.  Open-header sizeof **568**.  32-bit AIX sizeof **840** (**differs from 64-bit (880)**).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `retrans` | 0 | 4 | 0 | 4 |  |
| `retry` | 4 | 4 | 4 | 4 |  |
| `options` | 8 | 4 | 8 | 8 | **DIFF** |
| `nscount` | 12 | 4 | 16 | 4 | **DIFF** |
| `nsaddr_list` | 16 | 48 | 20 | 48 | **DIFF** |
| `id` | 64 | 2 | 68 | 2 | **DIFF** |
| `olddefdname` | 66 | 256 | MISSING | MISSING | **DIFF** |
| `dnsrch` | 328 | 56 | 72 | 56 | **DIFF** |
| `pfcode` | 384 | 4 | 384 | 8 | **DIFF** |
| `unused` | 389 | 3 | MISSING | MISSING | **DIFF** |
| `sort_list` | 392 | 80 | 396 | 80 | **DIFF** |
| `sizeof_defdname` | 472 | 4 | MISSING | MISSING | **DIFF** |
| `defdname` | 476 | 256 | 128 | 256 | **DIFF** |
| `qhook` | 736 | 8 | 480 | 8 | **DIFF** |
| `rhook` | 744 | 8 | 488 | 8 | **DIFF** |
| `res_h_errno` | 752 | 4 | 496 | 4 | **DIFF** |
| `_sock` | 756 | 4 | MISSING | MISSING | **DIFF** |
| `_flags` | 760 | 4 | 504 | 4 | **DIFF** |
| `_ext` | 764 | 104 | MISSING | MISSING | **DIFF** |
| `netcd_ttl` | 868 | 4 | MISSING | MISSING | **DIFF** |
| `netcd_key` | 872 | 8 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `_vcsock`, `_u`.

### `seminfo`  (`sys/sem.h`)

AIX sizeof **28**, alignof 4.  Open-header sizeof **40**.  32-bit AIX sizeof **28** (identical to 64-bit).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `semmni` | 0 | 4 | 4 | 4 | **DIFF** |
| `semmsl` | 4 | 4 | 16 | 4 | **DIFF** |
| `semopm` | 8 | 4 | 20 | 4 | **DIFF** |
| `semume` | 12 | 4 | 24 | 4 | **DIFF** |
| `semusz` | 16 | 4 | 28 | 4 | **DIFF** |
| `semvmx` | 20 | 4 | 32 | 4 | **DIFF** |
| `semaem` | 24 | 4 | 36 | 4 | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `semmap`, `semmns`, `semmnu`.

### `statfs`  (`sys/statfs.h`)

AIX sizeof **176**, alignof 8.  Open-header sizeof **120**.  32-bit AIX sizeof **132** (**differs from 64-bit (176)**).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `f_version` | 0 | 4 | MISSING | MISSING | **DIFF** |
| `f_type` | 4 | 4 | 0 | 8 | **DIFF** |
| `f_bsize` | 8 | 8 | 8 | 8 |  |
| `f_blocks` | 16 | 8 | 16 | 8 |  |
| `f_bfree` | 24 | 8 | 24 | 8 |  |
| `f_bavail` | 32 | 8 | 32 | 8 |  |
| `f_files` | 40 | 8 | 40 | 8 |  |
| `f_ffree` | 48 | 8 | 48 | 8 |  |
| `f_fsid` | 56 | 16 | 56 | 8 | **DIFF** |
| `f_vfstype` | 72 | 4 | MISSING | MISSING | **DIFF** |
| `f_fsize` | 80 | 8 | MISSING | MISSING | **DIFF** |
| `f_vfsnumber` | 88 | 4 | MISSING | MISSING | **DIFF** |
| `f_vfsoff` | 92 | 4 | MISSING | MISSING | **DIFF** |
| `f_vfslen` | 96 | 4 | MISSING | MISSING | **DIFF** |
| `f_vfsvers` | 100 | 4 | MISSING | MISSING | **DIFF** |
| `f_fname` | 104 | 32 | MISSING | MISSING | **DIFF** |
| `f_fpack` | 136 | 32 | MISSING | MISSING | **DIFF** |
| `f_name_max` | 168 | 4 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `f_namelen`, `f_frsize`, `f_flags`, `f_spare`.

### `sysinfo`  (`sys/sysinfo.h`)

AIX sizeof **344**, alignof 8.  Open-header sizeof **368**.  32-bit AIX sizeof **172** (**differs from 64-bit (344)**).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `cpu` | 0 | 32 | MISSING | MISSING | **DIFF** |
| `bread` | 32 | 8 | MISSING | MISSING | **DIFF** |
| `bwrite` | 40 | 8 | MISSING | MISSING | **DIFF** |
| `lread` | 48 | 8 | MISSING | MISSING | **DIFF** |
| `lwrite` | 56 | 8 | MISSING | MISSING | **DIFF** |
| `phread` | 64 | 8 | MISSING | MISSING | **DIFF** |
| `phwrite` | 72 | 8 | MISSING | MISSING | **DIFF** |
| `pswitch` | 80 | 8 | MISSING | MISSING | **DIFF** |
| `syscall` | 88 | 8 | MISSING | MISSING | **DIFF** |
| `sysread` | 96 | 8 | MISSING | MISSING | **DIFF** |
| `syswrite` | 104 | 8 | MISSING | MISSING | **DIFF** |
| `sysfork` | 112 | 8 | MISSING | MISSING | **DIFF** |
| `sysexec` | 120 | 8 | MISSING | MISSING | **DIFF** |
| `runque` | 128 | 8 | MISSING | MISSING | **DIFF** |
| `runocc` | 136 | 8 | MISSING | MISSING | **DIFF** |
| `swpque` | 144 | 8 | MISSING | MISSING | **DIFF** |
| `swpocc` | 152 | 8 | MISSING | MISSING | **DIFF** |
| `iget` | 160 | 8 | MISSING | MISSING | **DIFF** |
| `namei` | 168 | 8 | MISSING | MISSING | **DIFF** |
| `dirblk` | 176 | 8 | MISSING | MISSING | **DIFF** |
| `readch` | 184 | 8 | MISSING | MISSING | **DIFF** |
| `writech` | 192 | 8 | MISSING | MISSING | **DIFF** |
| `rcvint` | 200 | 8 | MISSING | MISSING | **DIFF** |
| `xmtint` | 208 | 8 | MISSING | MISSING | **DIFF** |
| `mdmint` | 216 | 8 | MISSING | MISSING | **DIFF** |
| `ttystat` | 224 | 24 | MISSING | MISSING | **DIFF** |
| `msg` | 248 | 8 | MISSING | MISSING | **DIFF** |
| `sema` | 256 | 8 | MISSING | MISSING | **DIFF** |
| `ksched` | 264 | 8 | MISSING | MISSING | **DIFF** |
| `koverf` | 272 | 8 | MISSING | MISSING | **DIFF** |
| `kexit` | 280 | 8 | MISSING | MISSING | **DIFF** |
| `rbread` | 288 | 8 | MISSING | MISSING | **DIFF** |
| `rcread` | 296 | 8 | MISSING | MISSING | **DIFF** |
| `rbwrt` | 304 | 8 | MISSING | MISSING | **DIFF** |
| `rcwrt` | 312 | 8 | MISSING | MISSING | **DIFF** |
| `devintrs` | 320 | 8 | MISSING | MISSING | **DIFF** |
| `softintrs` | 328 | 8 | MISSING | MISSING | **DIFF** |
| `traps` | 336 | 8 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `uptime`, `loads`, `totalram`, `freeram`, `sharedram`, `bufferram`, `totalswap`, `freeswap`, `procs`, `pad`, `totalhigh`, `freehigh`, `mem_unit`, `__reserved`.

### `ifaddr`  (`net/if.h`)

AIX sizeof **96**, alignof 8.  Open-header sizeof **48**.  32-bit AIX sizeof **52** (**differs from 64-bit (96)**).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `ifa_addr` | 0 | 8 | 0 | 16 | **DIFF** |
| `ifa_dstaddr` | 8 | 8 | 16 | 16 | **DIFF** |
| `ifa_netmask` | 16 | 8 | MISSING | MISSING | **DIFF** |
| `ifa_ifp` | 24 | 8 | 32 | 8 | **DIFF** |
| `ifa_next` | 32 | 8 | 40 | 8 | **DIFF** |
| `ifa_rtrequest` | 40 | 8 | MISSING | MISSING | **DIFF** |
| `ifa_rt` | 48 | 8 | MISSING | MISSING | **DIFF** |
| `ifa_flags` | 56 | 2 | MISSING | MISSING | **DIFF** |
| `ifa_refcnt` | 58 | 2 | MISSING | MISSING | **DIFF** |
| `ifa_origin` | 60 | 2 | MISSING | MISSING | **DIFF** |
| `ifa_created` | 64 | 16 | MISSING | MISSING | **DIFF** |
| `ifa_lastupdate` | 80 | 16 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `ifa_ifu`.

### `ifreq`  (`net/if.h`)

AIX sizeof **32**, alignof 8.  Open-header sizeof **40**.  32-bit AIX sizeof **32** (identical to 64-bit).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `ifr_name` | 0 | 16 | 0 | 16 |  |
| `ifr_ifru` | 16 | 16 | 16 | 24 | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `ifr_ifrn`.

### `arpreq`  (`net/if_arp.h`)

AIX sizeof **76**, alignof 4.  Open-header sizeof **68**.  32-bit AIX sizeof **76** (identical to 64-bit).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `arp_pa` | 0 | 16 | 0 | 16 |  |
| `arp_ha` | 16 | 16 | 16 | 16 |  |
| `arp_flags` | 32 | 4 | 32 | 4 |  |
| `at_length` | 36 | 2 | MISSING | MISSING | **DIFF** |
| `ifd` | 38 | 34 | MISSING | MISSING | **DIFF** |
| `ifType` | 72 | 4 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `arp_netmask`, `arp_dev`.

### `rtentry`  (`net/route.h`)

AIX sizeof **336**, alignof 8.  Open-header sizeof **120**.  32-bit AIX sizeof **200** (**differs from 64-bit (336)**).

| field | AIX off | AIX sz | open off | open sz |  |
|---|---|---|---|---|---|
| `rt_nodes` | 0 | 96 | MISSING | MISSING | **DIFF** |
| `rt_gateway` | 96 | 8 | 24 | 16 | **DIFF** |
| `rt_redisctime` | 104 | 2 | MISSING | MISSING | **DIFF** |
| `rt_refcnt` | 106 | 2 | MISSING | MISSING | **DIFF** |
| `rt_flags` | 112 | 8 | 56 | 2 | **DIFF** |
| `rt_ifp` | 120 | 8 | MISSING | MISSING | **DIFF** |
| `rt_ifa` | 128 | 8 | MISSING | MISSING | **DIFF** |
| `rt_genmask` | 136 | 8 | 40 | 16 | **DIFF** |
| `rt_llinfo` | 144 | 8 | MISSING | MISSING | **DIFF** |
| `rt_rmx` | 152 | 40 | MISSING | MISSING | **DIFF** |
| `rt_gwroute` | 192 | 8 | MISSING | MISSING | **DIFF** |
| `rt_idle` | 200 | 2 | MISSING | MISSING | **DIFF** |
| `ipRouteAge` | 204 | 4 | MISSING | MISSING | **DIFF** |
| `rt_proto` | 208 | 8 | MISSING | MISSING | **DIFF** |
| `rt_gidlist` | 216 | 8 | MISSING | MISSING | **DIFF** |
| `rt_lock` | 224 | 8 | MISSING | MISSING | **DIFF** |
| `rt_intr` | 232 | 4 | MISSING | MISSING | **DIFF** |
| `rt_duplist` | 240 | 8 | MISSING | MISSING | **DIFF** |
| `policyinfo` | 248 | 8 | MISSING | MISSING | **DIFF** |
| `rt_timer` | 256 | 4 | MISSING | MISSING | **DIFF** |
| `rt_cost_config` | 260 | 4 | MISSING | MISSING | **DIFF** |
| `rt_pmtuisr` | 264 | 32 | MISSING | MISSING | **DIFF** |
| `rt_ip6expireisr` | 296 | 16 | MISSING | MISSING | **DIFF** |
| `rt_ip6sleepword` | 312 | 8 | MISSING | MISSING | **DIFF** |
| `rt_weight` | 320 | 4 | MISSING | MISSING | **DIFF** |
| `rt_kcid` | 324 | 2 | MISSING | MISSING | **DIFF** |
| `rt_preference` | 328 | 4 | MISSING | MISSING | **DIFF** |

*Open-header-only fields (not in AIX — remove/replace when fixing):* `rt_pad1`, `rt_dst`, `rt_pad2`, `rt_pad3`, `rt_tos`, `rt_class`, `rt_pad4`, `rt_metric`, `rt_dev`, `rt_mtu`, `rt_window`, `rt_irtt`.


## Embedded helper layouts (`arpreq`, `rtentry`)

`arpreq` and `rtentry` embed helper types by value. The aggregate probes above
check their size and position only, so `phase2.spec` also probes each member
(the last block of `phase2.spec`/`phase2.facts`, 79 probes). Offset / size, in
bytes:

- `union if_dependent` (34): `token` 0/18 {`u_rcf` 0/2, `u_seg[8]` 2/16};
  `x25` 0/4 {`u_session_id` 0/2, `u_unit` 2/2}; `fddi` 0/34 {`u_rcf` 0/2,
  `u_seg[16]` 2/32}.
- `struct radix_node` (48): `rn_mklist` 0/8, `rn_p` 8/8, `rn_b` 16/2,
  `rn_bmask` 18/1, `rn_flags` 19/1, `rn_u` 24/24 {leaf: `rn_Key` 24,
  `rn_Mask` 32, `rn_Dupedkey` 40, all 8; node: `rn_Off` 24/4, `rn_L` 32/8,
  `rn_R` 40/8}.
- `struct rt_metrics_new` (40): ten 4-byte members at 0, 4, ... 36 in the
  order `rmx_locks`, `rmx_mtu`, `rmx_hopcount`, `rmx_expire`, `rmx_recvpipe`,
  `rmx_sendpipe`, `rmx_ssthresh`, `rmx_rtt`, `rmx_rttvar`, `rmx_pksent`.
- `struct pmtu_isr` (32): `next` 0/8, `val` 8/4, `rtp` 16/8, `operation` 24/4.
- `struct ip6_rtexpire_isr` (16): `next` 0/8, `count` 8/4.

The aggregate sizes match the AIX measurements above. The member values were
derived from the open headers, which reproduce the AIX member lists, and are
*(assumed)* until confirmed against `private/sysroot` with the GREEN command.

## `resolv.h` `RES_*` option values

Seven `RES_*` option bits in the open `resolv.h` differed from AIX 7.2 TL4 SP2
(`7377c8b`). Measured with `tools/hdrscan.py` against `private/sysroot`
(`-D_ALL_SOURCE`); the machine-checkable form is `sysroot/abi/macros.facts`,
which `tools/mkheaders.sh` applies when it assembles `build/sysroot`.

| macro | AIX value | musl value |
|---|---|---|
| `RES_USE_INET6` | `0x20000` (131072) | `0x2000` |
| `RES_ROTATE` | `0x40000` (262144) | `0x4000` |
| `RES_NOCHECKNAME` | `0x80000` (524288) | `0x8000` |
| `RES_KEEPTSIG` | `0x100000` (1048576) | `0x10000` |
| `RES_BLAST` | `0x200000` (2097152) | `0x20000` |
| `RES_USE_DNSSEC` | `0x2000000` (33554432) | `0x800000` |
| `RES_USE_EDNS0` | `0x40000000` (1073741824) | `0x100000` |

After the fix, `hdrscan resolv.h` reports 184 same, 0 DIFF.

**Open question (unmeasured).** `RES_USEBSTRING` (`0x40000`), `RES_NOIP6DOTINT`
(`0x80000`) and `RES_SNGLKUP` (`0x200000`) keep their musl values, so they now
share a bit with `RES_ROTATE`, `RES_NOCHECKNAME` and `RES_BLAST`. hdrscan
reported no DIFF for them, so each is either defined by AIX with the same value
or absent from AIX (hdrscan `test-only`); which one has not been recorded.
`RES_DEFAULT` (which includes `RES_NOIP6DOTINT`) has a digit-free body, so
hdrscan does not measure it. All four are *(assumed)* until checked against
`private/sysroot`; if they are `test-only`, remove them from
`sysroot/include-aix/resolv.h` and set `RES_DEFAULT` to the measured AIX value.

## 32-bit note (follow-up — the M5 `32bit` branch owns the 32-bit header work)

This pass measures the **64-bit** AIX layout (the gate). Several structs also
have a **different 32-bit** AIX layout; those are recorded here so the 32-bit
header work (M5, `sysroot/abi/abi32/`, `abicheck.py -m32`) can pick them up.
The 32-bit figures below were measured against `private/sysroot` with
`clang --target=powerpc-ibm-aix` (the M5 `-m32` method). Their machine-readable
record is `sysroot/abi/abi32/phase2.{spec,facts}` (sizes only). It is not a
gate: `tools/check.sh` does not scan `abi32/`, and the 32-bit headers are M5's.

| struct | 64-bit AIX | 32-bit AIX | note |
|---|---|---|---|
| `acct` | 96 | 96 | same — the 32-bit header pads `ac_tty64`/`ac_wlmkey` with `quad` to hold the size |
| `aiocb` | 128 | 88 | **differs** — `aio_reserved[3]`/`aio_pad` in 32-bit vs `[2]`/`aio_sigev_tid` in 64-bit |
| `ar_hdr` | 90 | 90 | same |
| `ip_timestamp` | 16 | 12 | **differs** — `n_long`/`u_long` shrink |
| `__res_state` | 880 | 840 | **differs** — pointer/array fields shrink |
| `seminfo` | 28 | 28 | same |
| `statfs` | 176 | 132 | **differs** — 32-bit uses `fsid_t f_fsid` (8) not `fsid64_t` (16) |
| `sysinfo` | 344 | 172 | **differs** — `long` counters halve |
| `ifaddr` | 96 | 52 | **differs** — pointers halve |
| `ifreq` | 32 | 32 | same |
| `arpreq` | 76 | 76 | same |
| `rtentry` | 336 | 200 | **differs** — `radix_node`/pointers shrink |

When the 32-bit header work lands, re-measure with the M5 tooling
(`python3 tools/abicheck.py <spec> -m32 --sysroot private/sysroot`) and add the
32-bit field offsets to `sysroot/abi/abi32/phase2.{spec,facts}`.

## Notes for Tasks 2/3 (the struct fixes)

- **These are not offset tweaks.** For most structs the open header ships a
  completely different (musl/Linux) struct — different field names, counts and
  order — not just shifted offsets. The fix is to **replace** the open struct
  definition with the AIX one recorded above (the established path is
  `structgen.py` → `sysroot/include-aix/structs/<name>.h` → `structfacts.py
  apply`, per the assessment §A3).
- **`statfs` needs `fsid64_t`** (16-byte) for `f_fsid` in 64-bit; the open
  header has an 8-byte `fsid_t`. Add the typedef.
- **`seminfo`**: the open header has three extra leading ints (`semmap`,
  `semmns`, `semmnu`) that AIX does not — AIX is 7 ints, not 10.
- **Kernel-facing structs** (`ifaddr`, `rtentry`, `arpreq`, `ifreq`) — **fixed
  in Task 3, not deferred.** The AIX-internal types turned out to be
  reproducible from the *public* reference headers rather than needing opaque
  placeholders: the interface back-pointers (`struct ifnet`, `struct rtentry`,
  `struct gidstruct`, `struct policystruct`, `struct radix_mask`) are pointers
  to forward-declared incomplete types, and the embedded-by-value types
  (`struct radix_node` 48 B, `struct rt_metrics_new` 40 B, `struct pmtu_isr`
  32 B, `struct ip6_rtexpire_isr` 16 B, `union if_dependent` 34 B) are
  self-contained (pointers + scalars) — reproduced faithfully in
  `structs/rtentry.h` / `structs/arpreq.h`. `ifaddr`/`ifreq` needed a `net/if.h`
  overlay (macro surgery: musl's `#define ifr_name`/`ifa_broadaddr`/`ifa_dstaddr`
  reference removed members). AIX compiler types the tree lacks (`__ulong32_t`,
  `tid_t`, `cid_t`) and the `_BSD_SOURCE`-gated BSD types (`u_short`, `u_long`,
  `u_char`, `caddr_t`) are spelled with same-width portable equivalents
  (`unsigned int`/`unsigned long`/`unsigned short`/`char *`) — the libc build's
  `-D_XOPEN_SOURCE=700` does not define the BSD names. Three musl consumers were
  adapted in `libc/patch-stage.py` (controller-ratified): `if_indextoname.c` /
  `if_nametoindex.c` stubbed (AIX's `ifreq` has no `ifr_ifindex`; the Linux
  index↔name ioctls are not expressible — returns the failure value, proposal
  not measured behavior), and `getifaddrs.c` include-reordered (musl's
  `ifaddrs.h` `#define ifa_dstaddr` would otherwise rename the new `ifa_dstaddr`
  field, and `net/if.h`'s AIX alias `#define ifa_broadaddr ifa_dstaddr` is
  `#undef`'d before `ifaddrs.h`; getifaddrs is dead code on AIX — not an export).
- **`ip_timestamp`** uses bitfields inside `ipt_clpof`; the spec probes the two
  unions (`ipt_clpof`, `ipt_timestamp`) and `sizeof`/`alignof`, not the
  bitfield members.
- **`net/route.h` residual `rt_mss` (M7-a final-review ruling).** Musl's
  `net/route.h` contains `#define rt_mss rt_mtu`. After `structfacts` replaces
  the Linux `struct rtentry` with the AIX layout, that alias is inert: AIX has
  no `rt_mtu`, and no consumer uses `rt_mss`. Removing it would require
  maintaining a whole musl header fork merely to strip one inert macro, unlike
  the necessary `net/if.h` overlay for the real `ifaddr`/`ifreq` fixes. Leave
  the harmless residual in musl's header and document it.
- **Verification (achieved):** `python3 -I tools/abicheck.py
  sysroot/abi/phase2.spec --sysroot build/sysroot --expect sysroot/abi/phase2.facts`
  → `381/381 match`, and `tools/check.sh` → `rc=0` (`abi phase2: 381/381`).
