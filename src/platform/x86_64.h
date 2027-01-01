/* x86-64 system call numbers (its own Linux table), restricted to the calls of research R5. */
#ifndef VO_PLATFORM_H
#define VO_PLATFORM_H

#define SYS_read 0
#define SYS_write 1
#define SYS_close 3
#define SYS_mmap 9
#define SYS_munmap 11
#define SYS_mprotect 10 /* spec 144 */
#define SYS_getcwd 79
#define SYS_getdents64 217
#define SYS_clock_gettime 228
#define SYS_exit_group 231
#define SYS_openat 257
#define SYS_unlinkat 263
#define SYS_readlinkat 267
#define SYS_ppoll 271
#define SYS_renameat2 316
#define SYS_statx 332

#define SYS_socket 41
#define SYS_socketpair 53 /* spec 063 */
#define SYS_epoll_create1 291 /* spec 070 */
#define SYS_epoll_ctl 233 /* spec 070 */
#define SYS_epoll_pwait 281 /* spec 070 */
#define SYS_prlimit64 302 /* spec 070 */
#define SYS_sendmsg 46
#define SYS_recvmsg 47
#define SYS_connect 42
#define SYS_sendto 44
#define SYS_recvfrom 45

/* spec 011: serving */
#define SYS_rt_sigprocmask 14
#define SYS_bind 49
#define SYS_listen 50
#define SYS_setsockopt 54
#define SYS_getsockopt 55
#define SYS_getsockname 51
#define SYS_accept4 288
#define SYS_signalfd4 289
#define SYS_ioctl 16
#define SYS_shutdown 48 /* spec 083 */
#define SYS_sched_getaffinity 204 /* spec 083 */
#define SYS_rt_sigaction 13
#define SYS_setitimer 38 /* spec 159 */
#define SA_HAS_RESTORER 1 /* spec 082: the kernel sigaction has the field, and x86-64 needs it (vo_sigreturn) */
#define SA_HAS_FIELD 1

/* spec 013 */
#define SYS_getrandom 318

#define O_DIRECTORY 0x10000
#define O_NOFOLLOW 0x20000

/* spec 016: tasks (one process each) */
#define SYS_clone 56
#define SYS_wait4 61
#define SYS_waitid 247
#define SYS_pipe2 293
#define SYS_dup3 292
#define SYS_fcntl 72
#define SYS_prctl 157
#define SYS_kill 62
#define SYS_getppid 110
#define SYS_getpid 39

/* spec 017: file changes and running programs */
#define SYS_mkdirat 258
#define SYS_execve 59
#define SYS_setpgid 109
#define SYS_setsid 112 /* spec 087 */
#define SYS_fchdir 81
#define SYS_close_range 436
#define SYS_pread64 17 /* spec 026: SQLite's file layer (src/sqlite_vfs.c) */
#define SYS_pwrite64 18
#define SYS_fsync 74
#define SYS_ftruncate 77

#define SYS_lseek 8 /* spec 034: vo build and the program part of a built executable (src/build.c) */
#define SYS_fchmod 91
#define SYS_fchmodat 268
#define SYS_fchmodat2 452 /* spec 112 */
#endif
