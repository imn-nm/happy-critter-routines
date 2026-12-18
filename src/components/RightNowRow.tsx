/**
 * "Right now" on the child's day page: the things a grown-up does in the
 * moment, side by side. Each tile only opens the flow that already exists:
 * give stars (GiveStarsDialog), free time (FreeTimeGift), more time on a task
 * (the day list's own sheet) and ring the MyToki (useRingMyToki).
 *
 * Fits a 375 px phone: up to four tiles across, each at least 56 px tall.
 */
import { type ReactNode } from "react";
import { BellRing, Gift, Star, TimerReset } from "lucide-react";
import { cn } from "@/lib/utils";

export interface RightNowAction {
  key: "stars" | "free" | "more" | "ring";
  onPress: () => void;
  /** A short second line, e.g. "until 4:30 PM". */
  note?: string;
  /** The thing is on right now (free time running). */
  on?: boolean;
}

const LOOK: Record<RightNowAction["key"], { label: string; icon: ReactNode }> = {
  stars: { label: "Give stars", icon: <Star className="w-5 h-5 text-focus-star fill-focus-star" strokeWidth={0} aria-hidden /> },
  free: { label: "Free time", icon: <Gift className="w-5 h-5 text-focus-mint" strokeWidth={2} aria-hidden /> },
  more: { label: "More time", icon: <TimerReset className="w-5 h-5 text-focus-lavender" strokeWidth={2} aria-hidden /> },
  ring: { label: "Ring", icon: <BellRing className="w-5 h-5 text-focus-iris" strokeWidth={2} aria-hidden /> },
};

const RightNowRow = ({ actions }: { actions: RightNowAction[] }) => {
  if (actions.length === 0) return null;
  return (
    <section aria-labelledby="right-now" className="flex flex-col gap-2">
      <h2 id="right-now" className="text-[12px] leading-4 font-semibold uppercase text-focus-muted">Right now</h2>
      <div className="grid gap-2" style={{ gridTemplateColumns: `repeat(${actions.length}, minmax(0, 1fr))` }}>
        {actions.map(({ key, onPress, note, on }) => (
          <button
            key={key}
            type="button"
            onClick={onPress}
            aria-pressed={on || undefined}
            className={cn(
              "min-h-[60px] min-w-0 flex flex-col items-center justify-center gap-1 rounded-[16px] px-1 py-2 text-center transition-colors",
              "focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender",
              on ? "bg-focus-mint/15 hover:bg-focus-mint/20" : "bg-focus-surface hover:bg-focus-raised",
            )}
          >
            {LOOK[key].icon}
            <span className="max-w-full truncate text-[12px] leading-4 font-semibold text-focus-text">{LOOK[key].label}</span>
            {note && <span className="max-w-full truncate text-[12px] leading-4 text-focus-muted">{note}</span>}
          </button>
        ))}
      </div>
    </section>
  );
};

export default RightNowRow;
