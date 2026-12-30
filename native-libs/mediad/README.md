# UDF discs for mediad

SGI's mediad (the original, converted) knows CDs only. It takes plug-ins for more formats, so this adds one for UDF, the
file system of Blu-ray discs and DVDs.

- fmt_udf.c: the plug-in. It reports a disc as bluray, dvdvideo or udf.
- udf.ftr: the desktop types cdrom.bluray, cdrom.dvdvideo and cdrom.udf. Films open in vlcmotif, others in fm.
- addon.dvd.fti, addon.bluray.fti: labels for SGI's icon of a drive with a disc in it.
- mount.sh, umount.sh: /etc/mount and /etc/umount as mediad calls them, on top of Linux's.
- 59-irix-cdrom.rules: the drives as /dev/rdsk/dks<c>d<t>vol.
- install.sh: puts all of it in place, and /usr/sbin/eject, which is mediad under another name.

Tested with a Blu-ray film. Not tested yet: eject, DVDs and data discs. A DVD that has ISO 9660 as well is taken by SGI's
own fmt_iso and shows up as a CD.

Do not add an /sbin/fuser for mediad: it runs "fuser -kc" on the folder of a disc that is gone, and if nothing is mounted
there any more, that means every program on the root disk.
