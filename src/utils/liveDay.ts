/**
 * How the child's day follows what they actually do. Three things, all
 * recorded as task_sessions rows (kind 'next_now' or 'start') so they
 * survive a reload and reach every screen:
 *
 * - Finished early and chose "next now": the next task that can move
 *   (regular / flexible, not a meal, event, bedtime or set-time task) is
 *   pulled forward to that moment, and the flexible tasks behind it move up
 *   with it until the next set-time thing. The minutes saved pile up as free
 *   time right before that set-time thing (they are simply the gap left).
 *
 * - A task that "needs a Start tap" waits on the screen; its timer only runs
 *   from the press. While it waits the clock still runs, so the wait counts
 *   like running late: the full length still has to fit after now, and the
 *   reserve is eaten in the usual order (free time, then skip-if-needed, then
 *   shorten-if-needed). Once started, the full length runs from that moment;
 *   a meal or event in the way pauses it and it carries on after. Nothing
 *   moves past bedtime: whatever no longer fits is "didn't get to it".
 *
 * - A grown-up gives free time "right now" (free_time_grants rows): the
 *   task that was on pauses and carries on after it, and the movable tasks
 *   behind move later until a gap or a set-time thing takes up the slack
 *   (applyFreeTime). The handheld gets the moved times in its day plan.
 *
 * - The morning starts when the child does (applyLateMorning): Wake Up waits
 *   for "I'm up" (a task_sessions row on the Wake Up task). From that minute
 *   Wake Up, breakfast and whatever else comes before School are laid out and
 *   fitted in before it.
 *
 * - A grown-up adds minutes to a task (task_time_adds rows, applyMoreTime):
 *   the task gets longer today, the movable tasks behind it move later, and
 *   School, events and bedtime hold. The handheld gets the moved times.
 *
 * The device (device/app/logic.c) carries the same rules on its own clock.
 */
import type { TaskRow } from '@/utils/todaysSchedule';
import { isSystemTaskName } from '@/utils/systemTasks';
import { isBedtimeRoutine } from '@/utils/dayTies';
import { clampScheduleOverlaps } from '@/utils/scheduleOverlap';
import { toPSTDateString } from '@/utils/pstDate';

export interface TaskStart {
  task_id: string;
  /** ISO timestamp of the press. */
  started_at: string;
  /** 'start' (pressed Start on a waiting task) or 'next_now' (pulled forward after an early finish). */
  kind: 'start' | 'next_now' | string;
}

export interface StartMark { minute: number; kind: TaskStart['kind'] }

/** A task's real window today once the child has started it (or is still to). */
export interface RunWindow {
  taskId: string;
  /** Where the plan put it (minutes of the day). */
  plannedStart: number;
  plannedEnd: number;
  /** When its clock started (or will, if pressed right now). */
  runStart: number;
  /** When it ends, pauses included, capped at bedtime. */
  effEnd: number;
  /** Still waiting for the Start tap. */
  waiting: boolean;
  /** Started (a session row exists). */
  started: boolean;
  /** Meals and events it stops for; it carries on after each. */
  pauses: { start: number; end: number; taskId: string }[];
}

export type LiveRow = TaskRow & {
  /** The length the parent set, when `duration` has grown to hold a wait or a pause. */
  planned_duration?: number;
  /** Swallowed by a started task that ran long: never became current. */
  missed?: boolean;
};

export const toMin = (hhmm?: string | null) => {
  if (!hhmm) return Number.NaN;
  const [h, m] = hhmm.slice(0, 5).split(':').map(Number);
  return h * 60 + m;
};
export const hhmm = (m: number) => `${String(Math.floor(m / 60) % 24).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`;

/** Minute of the (Pacific) day a timestamp falls on. */
export const minuteOfDay = (iso: string) => {
  const d = new Date(new Date(iso).toLocaleString('en-US', { timeZone: 'America/Los_Angeles' }));
  return d.getHours() * 60 + d.getMinutes();
};

/** Rows that hold their time whatever happens: meals, wake-up, bedtime, school, events, set-time tasks. */
export const isFixedRow = (t: { type?: string; is_event?: boolean | null; name: string }) =>
  t.type === 'scheduled' || !!t.is_event || isSystemTaskName(t.name);

const timed = (t: { scheduled_time?: string | null; duration?: number | null; type?: string }) =>
  !!t.scheduled_time && t.scheduled_time.toString().trim() !== '' && (t.duration ?? 0) > 0 && t.type !== 'floating';

/** What the morning never moves, and has to be over by: School, an event, lunch, dinner, the bedtime routine, bedtime. */
const holdsMorning = (t: { is_event?: boolean | null; name: string }) =>
  !!t.is_event || isBedtimeRoutine(t.name) || (isSystemTaskName(t.name) && t.name !== 'Breakfast' && t.name !== 'Wake Up');

/** The morning: the Wake Up row, the rows behind it up to the first thing that holds its time, and when that starts. */
export function morningOf<T extends TaskRow>(schedule: T[]): { wake: T; rows: T[]; until: number } | null {
  const rows = schedule.filter(timed).sort((a, b) => toMin(a.scheduled_time) - toMin(b.scheduled_time));
  const w = rows.findIndex(r => r.name === 'Wake Up');
  if (w < 0) return null;
  const hold = rows.findIndex((r, i) => i > w && holdsMorning(r));
  return { wake: rows[w], rows: rows.slice(w, hold < 0 ? rows.length : hold), until: hold < 0 ? 24 * 60 : toMin(rows[hold].scheduled_time) };
}

const MORNING_LEAST = 5;

/**
 * The morning starts when the child does (device/app/logic.c logic_morning).
 * `up` is the minute they got up, or the minute now while the day still waits
 * for them. Wake Up starts then; each row behind it starts no sooner than the
 * one in front ends, so free time goes first; and when that no longer fits
 * before School (or whatever else holds its time), every row gets shorter by
 * the same share, none under 5 minutes while that fits. Up on time, or too
 * late for any of it: the plan's own times. Once Wake Up is done (`wakeDone`,
 * the minute), what is left of the morning runs from then.
 */
export function applyLateMorning<T extends TaskRow>(schedule: T[], gotUp: number | null | undefined, wakeDone?: number | null): T[] {
  const m = gotUp == null ? null : morningOf(schedule);
  if (!m || gotUp == null || gotUp <= toMin(m.wake.scheduled_time) || gotUp >= m.until) return schedule;
  const up = m.wake.isCompleted && wakeDone != null ? Math.max(gotUp, wakeDone) : gotUp;
  // (a done Wake Up runs until then, so the wait before it doesn't read as free time)
  const wakeStart = toMin(m.wake.scheduled_time);
  const stretch = m.wake.isCompleted && up > wakeStart + (m.wake.duration ?? 0) ? Math.min(up, m.until) - wakeStart : null;
  if (stretch != null) schedule = schedule.map(r => r.id === m.wake.id ? { ...r, duration: stretch } : r);
  if (up >= m.until) return schedule;
  const todo = m.rows.filter(r => !r.isCompleted);
  if (!todo.length) return schedule;
  let len = todo.map(r => r.duration ?? 0);
  const total = len.reduce((a, b) => a + b, 0);
  const packedEnd = todo.reduce((cursor, r, k) => Math.max(cursor, toMin(r.scheduled_time)) + len[k], up);
  if (packedEnd > m.until) {
    const room = m.until - up;
    if (room < todo.length) return schedule;
    let least = MORNING_LEAST;
    if (len.reduce((a, d) => a + Math.min(d, least), 0) > room) least = 1;
    const give = len.map(d => Math.max(Math.min(d, least), Math.floor(d * room / total)));
    let sum = give.reduce((a, b) => a + b, 0);
    while (sum > room) for (let k = give.length - 1; k >= 0 && sum > room; k--) if (give[k] > Math.min(len[k], least)) { give[k]--; sum--; }
    while (sum < room) {
      const before = sum;
      for (let k = 0; k < give.length && sum < room; k++) if (give[k] < len[k]) { give[k]++; sum++; }
      if (sum === before) break;
    }
    len = give;
  }
  const moved = new Map<string, { start: number; duration: number }>();
  let cursor = up;
  todo.forEach((r, k) => {
    const start = Math.max(cursor, toMin(r.scheduled_time));
    moved.set(r.id, { start, duration: len[k] });
    cursor = start + len[k];
  });
  return schedule.map(r => {
    const to = moved.get(r.id);
    return to ? { ...r, scheduled_time: hhmm(to.start), duration: to.duration } : r;
  });
}

/**
 * The minute the morning runs from: when the child got up (the first
 * task_sessions row on Wake Up), or now while the day still waits for them
 * (`waiting`), or null when there is nothing to move.
 */
export function morningUp(schedule: TaskRow[], starts: Map<string, StartMark>, nowMin: number): { up: number | null; waiting: boolean } {
  const m = morningOf(schedule);
  if (!m) return { up: null, waiting: false };
  const mark = starts.get(m.wake.id);
  if (mark) return { up: mark.minute, waiting: false };
  const waiting = !m.wake.isCompleted && nowMin > toMin(m.wake.scheduled_time) && nowMin < m.until;
  return { up: waiting ? nowMin : null, waiting };
}

/** The earliest start today per task. */
export function startsByTask(starts: TaskStart[]): Map<string, StartMark> {
  const out = new Map<string, StartMark>();
  [...starts].sort((a, b) => a.started_at.localeCompare(b.started_at)).forEach(s => {
    if (!out.has(s.task_id)) out.set(s.task_id, { minute: minuteOfDay(s.started_at), kind: s.kind });
  });
  return out;
}

/** Can this task be pulled forward to "now" after an early finish? */
export const canPullForward = (t: TaskRow, starts: Map<string, StartMark>) =>
  timed(t) && !isFixedRow(t) && !t.isCompleted && !starts.has(t.id);

/**
 * "Next now": every pulled task moves to the minute it was pulled to, and
 * the movable tasks behind it move up by the same amount (never before the
 * one in front ends), stopping at the first set-time thing.
 */
export function applyNextNow<T extends TaskRow>(schedule: T[], starts: Map<string, StartMark>): T[] {
  const rows = schedule.map(r => ({ ...r }));
  // In the morning breakfast and set-time tasks can be pulled too: Done on Wake Up starts breakfast.
  const morning = new Set((morningOf(rows)?.rows ?? []).slice(1).map(r => r.id));
  const pulls = [...starts.entries()].filter(([, s]) => s.kind === 'next_now').sort((a, b) => a[1].minute - b[1].minute);
  for (const [taskId, s] of pulls) {
    const idx = rows.findIndex(r => r.id === taskId);
    if (idx < 0) continue;
    const row = rows[idx];
    if (!timed(row) || row.is_event || (isFixedRow(row) && !morning.has(row.id))) continue;
    const from = toMin(row.scheduled_time);
    if (s.minute >= from) continue;
    let delta = from - s.minute;
    row.scheduled_time = hhmm(s.minute);
    let prevEnd = s.minute + (row.duration ?? 0);
    for (let j = idx + 1; j < rows.length; j++) {
      const r = rows[j];
      if (!timed(r)) continue;
      if (isFixedRow(r) && !morning.has(r.id)) break;
      if (r.isCompleted) continue;
      // A task the child already started stays where it is; the chain ends there.
      if (starts.has(r.id)) break;
      const start = toMin(r.scheduled_time);
      const next = Math.max(start - delta, prevEnd);
      if (next >= start) break;
      r.scheduled_time = hhmm(next);
      delta = start - next;
      prevEnd = next + (r.duration ?? 0);
    }
    rows.sort((a, b) => {
      const ta = timed(a) ? toMin(a.scheduled_time) : Number.POSITIVE_INFINITY;
      const tb = timed(b) ? toMin(b.scheduled_time) : Number.POSITIVE_INFINITY;
      return ta - tb || (a.sort_order ?? 0) - (b.sort_order ?? 0);
    });
  }
  return rows;
}

/** Free time a grown-up gave "right now" (free_time_grants). */
export interface FreeTimeGrant { id: string; minutes: number; starts_at: string }
export interface FreeWindow { id: string; start: number; end: number }

/** Today's free time from grown-ups, as minutes of the day, earliest first. */
export const freeWindows = (grants: FreeTimeGrant[], today: string): FreeWindow[] => grants
  .filter(g => g.minutes > 0 && toPSTDateString(g.starts_at) === today)
  .map(g => { const start = minuteOfDay(g.starts_at); return { id: g.id, start, end: Math.min(24 * 60, start + g.minutes) }; })
  .sort((a, b) => a.start - b.start);

/** What free time never moves: a real appointment, school, bedtime. */
const staysPut = (t: { is_event?: boolean | null; name: string }) => !!t.is_event || t.name === 'School' || t.name === 'Bedtime';

/**
 * Free time a grown-up gave ("play time at any time"): its whole window is
 * kept clear. The task that was on when it began pauses and what's left of
 * it runs right after; whatever would have started inside it (a meal or a
 * set-time task too) moves to after it; the movable tasks behind move later
 * only as far as they must (a gap takes up the slack), and set-time things
 * after it hold their time. A task that would start inside one of those, or
 * run into one when it keeps its whole length (late policy other than
 * "shorten"), moves past it; one set to shorten is cut short
 * (clampScheduleOverlaps). Events, school and bedtime never move; nothing
 * moves past bedtime, and nothing done moves.
 */
export function applyFreeTime<T extends TaskRow>(schedule: T[], windows: FreeWindow[]): T[] {
  if (!windows.length) return schedule;
  const rows = schedule.map(r => ({ ...r }));
  for (const w of windows) makeRoom(rows, w);
  return sortedAndClamped(rows);
}

const sortedAndClamped = <T extends TaskRow>(rows: T[]) => {
  const sorted = rows.sort((a, b) => {
    const ta = timed(a) ? toMin(a.scheduled_time) : Number.POSITIVE_INFINITY;
    const tb = timed(b) ? toMin(b.scheduled_time) : Number.POSITIVE_INFINITY;
    return ta - tb || (a.sort_order ?? 0) - (b.sort_order ?? 0);
  });
  return clampScheduleOverlaps(sorted) as T[];
};

const bedtimeOf = (rows: TaskRow[]) => {
  const row = rows.find(r => r.name === 'Bedtime' && timed(r));
  return row ? toMin(row.scheduled_time) : 24 * 60;
};

/** Keeps a window of the day clear (the rows are moved in place); `owner` is the task the window belongs to, if any. */
function makeRoom<T extends TaskRow>(rows: T[], w: { start: number; end: number }, owner?: string) {
  const byStart = () => rows.filter(r => timed(r)).sort((a, b) => toMin(a.scheduled_time) - toMin(b.scheduled_time));
  const bedtime = bedtimeOf(rows);
  {
    // what keeps its place: set-time things after the window, and what never moves
    const holds = byStart().filter(r => (isFixedRow(r) && toMin(r.scheduled_time) >= w.end) || staysPut(r))
      .map(r => ({ start: toMin(r.scheduled_time), end: toMin(r.scheduled_time) + (r.duration ?? 0) }));
    let prevEnd = w.end;
    const place = (r: T) => {
      const dur = r.duration ?? 0, whole = r.late_policy !== 'shorten';
      let start = prevEnd;
      for (let moved = true; moved; ) {
        moved = false;
        for (const h of holds) {
          const inside = start >= h.start && start < h.end, runsInto = whole && start < h.start && start + dur > h.start;
          if ((inside || runsInto) && h.end < bedtime) { start = h.end; moved = true; }
        }
      }
      r.scheduled_time = hhmm(start);
      prevEnd = start + dur;
    };
    for (const r of byStart()) {
      if (r.isCompleted || staysPut(r) || r.id === owner) continue;
      const start = toMin(r.scheduled_time), end = start + (r.duration ?? 0);
      if (end <= w.start) continue;   // over before the free time began
      if (start < w.start) {          // on when it began: it pauses, and the rest runs after
        r.duration = end - w.start;
        place(r);
        continue;
      }
      if (start < w.end) { place(r); continue; }   // would have started inside it: after it
      if (isFixedRow(r)) continue;    // a set-time thing after it holds its time
      if (start >= prevEnd) break;    // the slack is taken up: the rest stay
      place(r);
    }
  }
}

/** Minutes a grown-up added to a task for one day (task_time_adds). */
export interface TimeAdd { id: string; task_id: string; minutes: number; date: string }

/** Today's added minutes per task. */
export const moreTimeByTask = (adds: TimeAdd[], today: string) => {
  const out = new Map<string, number>();
  adds.filter(a => a.date === today && a.minutes > 0).forEach(a => out.set(a.task_id, (out.get(a.task_id) ?? 0) + a.minutes));
  return out;
};

/**
 * "More time" from a grown-up (any row but Bedtime): the task runs that much longer today, and the
 * minutes after its usual end are kept clear the way given free time is.
 * What would have started in them moves to after (a meal or set-time task
 * too), the movable tasks behind move later only as far as they must, and
 * events, School and bedtime hold: a task that reaches one of those ends
 * there. Nothing runs past bedtime, and a task already done is left alone.
 */
export function applyMoreTime<T extends TaskRow>(schedule: T[], adds: Map<string, number>): T[] {
  if (!adds.size) return schedule;
  const rows = schedule.map(r => ({ ...r }));
  const bedtime = bedtimeOf(rows);
  const targets = rows.filter(r => timed(r) && adds.has(r.id) && !r.isCompleted && r.name !== 'Bedtime')
    .sort((a, b) => toMin(a.scheduled_time) - toMin(b.scheduled_time));
  if (!targets.length) return schedule;
  for (const t of targets) {
    const start = toMin(t.scheduled_time), oldEnd = start + (t.duration ?? 0);
    const end = Math.min(Math.max(bedtime, oldEnd), oldEnd + (adds.get(t.id) ?? 0));
    if (end <= oldEnd) continue;
    t.duration = end - start;
    makeRoom(rows, { start: oldEnd, end }, t.id);
  }
  return sortedAndClamped(rows);
}

/**
 * The real windows of today's "needs a Start" tasks (and of any task the
 * child started): from the press (or from now, while it waits) for the full
 * length, stopping for meals and events, never past bedtime.
 */
export function runWindows(schedule: TaskRow[], starts: Map<string, StartMark>, nowMin: number): Map<string, RunWindow> {
  const out = new Map<string, RunWindow>();
  const rows = schedule.filter(timed);
  const bedtime = rows.find(r => r.name === 'Bedtime');
  const cap = Math.min(24 * 60, bedtime ? toMin(bedtime.scheduled_time) : 24 * 60);
  const fixed = rows.filter(r => isFixedRow(r) && r.name !== 'Bedtime' && r.name !== 'Wake Up')
    .map(r => ({ id: r.id, start: toMin(r.scheduled_time), end: toMin(r.scheduled_time) + (r.duration ?? 0) }))
    .sort((a, b) => a.start - b.start);
  for (const row of rows) {
    if (isFixedRow(row) && !row.needs_start) continue;
    const mark = starts.get(row.id);
    const needsStart = !!row.needs_start;
    if (!needsStart && !mark) continue;
    if (row.isCompleted && !mark) continue;
    let plannedStart = toMin(row.scheduled_time);
    const dur = row.duration ?? 0;
    let runStart: number;
    let waiting = false;
    if (mark) {
      runStart = mark.minute;
      if (runStart < plannedStart) plannedStart = runStart;
    } else if (nowMin > plannedStart) {
      runStart = nowMin;
      waiting = true;
    } else {
      continue; // not due yet: it sits where the plan put it
    }
    let end = runStart + dur;
    const pauses: RunWindow['pauses'] = [];
    for (const f of fixed) {
      if (f.id === row.id || f.end <= runStart || f.start >= end) continue;
      const from = Math.max(f.start, runStart);
      end += f.end - from;
      pauses.push({ start: from, end: f.end, taskId: f.id });
    }
    const effEnd = Math.max(Math.min(end, cap), plannedStart);
    out.set(row.id, { taskId: row.id, plannedStart, plannedEnd: plannedStart + dur, runStart, effEnd, waiting, started: !!mark, pauses });
  }
  return out;
}

/** The schedule with each started or waiting task stretched to its real window. */
export function applyRunWindows<T extends TaskRow>(schedule: T[], windows: Map<string, RunWindow>): (T & LiveRow)[] {
  return schedule.map(row => {
    const w = windows.get(row.id);
    if (!w) return row;
    const eff = w.effEnd - w.plannedStart;
    if (eff <= (row.duration ?? 0) && hhmm(w.plannedStart) === row.scheduled_time?.slice(0, 5)) return row;
    return { ...row, scheduled_time: hhmm(w.plannedStart), duration: Math.max(eff, 0), planned_duration: row.duration ?? 0 };
  });
}

/**
 * Tasks a started (or waiting) task ran over completely: not forced, not
 * nagged, just "didn't get to it" in the list. Must-finish tasks are not
 * marked: they stay in play as "other things to finish".
 */
export function markMissed<T extends LiveRow>(schedule: T[], windows: Map<string, RunWindow>): T[] {
  const covers = [...windows.values()].filter(w => !schedule.find(r => r.id === w.taskId)?.isCompleted);
  if (!covers.length) return schedule;
  return schedule.map(row => {
    if (!timed(row) || row.isCompleted || row.is_important || isFixedRow(row) || windows.has(row.id)) return row;
    const start = toMin(row.scheduled_time);
    const end = start + (row.duration ?? 0);
    const swallowed = covers.some(w => w.runStart <= start && end <= w.effEnd && w.effEnd > w.plannedEnd);
    return swallowed ? { ...row, missed: true } : row;
  });
}

/** Seconds of running time left on a started task (pauses don't count), negative once over. */
export function runningRemaining(w: RunWindow, nowSec: number) {
  const dur = (w.plannedEnd - w.plannedStart) * 60;
  const pausedSoFar = w.pauses.reduce((sum, p) => sum + Math.max(0, Math.min(nowSec, p.end * 60) - p.start * 60), 0);
  return dur - (nowSec - w.runStart * 60 - pausedSoFar);
}

/** The meal or event the task is paused for right now, if any. */
export const pausedBy = (w: RunWindow | undefined, nowMin: number) =>
  w?.pauses.find(p => nowMin >= p.start && nowMin < p.end)?.taskId ?? null;

/** "16:10" for a waiting task: since when. */
export const waitingSince = (w: RunWindow) => hhmm(w.plannedStart);
