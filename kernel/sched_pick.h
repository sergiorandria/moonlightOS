/* sched_pick.h - round-robin pick decision, pure model.
 *
 * Mirrors the Isabelle V2_A scheduler (sched_cands/sched_after/sched_pick:
 * Min of Runnable indices strictly after cur, else Min of all Runnable).
 * The offset loop below is the C form of that set definition; V2_A checks
 * the equivalence exhaustively for lengths <= 4 by eval (pick_rot_agrees),
 * and tests/test_sched_pick.c checks this header exhaustively for n <= 5
 * plus randomized n = 20 against an independent set-semantics reference.
 */
#ifndef V2_SCHED_PICK_H
#define V2_SCHED_PICK_H

/* First runnable index strictly after cur_tid, wrapping (cur_tid itself is
 * eligible after a full rotation, matching Min-of-candidates fallback).
 * -1 when none runnable or arguments invalid (fail closed). */
static inline int v2_sched_pick(const unsigned char *runnable, int n, int cur_tid)
{
    int offset;
    if (!runnable || n <= 0 || cur_tid < 0 || cur_tid >= n)
        return -1;
    for (offset = 1; offset <= n; offset++) /* bound: n */
    {
        int i = (cur_tid + offset) % n;
        if (runnable[i])
            return i;
    }
    return -1;
}

#endif /* V2_SCHED_PICK_H */
