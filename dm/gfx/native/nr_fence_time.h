// The GPU's time of a submission sent in several parts (nr_core.c nr_sub_split, nr_pre_uploaded), where it comes from fences (gputime_mode 2: Mali, PowerVR)
//   Until 12-31 only the last part had a fence of its own, and its time was counted from its own hand-over: what the GPU did for the parts before it was in no number.
//   The automatic resolution, the clocks' target and the log took the GPU for faster than it is. Now every part has a fence. A part is timed as a whole submission
//   always was, from the later of its hand-over and the end of what ran before it, and the parts are added up: the GPU's work, without the gaps in which it waited for
//   the CPU to record the next part, as the timestamps count it. (From the first hand-over to the last end those gaps would count as work too: a phone held up by
//   its CPU would lose resolution for nothing.) A part no fence was free for leaves its hand-over to the next one: then a gap may be counted in, but no work is left out
// Pure. Tests: tests/t_fence_time.c (made-up times), tests/t_gpu_parts.sh (the real thing on lavapipe)
#pragma once
#include <stdint.h>
typedef struct { uint32_t sub; int last; uint64_t frame, handed; } ft_part;   // sub: which submission (g_nr_subgen); last: nothing of it comes after
// The sending side: the first hand-over of the open submission that no fence has covered yet
typedef struct { uint32_t sub; uint64_t t; } ft_open;
static inline void ft_unseen(ft_open *o, uint32_t sub, uint64_t t) { if (o->sub != sub || !o->t) { o->sub = sub; o->t = t; } }
static inline ft_part ft_handed(ft_open *o, uint32_t sub, uint64_t frame, uint64_t t, int last) {
    ft_part p = { sub, last, frame, o->sub == sub && o->t ? o->t : t }; o->t = 0; return p;
}
// The waiting side: a part's end seen (good 0: its fence failed). Its own time, ms (0: none to count); *whole: the submission's once its last part is through, else -1
typedef struct { uint32_t sub; int bad; uint64_t end; double ms; } ft_sum;
static inline double ft_end(ft_sum *s, const ft_part *p, uint64_t done, int good, double *whole) {
    uint64_t from = s->end > p->handed ? s->end : p->handed; double ms = done > from ? (double)(done - from) / 1e6 : 0; s->end = done;
    if (s->sub != p->sub) { s->sub = p->sub; s->ms = 0; s->bad = 0; }
    if (!good || ms >= 10000) { s->bad = 1; ms = 0; }
    s->ms += ms; *whole = p->last && !s->bad && s->ms > 0 ? s->ms : -1; return ms;
}
