/**
 * Streaks: something a child does several planned days in a row. A streak
 * follows a task or chore (every planned day it is done counts) or anything
 * else a grown-up ticks themself ("Stayed in bed all night").
 *
 * - A day the task isn't planned, a rest day, and (with no task) a day nobody
 *   has ticked yet change nothing.
 * - A planned day that went by without it starts the streak again, quietly:
 *   no message, the count is simply back to zero.
 * - A grown-up's own word for a day (streak_marks) wins over the task's record.
 * - Reaching the goal is a win. The stars for it come from a grown-up
 *   (streak_wins), never by themselves. The next day it is done, a new run
 *   starts at one.
 *
 * Nothing here reads React state or the browser: the handheld's day plan
 * (src/lib/dayPlan.ts) is built with it on the server too.
 */
import { repeatEnded } from '@/utils/repeatEnds';
import { isRestDate } from '@/utils/restDays';

export interface Streak {
  id: string;
  child_id: string;
  title: string;
  icon: string | null;
  task_id: string | null;
  goal: number;
  stars: number;
  night: boolean;
  is_active: boolean;
  starts_on: string;
}
export interface StreakMark { streak_id: string; date: string; done: boolean }
export interface StreakWin { streak_id: string; reached_on: string; stars: number }

/** The task fields a streak needs to know which days it is planned. */
export interface StreakTask {
  id: string;
  is_active?: boolean | null;
  is_recurring?: boolean | null;
  recurring_days?: string[] | null;
  excluded_dates?: string[] | null;
  repeat_until?: string | null;
  task_date?: string | null;
}

export type StreakDay = 'done' | 'missed' | 'open' | 'off';

export interface StreakState {
  /** How many in a row now (it stays at the goal until the next run starts). */
  count: number;
  /** The days the goal was reached, oldest first. */
  wins: string[];
  /** Today: done, said "not today", still open, or not a day it counts. */
  today: StreakDay;
}

/** How far back a streak is counted. */
export const STREAK_LOOKBACK_DAYS = 120;

const DAY_NAMES = ['sunday', 'monday', 'tuesday', 'wednesday', 'thursday', 'friday', 'saturday'];
const asUTC = (date: string) => { const [y, m, d] = date.split('-').map(Number); return Date.UTC(y, m - 1, d); };
const dateOf = (ms: number) => new Date(ms).toISOString().slice(0, 10);
export const addDays = (date: string, n: number) => dateOf(asUTC(date) + n * 86400000);
const dayName = (date: string) => DAY_NAMES[new Date(asUTC(date)).getUTCDay()];

/** Is the task on the child's day that date? */
export const plannedOn = (task: StreakTask, date: string) => {
  if (task.is_active === false) return false;
  if (task.is_recurring && task.recurring_days) {
    return task.recurring_days.includes(dayName(date)) && !task.excluded_dates?.includes(date) && !repeatEnded(task, date);
  }
  return !!task.task_date && task.task_date === date;
};

/** The first day a streak is counted from, as seen today. */
export const streakSince = (streak: Pick<Streak, 'starts_on'>, today: string) => {
  const floor = addDays(today, -STREAK_LOOKBACK_DAYS);
  return streak.starts_on > floor ? streak.starts_on : floor;
};

export interface StreakInput {
  streak: Streak;
  /** The task it follows, if it still exists. */
  task?: StreakTask | null;
  /** The dates (Pacific "YYYY-MM-DD") that task was done. */
  doneDates?: Set<string>;
  /** This streak's marks. */
  marks: StreakMark[];
  today: string;
  /** For rest days, which never count. */
  child?: Parameters<typeof isRestDate>[0];
}

export function streakState({ streak, task, doneDates, marks, today, child }: StreakInput): StreakState {
  const markOn = new Map(marks.filter(m => m.streak_id === streak.id).map(m => [m.date, m.done]));
  const dayResult = (date: string): StreakDay => {
    const mark = markOn.get(date);
    if (mark !== undefined) return mark ? 'done' : 'missed';
    if (!task || isRestDate(child, date) || !plannedOn(task, date)) return date === today && !task ? 'open' : 'off';
    if (doneDates?.has(date)) return 'done';
    return date < today ? 'missed' : 'open';
  };
  let count = 0;
  const wins: string[] = [];
  for (let date = streakSince(streak, today); date <= today; date = addDays(date, 1)) {
    const result = dayResult(date);
    if (result === 'done') {
      if (count >= streak.goal) count = 0;   // the run before reached its goal: a new one starts
      count++;
      if (count === streak.goal) wins.push(date);
    } else if (result === 'missed') {
      count = 0;
    }
  }
  return { count, wins, today: dayResult(today) };
}

/** A streak as the handheld's day plan carries it (device/docs/day-plan.md). */
export interface PlanStreak { id: string; title: string; icon: string; goal: number; count: number; prize: number; night: boolean }

export interface StreakRows {
  streaks: Streak[];
  marks: StreakMark[];
  /** Completions of the tasks streaks follow, since the lookback: task id and date. */
  completions: { task_id: string; date: string }[];
}

/** Every active streak's state today. */
export function streakStates<T extends StreakTask>(rows: StreakRows, tasks: T[], today: string, child?: StreakInput['child']) {
  return rows.streaks.filter(s => s.is_active).map(streak => {
    const task = streak.task_id ? tasks.find(t => t.id === streak.task_id) ?? null : null;
    const doneDates = new Set(rows.completions.filter(c => c.task_id === streak.task_id).map(c => c.date));
    return { streak, task, state: streakState({ streak, task, doneDates, marks: rows.marks, today, child }) };
  });
}

/** The streaks for the handheld's day plan: an active streak's count today, with its picture. */
export function planStreaks(rows: StreakRows | undefined, tasks: (StreakTask & { name?: string; icon?: string | null })[], today: string, child: StreakInput['child'], iconFor: (name: string, icon?: string | null) => string): PlanStreak[] {
  if (!rows?.streaks.length) return [];
  return streakStates(rows, tasks, today, child).map(({ streak, task, state }) => ({
    id: streak.id,
    title: streak.title,
    icon: streak.icon || (task ? iconFor(task.name ?? streak.title, task.icon) : streak.night ? 'bed' : 'star'),
    goal: streak.goal,
    count: state.count,
    prize: 0,
    night: streak.night,
  }));
}

/** The words for a streak's days: "nights" for a night streak. */
export const streakUnit = (streak: Pick<Streak, 'night'>, n: number) => streak.night ? (n === 1 ? 'night' : 'nights') : (n === 1 ? 'day' : 'days');
