#!/usr/bin/env bash
# Start the AIX test VM (QEMU pseries, TCG emulation) headless.
#   vm/run.sh install   boot AIX install media (disc 1) onto a fresh disk
#   vm/run.sh maint     boot install media into maintenance mode (for repairs)
#   vm/run.sh disk      boot the installed system
#
# Serial console: private/vm/console.sock   (vm/console.py drives/logs it)
# QEMU monitor:   private/vm/monitor.sock   (e.g. "change cd0 <iso>" to swap discs)
# SSH (once configured in AIX): localhost:2222 -> VM port 22
# Env: AIXKIT_CPU (default POWER8), AIXKIT_BOOTARGS (passed to the boot command),
#      AIXKIT_QEMU (QEMU binary), AIXKIT_DISK_ID (stable vSCSI disk id)
#
# Everything here is IBM software, so state lives in private/vm (git-ignored).
set -euo pipefail

mode=${1:?usage: vm/run.sh install|maint|disk}
root=$(cd "$(dirname "$0")/.." && pwd)
vm="$root/private/vm"
disk="$vm/hdisk0.qcow2"
iso1=$(ls "$root"/aix_*_1of2_*.iso)
mkdir -p "$vm"

[[ -e "$disk" ]] || qemu-img create -f qcow2 "$disk" 20G >/dev/null

# Boot order via QEMU bootindex, not an SLOF "boot disk:" alias: with the alias
# AIX's `bootinfo -b` cannot resolve the boot device and rc.boot stops at LED
# 0554 (UNKNOWN BOOTDISK).
case $mode in
  install|maint) hd_boot=2; cd_boot=1 ;;
  disk)          hd_boot=1; cd_boot=2 ;;
  *) echo "unknown mode: $mode" >&2; exit 1 ;;
esac
cd=("$iso1")
boot=()
[[ -n "${AIXKIT_BOOTARGS:-}" ]] && boot=(-prom-env "boot-command=boot ${AIXKIT_BOOTARGS}")

# Prefer the AIX-capable QEMU build (vm/build-qemu.sh). Its scsi-hd property
# x-aix-vscsi-id gives the disk the stable INQUIRY unique_id AIX needs to find
# its boot disk again after install; stock QEMU stops at LED 0554.
qemu=${AIXKIT_QEMU:-$root/build/qemu-aix/dist/bin/qemu-system-ppc64}
[[ -x "$qemu" ]] || qemu=qemu-system-ppc64
disk_id=""
"$qemu" -device scsi-hd,help 2>/dev/null | grep -q x-aix-vscsi-id && \
  disk_id=",x-aix-vscsi-id=${AIXKIT_DISK_ID:-AIXKIT-HDISK0}"

rm -f "$vm/console.sock" "$vm/monitor.sock"
exec "$qemu" \
  -name aix72 \
  -machine pseries,cap-htm=off,cap-cfpc=broken,cap-sbbc=broken,cap-ibs=broken \
  -cpu "${AIXKIT_CPU:-POWER8}" -smp 4 -m 4096 \
  -nographic -nodefaults \
  -chardev socket,id=con0,path="$vm/console.sock",server=on,wait=off,logfile="$vm/console.raw.log" \
  -serial chardev:con0 \
  -monitor unix:"$vm/monitor.sock",server,nowait \
  -device spapr-vscsi,id=vscsi0 \
  -drive file="$disk",if=none,id=hd0,format=qcow2,cache=unsafe \
  -device scsi-hd,bus=vscsi0.0,drive=hd0,scsi-id=0,bootindex=$hd_boot$disk_id \
  -drive file="${cd[0]}",if=none,id=cd0,media=cdrom,readonly=on \
  -device scsi-cd,bus=vscsi0.0,drive=cd0,scsi-id=1,bootindex=$cd_boot \
  -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22 \
  -device spapr-vlan,netdev=net0 \
  -prom-env "input-device=/vdevice/vty@71000000" \
  -prom-env "output-device=/vdevice/vty@71000000" \
  "${boot[@]}"
