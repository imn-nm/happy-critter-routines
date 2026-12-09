/**
 * Streaks on the child's page: something done several planned days in a row. A streak follows a
 * task or chore, or anything else a grown-up ticks themself ("Stayed in bed all night"). A missed
 * planned day starts it again, quietly. At the goal MyToki cheers and the grown-up is offered the
 * stars to give with one tap: stars never come by themselves (utils/streaks).
 */
import { useMemo, useState } from "react";
import { Flame, Plus, Star, Trash2 } from "lucide-react";
import { toast } from "sonner";
import { Dialog, DialogContent, DialogDescription, DialogTitle } from "@/components/ui/dialog";
import { useStreaks } from "@/hooks/useStreaks";
import { sendParentNote } from "@/hooks/useParentNotes";
import type { Child } from "@/hooks/useChildren";
import type { Task } from "@/hooks/useTasks";
import { getPSTDateString } from "@/utils/pstDate";
import { streakStates, streakUnit } from "@/utils/streaks";
import { cn } from "@/lib/utils";

interface Props {
  child: Child;
  tasks: Task[];
  /** Gives stars (the atomic +/- on the balance). */
  onGiveStars: (stars: number) => Promise<unknown>;
}

const GOALS = [3, 5, 7];

const StreaksCard = ({ child, tasks, onGiveStars }: Props) => {
  const { rows, wins, loading, create, remove, mark, noteWin } = useStreaks(child.id);
  const today = getPSTDateString();
  const states = useMemo(() => streakStates(rows, tasks, today, child), [rows, tasks, today, child]);

  const [open, setOpen] = useState(false);
  const [busy, setBusy] = useState(false);
  const [title, setTitle] = useState("");
  const [taskId, setTaskId] = useState("");
  const [goal, setGoal] = useState(5);
  const [stars, setStars] = useState(5);
  const [night, setNight] = useState(false);

  // What a streak can follow: the tasks and chores that repeat.
  const followable = useMemo(() => tasks
    .filter(t => t.is_active !== false && t.is_recurring && !t.is_event && !["Wake Up", "School", "Bedtime"].includes(t.name))
    .sort((a, b) => a.name.localeCompare(b.name)), [tasks]);

  const run = async (work: () => Promise<void>, failed: string) => {
    setBusy(true);
    try { await work(); } catch (e) { console.error(e); toast.error(failed); } finally { setBusy(false); }
  };

  const save = () => run(async () => {
    const task = followable.find(t => t.id === taskId);
    const name = (title.trim() || task?.name || "").slice(0, 40);
    if (!name) { toast.error("Give the streak a name"); return; }
    await create({ title: name, task_id: task?.id ?? null, goal, stars, night });
    toast.success(`${name} streak started`);
    setOpen(false);
    setTitle(""); setTaskId(""); setGoal(5); setStars(5); setNight(false);
  }, "Couldn't save the streak. Try again.");

  if (loading) return null;

  return (
    <section className="flex flex-col gap-sp-2" aria-label="Streaks">
      <div className="flex items-center gap-sp-3">
        <h2 className="flex-1 text-[17px] leading-[24px] font-semibold text-focus-text">Streaks</h2>
        <button
          type="button"
          onClick={() => setOpen(true)}
          className="min-h-11 inline-flex items-center gap-1.5 px-3 rounded-[14px] text-[14px] font-semibold text-focus-text hover:bg-focus-surface transition-colors focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
        >
          <Plus className="w-4 h-4" strokeWidth={2.2} /> New streak
        </button>
      </div>

      {states.length === 0 && (
        <p className="rounded-[24px] bg-focus-surface px-4 py-3 text-[13px] leading-[18px] text-focus-muted">
          A streak counts the days in a row something gets done: a task, a chore, or anything you tick yourself, like staying in bed all night.
        </p>
      )}

      {states.map(({ streak, task, state }) => {
        const owed = state.wins.filter(d => !wins.some(w => w.streak_id === streak.id && w.reached_on === d));
        const manual = !task;
        return (
          <div key={streak.id} className="flex flex-col gap-sp-3 rounded-[24px] bg-focus-surface px-4 py-3">
            <div className="flex items-center gap-sp-3">
              <Flame className="w-5 h-5 shrink-0 text-focus-mint" strokeWidth={2} />
              <div className="flex-1 min-w-0">
                <p className="truncate text-[15px] leading-[20px] font-semibold text-focus-text">{streak.title}</p>
                <p className="text-[13px] leading-[18px] text-focus-muted">
                  {state.count} of {streak.goal} {streakUnit(streak, streak.goal)} in a row
                  {manual ? " · you tick it" : ` · follows ${task.name}`}
                </p>
              </div>
              <button
                type="button"
                aria-label={`Remove the ${streak.title} streak`}
                disabled={busy}
                onClick={() => run(async () => { await remove(streak.id); toast.success(`${streak.title} streak removed`); }, "Couldn't remove it. Try again.")}
                className="shrink-0 min-h-11 min-w-11 inline-flex items-center justify-center rounded-[14px] text-focus-muted hover:bg-focus-raised focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
              >
                <Trash2 className="w-4 h-4" strokeWidth={2} />
              </button>
            </div>

            <div className="flex items-center gap-1.5" aria-hidden>
              {Array.from({ length: streak.goal }, (_, i) => (
                <span key={i} className={cn("h-2 flex-1 rounded-full", i < state.count ? "bg-focus-lime" : "bg-focus-raised")} />
              ))}
            </div>

            {/* Today, in the grown-up's own word: for a streak with no task it is the only record */}
            <div className="flex items-center gap-sp-2">
              <span className="flex-1 text-[13px] leading-[18px] text-focus-muted">
                {state.today === "done" ? "Done today" : state.today === "missed" ? "Not today: it starts again" : state.today === "off" ? "Doesn't count today" : manual ? "Today?" : "Not done yet today"}
              </span>
              {(manual || state.today !== "off") && (
                <>
                  <button
                    type="button"
                    disabled={busy}
                    aria-pressed={state.today === "done"}
                    onClick={() => run(() => mark(streak.id, today, state.today === "done" && manual ? null : true), "Couldn't save. Try again.")}
                    className={cn(
                      "min-h-11 px-4 rounded-[14px] text-[14px] font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender disabled:opacity-60",
                      state.today === "done" ? "bg-focus-lime text-focus-bg" : "bg-focus-raised text-focus-text",
                    )}
                  >
                    Yes
                  </button>
                  <button
                    type="button"
                    disabled={busy}
                    aria-pressed={state.today === "missed"}
                    onClick={() => run(() => mark(streak.id, today, state.today === "missed" ? null : false), "Couldn't save. Try again.")}
                    className={cn(
                      "min-h-11 px-4 rounded-[14px] text-[14px] font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender disabled:opacity-60",
                      state.today === "missed" ? "bg-focus-lavender text-focus-bg" : "bg-focus-raised text-focus-text",
                    )}
                  >
                    Not today
                  </button>
                </>
              )}
            </div>

            {owed.map(date => (
              <div key={date} className="flex items-center gap-sp-3 rounded-[14px] bg-focus-raised px-3 py-2">
                <Star className="w-4 h-4 shrink-0 text-focus-lime" strokeWidth={2} />
                <p className="flex-1 min-w-0 text-[13px] leading-[18px] text-focus-text">
                  {streak.goal} {streakUnit(streak, streak.goal)} in a row{date === today ? " today" : ""}
                </p>
                {streak.stars > 0 ? (
                  <button
                    type="button"
                    disabled={busy}
                    onClick={() => run(async () => {
                      // noted first, so a second tap (or the other parent) can't give them twice
                      if (!(await noteWin(streak.id, date, streak.stars))) return;
                      await onGiveStars(streak.stars);
                      await sendParentNote(child.id, `${streak.goal} ${streakUnit(streak, streak.goal)} in a row: ${streak.title}`, { kind: "star", stars: streak.stars });
                      toast.success(`${streak.stars} stars given`);
                    }, "Couldn't give the stars. Try again.")}
                    className="shrink-0 min-h-11 px-4 rounded-[14px] bg-focus-lime text-focus-bg text-[14px] font-semibold disabled:opacity-60 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
                  >
                    Give ★{streak.stars}
                  </button>
                ) : null}
                <button
                  type="button"
                  disabled={busy}
                  onClick={() => run(async () => { await noteWin(streak.id, date, 0); }, "Couldn't save. Try again.")}
                  className="shrink-0 min-h-11 px-3 rounded-[14px] text-[14px] font-semibold text-focus-muted focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
                >
                  {streak.stars > 0 ? "No stars" : "OK"}
                </button>
              </div>
            ))}
          </div>
        );
      })}

      <Dialog open={open} onOpenChange={setOpen}>
        <DialogContent variant="center" className="max-w-[335px]">
          <DialogTitle className="text-[18px] font-semibold">New streak</DialogTitle>
          <DialogDescription className="text-[13px] text-focus-muted">
            MyToki cheers each time it grows. A missed day starts it again, with no fuss.
          </DialogDescription>
          <form className="flex flex-col gap-sp-3 pt-sp-2" onSubmit={(e) => { e.preventDefault(); save(); }}>
            <label className="flex flex-col gap-1 text-[13px] text-focus-muted">
              What counts
              <select
                value={taskId}
                onChange={(e) => setTaskId(e.target.value)}
                className="min-h-12 rounded-[14px] bg-focus-surface px-3 text-[15px] text-focus-text focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
              >
                <option value="">Something I tick myself</option>
                {followable.map(t => <option key={t.id} value={t.id}>{t.name}{t.type === "floating" ? " (chore)" : ""}</option>)}
              </select>
            </label>
            <label className="flex flex-col gap-1 text-[13px] text-focus-muted">
              Name
              <input
                value={title}
                maxLength={40}
                onChange={(e) => setTitle(e.target.value)}
                placeholder={followable.find(t => t.id === taskId)?.name ?? "Stayed in bed all night"}
                className="min-h-12 rounded-[14px] bg-focus-surface px-4 text-[15px] text-focus-text placeholder:text-focus-muted focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
              />
            </label>
            <div className="flex flex-col gap-1 text-[13px] text-focus-muted">
              How many in a row
              <div role="radiogroup" aria-label="How many in a row" className="grid grid-cols-3 gap-sp-2">
                {GOALS.map(g => (
                  <button
                    key={g}
                    type="button"
                    role="radio"
                    aria-checked={goal === g}
                    onClick={() => setGoal(g)}
                    className={cn(
                      "min-h-12 rounded-[14px] text-[15px] font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender",
                      goal === g ? "bg-focus-lime text-focus-bg" : "bg-focus-surface text-focus-text",
                    )}
                  >
                    {g}
                  </button>
                ))}
              </div>
            </div>
            <label className="flex items-center gap-sp-3 text-[15px] text-focus-text">
              <span className="flex-1">Stars you give at the goal</span>
              <input
                type="number"
                inputMode="numeric"
                min={0}
                max={100}
                value={stars}
                onChange={(e) => setStars(Math.max(0, Math.min(100, Math.round(Number(e.target.value) || 0))))}
                aria-label="Stars you give at the goal"
                className="w-20 min-h-12 rounded-[14px] bg-focus-surface px-3 text-center text-[15px] text-focus-text focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
              />
            </label>
            <label className="flex items-center gap-sp-3 min-h-11 text-[15px] text-focus-text">
              <input type="checkbox" checked={night} onChange={(e) => setNight(e.target.checked)} className="w-5 h-5 accent-[rgb(var(--focus-lime-rgb))]" />
              It counts nights, not days
            </label>
            <button
              type="submit"
              disabled={busy}
              className="min-h-12 rounded-[14px] bg-focus-lime text-focus-bg text-[15px] font-semibold disabled:opacity-60 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
            >
              Start streak
            </button>
          </form>
        </DialogContent>
      </Dialog>
    </section>
  );
};

export default StreaksCard;
