/**
 * Streaks, in the Rewards window: something done several planned days in a row. A streak follows a
 * task or chore, or anything else a grown-up ticks themself ("Stayed in bed all night"). A missed
 * planned day starts it again, quietly. At the goal MyToki cheers and the grown-up is offered the
 * stars to give with one tap: stars never come by themselves (utils/streaks).
 */
import { useMemo, useState } from "react";
import { Flame, Plus, Star, Trash2 } from "lucide-react";
import { toast } from "sonner";
import { Dialog, DialogContent, DialogDescription, DialogTitle } from "@/components/ui/dialog";
import type { useStreaks } from "@/hooks/useStreaks";
import { sendParentNote } from "@/hooks/useParentNotes";
import type { Child } from "@/hooks/useChildren";
import type { Task } from "@/hooks/useTasks";
import { getPSTDateString } from "@/utils/pstDate";
import { streakStates, streakUnit } from "@/utils/streaks";
import { cn } from "@/lib/utils";
import { Slider } from "@/components/ui/slider";
import { StarStepper } from "@/components/sheet/SheetParts";

interface Props {
  child: Child;
  tasks: Task[];
  /** The child's streaks (useStreaks), owned by the page so its star button can show a win is waiting. */
  streaks: ReturnType<typeof useStreaks>;
  /** Gives stars (the atomic +/- on the balance). */
  onGiveStars: (stars: number) => Promise<unknown>;
}

/** A streak named for the night ("Stayed in bed all night") counts nights. */
const NIGHT_RE = /\b(night|nights|bed|asleep|sleep|slept)\b/i;

const StreaksCard = ({ child, tasks, streaks, onGiveStars }: Props) => {
  const { rows, wins, loading, create, remove, mark, noteWin } = streaks;
  const today = getPSTDateString();
  const states = useMemo(() => streakStates(rows, tasks, today, child), [rows, tasks, today, child]);

  const [open, setOpen] = useState(false);
  const [busy, setBusy] = useState(false);
  const [title, setTitle] = useState("");
  const [goal, setGoal] = useState(5);
  const [stars, setStars] = useState(5);

  // What a streak can follow: the tasks and chores that repeat.
  const followable = useMemo(() => tasks
    .filter(t => t.is_active !== false && t.is_recurring && !t.is_event && !["Wake Up", "School", "Bedtime"].includes(t.name))
    .sort((a, b) => a.name.localeCompare(b.name)), [tasks]);

  const run = async (work: () => Promise<void>, failed: string) => {
    setBusy(true);
    try { await work(); } catch (e) { console.error(e); toast.error(failed); } finally { setBusy(false); }
  };

  // One answer says what the streak is: the name of one of their tasks or chores follows it,
  // anything else is a streak the grown-up ticks. Night words make it count nights.
  const followed = followable.find(t => t.name.trim().toLowerCase() === title.trim().toLowerCase());
  const night = !followed && NIGHT_RE.test(title);
  // While typing: up to four of their tasks whose name has the typed words in it.
  const typed = title.trim().toLowerCase();
  const matches = typed && !followed ? followable.filter(t => t.name.toLowerCase().includes(typed)).slice(0, 4) : [];
  const unit = streakUnit({ night }, goal);

  const save = () => run(async () => {
    const name = (followed?.name ?? title.trim()).slice(0, 40);
    if (!name) { toast.error("Say what the streak is for"); return; }
    await create({ title: name, task_id: followed?.id ?? null, goal, stars, night });
    toast.success(`${name} streak started`);
    setOpen(false);
    setTitle(""); setGoal(5); setStars(5);
  }, "Couldn't save the streak. Try again.");

  if (loading) return null;

  return (
    <section className="flex flex-col gap-sp-2" aria-label="Streaks">
      <div className="flex items-center gap-sp-3">
        <h2 className="flex-1 text-[17px] leading-[24px] font-semibold text-focus-text">Streaks</h2>
        <button
          type="button"
          onClick={() => setOpen(true)}
          className="min-h-11 inline-flex items-center gap-1.5 px-3 rounded-[14px] text-[14px] font-semibold text-focus-text hover:bg-focus-raised transition-colors focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
        >
          <Plus className="w-4 h-4" strokeWidth={2.2} /> New streak
        </button>
      </div>

      {states.map(({ streak, task, state }) => {
        const owed = state.wins.filter(d => !wins.some(w => w.streak_id === streak.id && w.reached_on === d));
        const manual = !task;
        return (
          <div key={streak.id} className="flex flex-col gap-sp-3 rounded-[20px] bg-focus-sunken p-3">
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
                <Star className="w-4 h-4 shrink-0 text-focus-star" strokeWidth={2} />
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
                    className="shrink-0 min-h-11 px-4 rounded-[14px] bg-focus-lime text-focus-bg text-[14px] font-semibold disabled:bg-focus-raised/60 disabled:text-focus-muted/60 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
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
            <div className="flex flex-col gap-1.5 text-[13px] text-focus-muted">
              <label htmlFor="streak-title">Title</label>
              <input
                id="streak-title"
                value={title}
                maxLength={40}
                autoComplete="off"
                onChange={(e) => setTitle(e.target.value)}
                placeholder="Stayed in bed all night"
                className="min-h-12 rounded-[14px] bg-focus-surface px-4 text-[15px] text-focus-text placeholder:text-focus-muted focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
              />
              {/* Their tasks and chores that match what is typed: pick one and the streak follows it */}
              {matches.length > 0 && (
                <div className="flex flex-col gap-1" role="group" aria-label="Tasks that match">
                  {matches.map(t => (
                    <button
                      key={t.id}
                      type="button"
                      onClick={() => setTitle(t.name)}
                      className="min-h-11 flex items-center gap-2 rounded-[14px] bg-focus-sunken px-4 text-left text-[15px] text-focus-text hover:bg-focus-raised focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
                    >
                      <span className="flex-1 min-w-0 truncate">{t.name}</span>
                      <span className="shrink-0 text-[12px] text-focus-muted">{t.type === "floating" ? "Chore" : "Task"}</span>
                    </button>
                  ))}
                </div>
              )}
              {title.trim() && matches.length === 0 && (
                <span className="text-[12px] leading-[17px]">
                  {followed ? `Grows by itself when ${followed.name} is done.` : "You tick this one yourself."}
                </span>
              )}
            </div>
            <div className="flex flex-col gap-2 text-[13px] text-focus-muted">
              <span><span className="text-[15px] font-semibold text-focus-text">{goal} {unit}</span> in a row</span>
              <Slider
                aria-label={`How many ${unit} in a row`}
                min={2}
                max={10}
                step={1}
                value={[goal]}
                onValueChange={([g]) => setGoal(g)}
                className="min-h-8"
              />
            </div>
            <div className="flex flex-col gap-1.5 text-[13px] text-focus-muted">
              Stars earned
              <StarStepper value={stars} onChange={setStars} max={100} />
            </div>
            <button
              type="submit"
              disabled={busy}
              className="min-h-12 rounded-[14px] bg-focus-lime text-focus-bg text-[15px] font-semibold disabled:bg-focus-raised/60 disabled:text-focus-muted/60 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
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
