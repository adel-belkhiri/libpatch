#ifndef LIBPATCH_SYS_IO_H
#define LIBPATCH_SYS_IO_H

extern ssize_t safe_write(int fd, void *buf, size_t count);
extern ssize_t full_write(int fd, void *buf, size_t count);

extern ssize_t safe_read(int fd, void *buf, size_t count);
extern ssize_t full_read(int fd, void *buf, size_t count);

extern int safe_ftruncate(int fd, off_t length);

#endif
