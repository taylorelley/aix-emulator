# AIX test VM

**Use the AIX-capable QEMU** (`vm/build-qemu.sh`, no root needed); `vm/run.sh`
picks it up automatically and gives the disk a stable `x-aix-vscsi-id`. With
stock QEMU the install succeeds but disk boot stops at LED 0554 (see below).

QEMU `pseries` (POWER8, TCG) running AIX 7.2 from the user's licensed media.
All VM state (disk image, logs) lives in `private/vm/`, never in git.

```sh
vm/start.sh install|maint|disk   # start QEMU + console logger in the background
vm/send.sh '1\r'                 # type on the serial console (escapes interpreted)
vm/send.sh --mon 'quit'          # QEMU monitor command
tail -f private/vm/console.log   # console output
```

## Install notes (AIX 7.2 TL4 SP2, QEMU 8.2)

- Install from disc 1 took about 20 minutes. Options used: no graphics, no
  system management client, OpenSSH client+server, no "install all devices".
- The installer lists `devices.vdevice.*` filesets as missing (generic names);
  the real drivers (`devices.vdevice.IBM.*`) install. Harmless so far.
- The installer cannot set the boot list ("must be set in the host KVM"); the
  boot device is chosen by `vm/run.sh` (`boot disk:` / `boot cdrom:`).
- After "Creating boot image" the installer's reboot never completes under
  QEMU. Once the disk has been idle for several minutes, quit QEMU; the disk
  is complete. `private/vm/hdisk0.installed.qcow2` is a copy of that state.
- First disk boot stopped at LED **0554**. A verbose boot
  (`AIXKIT_BOOTARGS='disk: -s verbose'`) showed the real cause: rc.boot's
  `bootinfo -b` returned nothing ("UNKNOWN BOOTDISK") because the VM booted
  via the SLOF alias `boot disk:`. `vm/run.sh` now sets the boot order with
  QEMU `bootindex`, which gives AIX a real boot path. That was not enough:
  the trace showed `cfgscsidisk -l hdisk0` failing with 0514-077 "No paths
  found" (MPIO). Root cause: stock QEMU's scsi-hd does not return the
  INQUIRY unique_id (vendor bytes 96..254) that AIX's vdisk method uses to
  restore its MPIO path, so the path recorded at install never matches again.
  `savebase`/`bosboot` from maintenance mode do not help. Fixed by the
  patched QEMU's `x-aix-vscsi-id`, which must be set from install onwards.
- Also applied before that diagnosis, following
  github.com/mjsamp/AIX-on-qemu-ppc64 (reported to hang under QEMU TCG), and
  left in place: 64-bit JFS2 helpers replaced by the 32-bit ones, and three
  inittab entries disabled. From `vm/start.sh maint`:
  console 1, English 1, Maintenance 3, Access a Root Volume Group 1,
  Continue 0, select the VG, then **2** (shell before mounting, so no fsck).

  ```sh
  mount /dev/hd4 /mnt && mount /dev/hd2 /mnt/usr && mount /dev/hd9var /mnt/var
  cd /mnt/sbin/helpers/jfs2
  mv fsck64 fsck64.aixkit-orig;       ln -s /sbin/helpers/jfs2/fsck fsck64
  mv logredo64 logredo64.aixkit-orig; ln -s /sbin/helpers/jfs2/logredo logredo64
  cd /; cp /mnt/etc/inittab /mnt/etc/inittab.aixkit-orig
  sed -e 's/^diagd:/:diagd:/' -e 's/^rcnfs:/:rcnfs:/' -e 's/^aso:/:aso:/' \
      /mnt/etc/inittab.aixkit-orig > /mnt/etc/inittab   # unsupported / hangs
  umount /mnt/var; umount /mnt/usr; umount /mnt
  ```

  `vm/expect.sh` automates the menu steps. In that shell `printf`, `ls` and
  `chroot` are missing and binaries from the mounted disk are killed; `sed`,
  `ln`, `mv`, `cp`, `grep`, `mount` work. The boot image only carries the
  32-bit `fsck`/`logredo`, so no `bosboot` is needed.
- Reported elsewhere: some AIX binaries (e.g. `ps`) segfault under QEMU;
  `/usr/sysv/bin/ps` works.

## After the first disk boot

- Terminal type `vt100`; accept the license and software maintenance
  agreements (done with the user's approval); exit the Installation Assistant.
- Network (QEMU user net): `mktcpip -h aixvm -a 10.0.2.15 -m 255.255.255.0
  -i en0 -g 10.0.2.2 -A no -s`. sshd is active by default.
- Root SSH key: `private/vm/id_ed25519` (appended to `/.ssh/authorized_keys`
  via the console); host `127.0.0.1:2222`.
- `vm/test.sh` builds `tests/runtime`, copies it to the VM and runs it.
- Login prints rpm "db4 error(22)" messages (known issue with the AIX
  Toolbox rpm database under QEMU); harmless for our tests.
