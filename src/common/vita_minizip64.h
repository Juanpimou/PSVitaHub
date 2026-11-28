#ifndef PSVITAHUB_VITA_MINIZIP64_H
#define PSVITAHUB_VITA_MINIZIP64_H

/*
 * Native 64-bit SceIofilemgr I/O callbacks for minizip (unzOpen2_64).
 *
 * On 32-bit ARM PS Vita, standard C long/ftell overflows at 2 GiB (2,147,483,647 B),
 * causing unzOpen() to fail on any port Data Files ZIP > 2 GiB (e.g. Resident Evil
 * Code: Veronica X, Super Mario Galaxy, GTA San Andreas, NFS Underground 2).
 * SceIofilemgr's SceOff is a true signed 64-bit integer (int64_t), enabling seamless
 * extraction of 2 GB, 4 GB, and ZIP64 archives in both PSVitaHub.self and SceShell daemon.
 */

#include <psp2/io/fcntl.h>
#include <stdlib.h>
#include "unzip.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    SceUID fd;
    int err;
} VitaZip64Stream;

static voidpf ZCALLBACK vita_zopen64(voidpf opaque, const void* filename, int mode) {
    (void)opaque;
    if (!filename) return NULL;
    int flags = SCE_O_RDONLY;
    if ((mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER) == ZLIB_FILEFUNC_MODE_READ) {
        flags = SCE_O_RDONLY;
    } else if (mode & ZLIB_FILEFUNC_MODE_EXISTING) {
        flags = SCE_O_RDWR;
    } else if (mode & ZLIB_FILEFUNC_MODE_CREATE) {
        flags = SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC;
    }
    SceUID fd = sceIoOpen((const char*)filename, flags, 0666);
    if (fd < 0) return NULL;
    VitaZip64Stream* st = (VitaZip64Stream*)malloc(sizeof(VitaZip64Stream));
    if (!st) {
        sceIoClose(fd);
        return NULL;
    }
    st->fd = fd;
    st->err = 0;
    return st;
}

static uLong ZCALLBACK vita_zread64(voidpf opaque, voidpf stream, void* buf, uLong size) {
    (void)opaque;
    VitaZip64Stream* st = (VitaZip64Stream*)stream;
    if (!st || st->fd < 0 || !buf || size == 0) return 0;
    int n = sceIoRead(st->fd, buf, (SceSize)size);
    if (n < 0) {
        st->err = 1;
        return 0;
    }
    return (uLong)n;
}

static uLong ZCALLBACK vita_zwrite64(voidpf opaque, voidpf stream, const void* buf, uLong size) {
    (void)opaque;
    VitaZip64Stream* st = (VitaZip64Stream*)stream;
    if (!st || st->fd < 0 || !buf || size == 0) return 0;
    int n = sceIoWrite(st->fd, buf, (SceSize)size);
    if (n < 0) {
        st->err = 1;
        return 0;
    }
    return (uLong)n;
}

static ZPOS64_T ZCALLBACK vita_ztell64(voidpf opaque, voidpf stream) {
    (void)opaque;
    VitaZip64Stream* st = (VitaZip64Stream*)stream;
    if (!st || st->fd < 0) return (ZPOS64_T)-1;
    SceOff pos = sceIoLseek(st->fd, 0, SCE_SEEK_CUR);
    if (pos < 0) {
        st->err = 1;
        return (ZPOS64_T)-1;
    }
    return (ZPOS64_T)pos;
}

static long ZCALLBACK vita_zseek64(voidpf opaque, voidpf stream, ZPOS64_T offset, int origin) {
    (void)opaque;
    VitaZip64Stream* st = (VitaZip64Stream*)stream;
    if (!st || st->fd < 0) return -1;
    int whence = SCE_SEEK_SET;
    if (origin == ZLIB_FILEFUNC_SEEK_CUR) whence = SCE_SEEK_CUR;
    else if (origin == ZLIB_FILEFUNC_SEEK_END) whence = SCE_SEEK_END;
    SceOff r = sceIoLseek(st->fd, (SceOff)offset, whence);
    if (r < 0) {
        st->err = 1;
        return -1;
    }
    return 0;
}

static int ZCALLBACK vita_zclose64(voidpf opaque, voidpf stream) {
    (void)opaque;
    VitaZip64Stream* st = (VitaZip64Stream*)stream;
    if (!st) return 0;
    int rc = 0;
    if (st->fd >= 0) {
        rc = sceIoClose(st->fd);
        st->fd = -1;
    }
    free(st);
    return (rc < 0) ? -1 : 0;
}

static int ZCALLBACK vita_zerror64(voidpf opaque, voidpf stream) {
    (void)opaque;
    VitaZip64Stream* st = (VitaZip64Stream*)stream;
    return (!st || st->fd < 0) ? 1 : st->err;
}

static inline unzFile vita_unzOpen64(const char* path) {
    zlib_filefunc64_def ff;
    ff.zopen64_file = vita_zopen64;
    ff.zread_file = vita_zread64;
    ff.zwrite_file = vita_zwrite64;
    ff.ztell64_file = vita_ztell64;
    ff.zseek64_file = vita_zseek64;
    ff.zclose_file = vita_zclose64;
    ff.zerror_file = vita_zerror64;
    ff.opaque = NULL;
    return unzOpen2_64(path, &ff);
}

#ifdef __cplusplus
}
#endif

#endif /* PSVITAHUB_VITA_MINIZIP64_H */
