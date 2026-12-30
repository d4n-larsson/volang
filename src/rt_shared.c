/* Spec 149: std.shared's rate limits, in one table in memory mapped shared, as the metrics registry is
 * (rt_metrics.c): the processes forked after it is mapped (serve_workers, start_worker and concurrent_map map
 * it first) count in the same entries.
 * An entry is the hash of a limit (its name, count and window) and a key, so nothing a program counts by, such
 * as a token, is kept as it was. The hash is salted, so that nobody can choose keys that fill a group.
 * Always bounded: a key lives in one group of SH_WAYS entries and takes a free one or one whose window has
 * passed. With neither it is refused: dropping another key would let a caller with many keys reset its count.
 * A process can die anywhere here. Its lock is taken over (lock_shared), and an entry counts only from the
 * write of `until`, the last one. */
#include "vo.h"

#define SH_WAYS 64
#define SH_GROUPS 8192
#define SH_WINDOW_MAX 31536000000L /* a year: std/shared.vo's limit requires it */

typedef struct ShEntry {
    unsigned long key[2];
    long until; /* the end of its window (rt_elapsed_ms): free when that has passed */
    long used;
} ShEntry;
CHECK_SIZE(ShEntry, 32); /* 16 MiB of entries, of which the system gives only the pages used */

typedef struct Sh {
    long lock;
    unsigned long salt[2];
    long died; /* (the stress build: the points a process has ended at) */
    ShEntry e[SH_GROUPS][SH_WAYS];
} Sh;

static Sh *sh;
static int refused; /* the system gave no memory: the processes forked since must not each count in a table of their own */

/* Maps the table, before a fork or on first use; a refusal is R0006 at the use. */
void rt_shared_map(void)
{
    if (sh || refused) return;
    sh = map_shared_try(sizeof(Sh), 1);
    refused = !sh;
    /* (without random bytes the salt stays 0: which keys share a group is then known, nothing else changes) */
    if (sh && !clock_fixed) vo_syscall3(SYS_getrandom, (long)sh->salt, sizeof sh->salt, 1 /* GRND_NONBLOCK */);
}

/* Before each test: nothing counted. */
void rt_shared_reset(void)
{
    if (sh) unmap_private((char *)sh, sizeof(Sh));
    sh = 0;
    refused = 0;
}

#ifdef GC_STRESS_BUILD
/* tests/shared.py: a key that ends in `!dieN` ends the first process to come to point N, as SIGKILL would there. */
static void die_at(Str *id, int point)
{
    if (id->len < 5 || !mem_eq(id->data + id->len - 5, "!die", 4) || id->data[id->len - 1] != '0' + point || sh->died >> point & 1) return;
    sh->died |= 1L << point;
    vo_syscall2(SYS_kill, sys_getpid(), 9);
}
#else
#define die_at(id, point) ((void)0)
#endif

/* Counts one use of id: 0, or the milliseconds until its next use is allowed. */
static long take(Str *id, long count, long window)
{
    union { char bytes[32]; unsigned long w[4]; } h;
    Sha256 c;
    sha256_start(&c);
    sha256_add(&c, (char *)sh->salt, sizeof sh->salt);
    sha256_add(&c, (char *)&count, 8);
    sha256_add(&c, (char *)&window, 8);
    sha256_add(&c, id->data, id->len);
    sha256_end(&c, h.bytes);
    ShEntry *group = sh->e[h.w[2] % SH_GROUPS];
    lock_shared(&sh->lock);
    die_at(id, 1);
    long now = rt_elapsed_ms();
    long until = window > 9223372036854775807L - now ? 9223372036854775807L : now + window;
    long soonest = 9223372036854775807L;
    ShEntry *mine = 0, *spare = 0;
    for (long i = 0; i < SH_WAYS && !mine; i++) {
        ShEntry *e = &group[i];
        if (e->until <= now) spare = spare ? spare : e;
        else if (e->key[0] == h.w[0] && e->key[1] == h.w[1]) mine = e;
        else if (e->until < soonest) soonest = e->until;
    }
    long wait = 0;
    if (mine && mine->used < count) {
        mine->used++;
        die_at(id, 4);
    } else if (mine) {
        wait = mine->until - now;
    } else if (spare) {
        spare->key[0] = h.w[0];
        spare->key[1] = h.w[1];
        spare->used = 1;
        die_at(id, 2);
        __atomic_store_n(&spare->until, until, __ATOMIC_RELEASE);
        die_at(id, 3);
    } else {
        wait = soonest - now;
    }
    unlock_shared(&sh->lock);
    return wait;
}

/* __shared_take(id, count, window_ms) (std.shared only): 0 when the use is counted, else the milliseconds to
 * wait. id is `LENGTH:NAME KEY` without the space; a recording gets the name, never the key. */
long rt_shared_take(Str *id, long count, long window, Node *call)
{
    GC_ROOT(&id);
    long at = 0, n = 0;
    while (id->data[at] != ':') n = n * 10 + (id->data[at++] - '0');
    Str *name = str_new(id->data + at + 1, n);
    GC_ROOT(&name);
    long wait;
    if (rcd_mode == 2) {
        Str *v = rp_take(EVK_SHARED_TAKE, name)->value.s;
        wait = rp_number(v->data, v->len, SH_WINDOW_MAX);
    } else {
        rt_shared_map();
        if (!sh) rt_raise("R0006", str_from_cstr("Out of memory: the system refused the shared memory for limits."), std_user_call(call));
        wait = take(id, count, window);
        if (rcd_mode == 1) rcd_event(EVK_SHARED_TAKE, name, -1, int_to_str(wait), 0);
    }
    GC_UNROOT(2);
    return wait;
}
