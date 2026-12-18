/**
 * "Free time": a grown-up gives the child free time starting now. Their day makes room for it
 * on every screen and the handheld (utils/liveDay applyFreeTime). It is opened from "Right now"
 * on the child's day page. While it runs, a card shows until when, and Stop ends it early.
 */
import { useState } from "react";
import { Gift } from "lucide-react";
import { toast } from "sonner";
import { Dialog, DialogContent, DialogDescription, DialogTitle } from "@/components/ui/dialog";
import type { useFreeTimeGrants } from "@/hooks/useFreeTimeGrants";
import { cn } from "@/lib/utils";

const CHOICES = [10, 15, 30];

/** 1125 (minutes of the day) as "6:45 PM". */
const clock = (m: number) => {
  const h = Math.floor(m / 60) % 24, mm = m % 60;
  return `${h % 12 === 0 ? 12 : h % 12}:${String(mm).padStart(2, "0")} ${h < 12 ? "AM" : "PM"}`;
};

interface Props {
  /** The child's free time today (useFreeTimeGrants), owned by the page so its buttons agree. */
  freeTime: ReturnType<typeof useFreeTimeGrants>;
  /** The "how long?" sheet. */
  open: boolean;
  onOpenChange: (open: boolean) => void;
}

const offClass = "disabled:bg-focus-raised/60 disabled:text-focus-muted/60";

const FreeTimeGift = ({ freeTime, open, onOpenChange }: Props) => {
  const { give, stop, active } = freeTime;
  const [other, setOther] = useState("");
  const [busy, setBusy] = useState(false);

  const giveMinutes = async (minutes: number) => {
    if (!Number.isFinite(minutes) || minutes < 1 || minutes > 240) {
      toast.error("Choose between 1 and 240 minutes");
      return;
    }
    setBusy(true);
    try {
      await give(minutes);
      toast.success(`They have ${minutes} minute${minutes === 1 ? "" : "s"} of free time`);
      onOpenChange(false);
      setOther("");
    } catch (e) {
      console.error(e);
      toast.error("Couldn't give free time. Try again.");
    } finally {
      setBusy(false);
    }
  };

  const stopNow = async () => {
    if (!active) return;
    setBusy(true);
    try {
      await stop(active.id);
      toast.success("Free time has ended");
      onOpenChange(false);
    } catch (e) {
      console.error(e);
      toast.error("Couldn't stop free time. Try again.");
    } finally {
      setBusy(false);
    }
  };

  const stopButton = (className: string, label: string) => (
    <button
      type="button"
      onClick={stopNow}
      disabled={busy}
      className={cn(
        "min-h-11 px-4 rounded-[14px] bg-focus-raised text-[14px] font-semibold text-focus-text hover:bg-focus-bg transition-colors disabled:opacity-60 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender",
        className,
      )}
    >
      {label}
    </button>
  );

  return (
    <>
      {active && (
        <div className="flex items-center gap-sp-3 rounded-[24px] bg-focus-surface px-4 py-3">
          <Gift className="w-5 h-5 shrink-0 text-focus-mint" strokeWidth={2} />
          <div className="flex-1 min-w-0">
            <p className="text-[15px] leading-[20px] font-semibold text-focus-text">Free time until {clock(active.end)}</p>
            <p className="text-[13px] leading-[18px] text-focus-muted">The rest of the day moves later to make room</p>
          </div>
          {stopButton("shrink-0", "Stop")}
        </div>
      )}

      <Dialog open={open} onOpenChange={onOpenChange}>
        <DialogContent variant="center" className="max-w-[335px]">
          <DialogTitle className="text-[18px] font-semibold">Free time</DialogTitle>
          {active ? (
            <>
              <DialogDescription className="text-[13px] text-focus-muted">
                Free time is on until {clock(active.end)}. Stopping it puts the day back on.
              </DialogDescription>
              {stopButton("mt-sp-2 w-full min-h-12", "Stop free time")}
            </>
          ) : (
            <>
              <DialogDescription className="text-[13px] text-focus-muted">
                It starts now. What they were doing waits until after, and the rest of the day moves later.
              </DialogDescription>
              <div className="grid grid-cols-3 gap-sp-2 pt-sp-2">
                {CHOICES.map((m) => (
                  <button
                    key={m}
                    type="button"
                    disabled={busy}
                    onClick={() => giveMinutes(m)}
                    className={cn("min-h-12 rounded-[14px] bg-focus-lime text-focus-bg text-[15px] font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender", offClass)}
                  >
                    {m} min
                  </button>
                ))}
              </div>
              <form
                className="flex items-center gap-sp-2"
                onSubmit={(e) => { e.preventDefault(); giveMinutes(Number(other)); }}
              >
                <input
                  type="number"
                  inputMode="numeric"
                  min={1}
                  max={240}
                  value={other}
                  onChange={(e) => setOther(e.target.value)}
                  placeholder="Other"
                  aria-label="Other number of minutes"
                  className="flex-1 min-w-0 min-h-12 rounded-[14px] bg-focus-surface px-4 text-[15px] text-focus-text placeholder:text-focus-muted focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender"
                />
                <button
                  type="submit"
                  disabled={busy || !other}
                  className={cn("min-h-12 px-5 rounded-[14px] bg-focus-lime text-focus-bg text-[15px] font-semibold focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender", offClass)}
                >
                  Give
                </button>
              </form>
            </>
          )}
        </DialogContent>
      </Dialog>
    </>
  );
};

export default FreeTimeGift;
