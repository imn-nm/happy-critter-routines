/**
 * "Add time to a task": a grown-up gives one of today's tasks more minutes. The task runs longer
 * today only, what comes after moves later, and School, events and bedtime stay where they are
 * (utils/liveDay applyMoreTime). What was added shows here and can be taken back.
 */
import { useMemo, useState } from "react";
import { Timer } from "lucide-react";
import { toast } from "sonner";
import { Dialog, DialogContent, DialogDescription, DialogTitle } from "@/components/ui/dialog";
import { useMoreTime } from "@/hooks/useMoreTime";
import { applyMoreTime, moreTimeByTask, toMin } from "@/utils/liveDay";
import type { TaskRow } from "@/utils/todaysSchedule";
import { getPSTDateString, getPSTTimeString } from "@/utils/pstDate";
import { cn } from "@/lib/utils";

const CHOICES = [5, 10, 15];

/** 1125 (minutes of the day) as "6:45 PM". */
const clock = (m: number) => {
  const h = Math.floor(m / 60) % 24, mm = m % 60;
  return `${h % 12 === 0 ? 12 : h % 12}:${String(mm).padStart(2, "0")} ${h < 12 ? "AM" : "PM"}`;
};

interface Props {
  childId: string;
  /** Today's timed rows (buildTodaysSchedule). */
  schedule: TaskRow[];
}

const MoreTime = ({ childId, schedule }: Props) => {
  const { adds, add, takeBack } = useMoreTime(childId);
  const [open, setOpen] = useState(false);
  const [picked, setPicked] = useState<string | null>(null);
  const [other, setOther] = useState("");
  const [busy, setBusy] = useState(false);

  const byTask = useMemo(() => moreTimeByTask(adds, getPSTDateString()), [adds]);
  const [h, m] = getPSTTimeString().split(":").map(Number);
  const nowMin = h * 60 + m;

  // What can still get more time: timed, not done, not over, and not School, an event or bedtime.
  const rows = useMemo(() => applyMoreTime(schedule, byTask)
    .filter(t => t.type !== "floating" && t.scheduled_time && (t.duration ?? 0) > 0)
    .filter(t => !t.isCompleted && !t.is_event && t.name !== "School" && t.name !== "Bedtime" && t.name !== "Wake Up")
    .map(t => ({ id: t.id, name: t.name, start: toMin(t.scheduled_time), end: toMin(t.scheduled_time) + (t.duration ?? 0) }))
    .filter(t => t.end > nowMin)
    .sort((a, b) => a.start - b.start), [schedule, byTask, nowMin]);
  const onNow = rows.find(t => t.start <= nowMin) ?? rows[0];
  const choice = rows.find(t => t.id === picked) ?? onNow;
  const added = schedule.filter(t => byTask.has(t.id));

  const addMinutes = async (minutes: number) => {
    if (!choice) return;
    if (!Number.isFinite(minutes) || minutes < 1 || minutes > 120) {
      toast.error("Choose between 1 and 120 minutes");
      return;
    }
    setBusy(true);
    try {
      await add(choice.id, minutes);
      toast.success(`${choice.name} has ${minutes} more minutes today`);
      setOpen(false);
      setOther("");
      setPicked(null);
    } catch (e) {
      console.error(e);
      toast.error("Couldn't add the time. Try again.");
    } finally {
      setBusy(false);
    }
  };

  const undo = async (taskId: string, name: string) => {
    setBusy(true);
    try {
      await takeBack(taskId);
      toast.success(`${name} is back to its usual length`);
    } catch (e) {
      console.error(e);
      toast.error("Couldn't take it back. Try again.");
    } finally {
      setBusy(false);
    }
  };

  if (!rows.length && !added.length) return null;

  return (
    <div className="flex flex-col gap-sp-2">
      {rows.length > 0 && (
        <button
          type="button"
          onClick={() => setOpen(true)}
          className="flex items-center gap-sp-3 rounded-[24px] bg-focus-surface px-4 py-3 text-left hover:bg-focus-raised transition-colors focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
        >
          <Timer className="w-5 h-5 shrink-0 text-focus-mint" strokeWidth={2} />
          <span className="flex-1 text-[15px] leading-[20px] font-semibold text-focus-text">Add time to a task</span>
          <span className="text-[13px] text-focus-muted">Today only</span>
        </button>
      )}

      {added.map(t => (
        <div key={t.id} className="flex items-center gap-sp-3 rounded-[24px] bg-focus-surface px-4 py-3">
          <Timer className="w-5 h-5 shrink-0 text-focus-mint" strokeWidth={2} />
          <p className="flex-1 min-w-0 truncate text-[15px] leading-[20px] font-semibold text-focus-text">
            {t.name} +{byTask.get(t.id)} min today
          </p>
          <button
            type="button"
            onClick={() => undo(t.id, t.name)}
            disabled={busy}
            className="shrink-0 min-h-11 px-4 rounded-[14px] bg-focus-raised text-[14px] font-semibold text-focus-text hover:bg-focus-bg transition-colors disabled:opacity-60 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
          >
            Take back
          </button>
        </div>
      ))}

      <Dialog open={open} onOpenChange={setOpen}>
        <DialogContent variant="center" className="max-w-[335px]">
          <DialogTitle className="text-[18px] font-semibold">More time</DialogTitle>
          <DialogDescription className="text-[13px] text-focus-muted">
            The task runs longer today. What comes after it moves later. School, events and bedtime stay where they are.
          </DialogDescription>
          <div role="radiogroup" aria-label="Task" className="flex flex-col gap-sp-2 mt-sp-2 p-0.5 max-h-[224px] overflow-y-auto">
            {rows.map(t => (
              <button
                key={t.id}
                type="button"
                role="radio"
                aria-checked={choice?.id === t.id}
                onClick={() => setPicked(t.id)}
                className={cn(
                  "flex items-center gap-sp-3 min-h-12 rounded-[14px] px-4 text-left focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender",
                  choice?.id === t.id ? "bg-focus-raised ring-2 ring-focus-lime" : "bg-focus-surface",
                )}
              >
                <span className="flex-1 min-w-0 truncate text-[15px] font-semibold text-focus-text">{t.name}</span>
                <span className="shrink-0 text-[13px] text-focus-muted">
                  {t.start <= nowMin ? `Now, until ${clock(t.end)}` : clock(t.start)}
                </span>
              </button>
            ))}
          </div>
          <div className="grid grid-cols-3 gap-sp-2">
            {CHOICES.map((mins) => (
              <button
                key={mins}
                type="button"
                disabled={busy}
                onClick={() => addMinutes(mins)}
                className="min-h-12 rounded-[14px] bg-focus-lime text-focus-bg text-[15px] font-semibold disabled:opacity-60 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
              >
                +{mins} min
              </button>
            ))}
          </div>
          <form
            className="flex items-center gap-sp-2"
            onSubmit={(e) => { e.preventDefault(); addMinutes(Number(other)); }}
          >
            <input
              type="number"
              inputMode="numeric"
              min={1}
              max={120}
              value={other}
              onChange={(e) => setOther(e.target.value)}
              placeholder="Other"
              aria-label="Other number of minutes"
              className="flex-1 min-w-0 min-h-12 rounded-[14px] bg-focus-surface px-4 text-[15px] text-focus-text placeholder:text-focus-muted focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
            />
            <button
              type="submit"
              disabled={busy || !other}
              className={cn(
                "min-h-12 px-5 rounded-[14px] text-[15px] font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender",
                other ? "bg-focus-lime text-focus-bg" : "bg-focus-surface text-focus-muted",
              )}
            >
              Add
            </button>
          </form>
        </DialogContent>
      </Dialog>
    </div>
  );
};

export default MoreTime;
