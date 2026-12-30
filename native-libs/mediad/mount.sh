#!/bin/sh
# /etc/mount as IRIX has it, for mediad: IRIX's names of file systems and options to Linux's mount.
type= opts=
while getopts t:o: o; do
    case $o in
    t) type=$OPTARG ;;
    o) opts=$OPTARG ;;
    *) exit 1 ;;
    esac
done
shift $((OPTIND - 1))
case $type in
    dos) type=vfat ;;
    bluray|dvdvideo) type=udf ;;        # the names of fmt_udf.so
esac
keep=nodev
IFS=,
for o in $opts; do
    case $o in
    ro|rw|nosuid|noexec) keep=$keep,$o ;;
    esac
done
unset IFS
exec /bin/mount ${type:+-t "$type"} -o "$keep" "$@"
