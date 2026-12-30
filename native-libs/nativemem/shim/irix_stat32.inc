/* struct stat of N32, 152 bytes, from the host's: for the libc layer and for irixmotif.c */
static void stat_n32(unsigned char *o, const struct stat *st)
{
    memset(o, 0, 152);
    *(uint32_t *)(o + 0) = (uint32_t)st->st_dev;
    *(uint64_t *)(o + 16) = st->st_ino;
    *(uint32_t *)(o + 24) = st->st_mode;                    /* the S_IF bits have the same values */
    *(uint32_t *)(o + 28) = st->st_nlink;
    *(uint32_t *)(o + 32) = st->st_uid;
    *(uint32_t *)(o + 36) = st->st_gid;
    *(uint32_t *)(o + 40) = (uint32_t)st->st_rdev;
    *(uint64_t *)(o + 56) = (uint64_t)st->st_size;
    *(uint32_t *)(o + 68) = (uint32_t)st->st_atim.tv_sec; *(uint32_t *)(o + 72) = (uint32_t)st->st_atim.tv_nsec;
    *(uint32_t *)(o + 76) = (uint32_t)st->st_mtim.tv_sec; *(uint32_t *)(o + 80) = (uint32_t)st->st_mtim.tv_nsec;
    *(uint32_t *)(o + 84) = (uint32_t)st->st_ctim.tv_sec; *(uint32_t *)(o + 88) = (uint32_t)st->st_ctim.tv_nsec;
    *(uint32_t *)(o + 92) = (uint32_t)st->st_blksize;
    *(uint64_t *)(o + 96) = (uint64_t)st->st_blocks;
    memcpy(o + 104, "xfs", 4);
}
