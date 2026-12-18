/**
 * One line that says what a child's day is doing right now, for the parent's
 * dashboard: "Homework now", "Waiting to start Homework", "Running late on
 * Homework", "Free time until 4:30 pm", "Not up yet", "Asleep".
 *
 * It reads the day the same way the MyToki's plan does (lib/dayPlan): today's
 * schedule with a late morning, "next now" pulls, added minutes and given free
 * time applied (utils/liveDay), then the Start taps on top (runWindows).
 */
import type { TaskRow } from '@/utils/todaysSchedule';
import {
  applyFreeTime, applyLateMorning, applyMoreTime, applyNextNow, applyRunWindows, freeWindows, isFixedRow,
  moreTimeByTask, morningOf, morningUp, runWindows, startsByTask, toMin,
  type FreeTimeGrant, type TaskStart, type TimeAdd,
} from '@/utils/liveDay';
import { displayStart, eventPhase } from '@/utils/eventWindow';
import { formatTime12 } from '@/utils/formatTime';

export type ChildStatusKind = 'rest' | 'asleep' | 'not_up' | 'free_given' | 'waiting' | 'late' | 'getting_ready' | 'now' | 'free' | 'none';

export interface ChildStatus {
  kind: ChildStatusKind;
  /** The line itself, e.g. "Homework now". */
  line: string;
  /** What comes next today, e.g. "Dinner at 6:00pm". */
  next?: string;
}

export interface ChildStatusInput {
  /** Today's timed rows (buildTodaysSchedule) with isCompleted set. */
  schedule: (TaskRow & { event_start?: string | null })[];
  restDay: boolean;
  /** Today's Start taps and "next now" pulls (task_sessions). */
  starts?: TaskStart[];
  freeTime?: FreeTimeGrant[];
  moreTime?: TimeAdd[];
  /** Minute of the day each finished task was done (for a late morning). */
  doneAt?: Map<string, number>;
  /** Pacific date "yyyy-MM-dd" and minute of the day. */
  today: string;
  nowMin: number;
}

const clock = (min: number) =>
  formatTime12(`${String(Math.floor(min / 60) % 24).padStart(2, '0')}:${String(min % 60).padStart(2, '0')}`);

export function childStatus({ schedule: planned, restDay, starts = [], freeTime = [], moreTime = [], doneAt, today, nowMin }: ChildStatusInput): ChildStatus {
  if (restDay) return { kind: 'rest', line: 'Rest day' };

  const marks = startsByTask(starts);
  const wakeId = morningOf(planned)?.wake.id;
  const up = wakeId ? marks.get(wakeId)?.minute : undefined;
  const wakeDone = wakeId ? doneAt?.get(wakeId) : undefined;
  const windows = freeWindows(freeTime, today);
  const laidOut = applyFreeTime(
    applyMoreTime(applyNextNow(applyLateMorning(planned, up, wakeDone ?? null), marks), moreTimeByTask(moreTime, today)),
    windows,
  );
  const runs = runWindows(laidOut, marks, nowMin);
  const rows = applyRunWindows(laidOut, runs)
    .filter(t => t.type !== 'floating' && t.scheduled_time && t.scheduled_time.toString().trim() !== '')
    .map(t => ({ row: t, start: toMin(t.scheduled_time), end: toMin(t.scheduled_time) + (t.duration ?? 30) }))
    .sort((a, b) => a.start - b.start);

  // What comes next: the first thing still to do that starts after now.
  const upcoming = rows.find(r => r.start > nowMin && !r.row.isCompleted);
  const next = upcoming ? `${upcoming.row.name} at ${formatTime12(displayStart(upcoming.row) ?? upcoming.row.scheduled_time!)}` : undefined;
  const say = (kind: ChildStatusKind, line: string): ChildStatus => ({ kind, line, next });

  if (rows.length === 0) return say('none', 'Nothing planned today');

  const wake = rows.find(r => r.row.name === 'Wake Up');
  const bedtime = rows.find(r => r.row.name === 'Bedtime');
  if (wake && nowMin < wake.start) return say('asleep', 'Asleep');
  if (bedtime && nowMin >= bedtime.end) return { kind: 'asleep', line: 'Asleep' };

  // Free time a grown-up gave comes before everything else that is on.
  const given = windows.find(w => nowMin >= w.start && nowMin < w.end);
  if (given) return say('free_given', `Free time until ${clock(given.end)}`);

  // The morning waits for them: Wake Up has not been pressed yet.
  if (morningUp(planned, marks, nowMin).waiting) return say('not_up', 'Not up yet');

  // A task that needs their Start tap and has not had it.
  const waiting = rows.find(r => !r.row.isCompleted && runs.get(r.row.id)?.waiting);
  if (waiting) return say('waiting', `Waiting to start ${waiting.row.name}`);

  // A must-finish task whose time is up and that is not done: the day waits on it.
  const late = rows.find(r => r.row.is_important && !r.row.isCompleted && !r.row.is_event && !isFixedRow(r.row) && r.end <= nowMin);
  if (late) return say('late', `Running late on ${late.row.name}`);

  const current = [...rows].reverse().find(r => !r.row.isCompleted && r.start <= nowMin && nowMin < r.end);
  if (current) {
    if (eventPhase(current.row, nowMin) === 'prep') return say('getting_ready', `Getting ready for ${current.row.name}`);
    return say('now', `${current.row.name} now`);
  }

  if (!upcoming) return { kind: 'free', line: 'Done for today' };
  return say('free', 'Free time');
}

/** "MyToki seen 2 min ago" from a device's last_seen_at; null when there is nothing to say. */
export function seenAgo(lastSeenAt: string | null | undefined, now = Date.now()): string | null {
  if (!lastSeenAt) return null;
  const then = new Date(lastSeenAt).getTime();
  if (!Number.isFinite(then)) return null;
  const min = Math.max(0, Math.floor((now - then) / 60000));
  if (min < 1) return 'MyToki seen just now';
  if (min < 60) return `MyToki seen ${min} min ago`;
  const hours = Math.floor(min / 60);
  if (hours < 24) return `MyToki seen ${hours} h ago`;
  const days = Math.floor(hours / 24);
  return days === 1 ? 'MyToki seen yesterday' : `MyToki seen ${days} days ago`;
}
