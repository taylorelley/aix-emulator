# AIX test VM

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
- First disk boot hangs at LED **0554** in the filesystem check. Fix, from
  `vm/start.sh maint`: console 1, English 1, Maintenance 3, Access a Root
  Volume Group 1, Continue 0, select the VG, then **2** (shell before mounting
  filesystems, so no fsck runs). Then:

  ```sh
  mount /dev/hd4 /mnt && mount /dev/hd2 /mnt/usr && mount /dev/hd9var /mnt/var
  F=/mnt/sbin/helpers/jfs2/fsck64; cp $F $F.aixkit-orig
  print "#!/bin/ksh" > $F; print "exit 0" >> $F
  umount /mnt/var; umount /mnt/usr; umount /mnt
  ```

  (`printf`, `ls`, `chroot` are not available in that shell; binaries from the
  mounted disk are killed.) The boot image contains `/sbin/helpers/jfs2/fsck`,
  not `fsck64`, so no `bosboot` is needed for this fix.
