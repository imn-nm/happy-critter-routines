/**
 * "Waiting for you" on the parent's dashboard: what each child's day is
 * waiting on a grown-up for, answered in place.
 *
 * - A reward they asked for: Approve / Not now (the same approve and decline
 *   paths as the Alerts sheet and the Rewards panel, hooks/useRewards).
 * - A finished task or chore with stars on it that have not been given yet:
 *   Give (the same call as "Give ★" on the day page, hooks/useCompletions).
 *
 * With nothing waiting it draws nothing at all.
 */
import { useCallback, useEffect, useMemo, useState } from "react";
import { Gift, Star } from "lucide-react";
import { toast } from "sonner";
import { AnimatePresence, motion } from "motion/react";
import { Button } from "@/components/ui/button";
import ParentNoteDialog from "@/components/ParentNoteDialog";
import type { Child } from "@/hooks/useChildren";
import type { Task } from "@/hooks/useTasks";
import { giveCompletionStars } from "@/hooks/useCompletions";
import {
  approveRewardPurchase, denyRewardPurchase, fetchPendingRewardAsks, isAlreadyHandled, type PendingRewardAsk,
} from "@/hooks/useRewards";
import { supabase } from "@/integrations/supabase/client";
import { realtimeChannel } from "@/lib/realtime";
import { onResync } from "@/lib/resync";
import { cn } from "@/lib/utils";

/** A finished task today, as the dashboard loads it. */
export interface DoneToday {
  id: string;
  task_id: string;
  child_id: string;
  coins_earned: number | null;
}

interface StarsToGive {
  completionId: string;
  childId: string;
  taskName: string;
  stars: number;
}

interface Props {
  kids: Child[];
  tasks: Task[];
  /** Today's finished tasks for every child. */
  doneToday: DoneToday[];
  /** Per-child chip colours, the same ones the event cards use. */
  chipClass: Record<string, string>;
  /** Stars were given: the dashboard reloads today's finished tasks. */
  onChanged: () => void;
}

const plural = (n: number) => `${n} star${n === 1 ? "" : "s"}`;

const WaitingForYou = ({ kids, tasks, doneToday, chipClass, onChanged }: Props) => {
  const idsKey = kids.map(c => c.id).join(",");
  const [asks, setAsks] = useState<PendingRewardAsk[]>([]);
  const [busy, setBusy] = useState<Set<string>>(new Set());
  // Given here a moment ago: gone from the list before the reload confirms it.
  const [given, setGiven] = useState<Set<string>>(new Set());

  const loadAsks = useCallback(async () => {
    const ids = idsKey ? idsKey.split(",") : [];
    try {
      setAsks(await fetchPendingRewardAsks(ids));
    } catch (e) {
      // Keep what is showing; this also runs quietly in the background.
      console.error("waiting for you:", e);
    }
  }, [idsKey]);

  useEffect(() => {
    if (!idsKey) return;
    loadAsks();
    // A new ask, or the other parent answering one, shows up as it happens.
    const channel = realtimeChannel("waiting-for-you")
      .on("postgres_changes", { event: "*", schema: "public", table: "reward_purchases" }, () => loadAsks())
      .subscribe();
    const onVisible = () => { if (document.visibilityState === "visible") loadAsks(); };
    document.addEventListener("visibilitychange", onVisible);
    const stopResync = onResync(loadAsks);
    return () => {
      supabase.removeChannel(channel);
      document.removeEventListener("visibilitychange", onVisible);
      stopResync();
    };
  }, [idsKey, loadAsks]);

  // Done, with stars on the task, and none given yet.
  const toGive = useMemo<StarsToGive[]>(() => doneToday.flatMap(c => {
    if ((c.coins_earned ?? 0) > 0 || given.has(c.id)) return [];
    const task = tasks.find(t => t.id === c.task_id);
    const stars = task?.coins ?? 0;
    return task && stars > 0 ? [{ completionId: c.id, childId: c.child_id, taskName: task.name, stars }] : [];
  }), [doneToday, tasks, given]);

  const run = async (key: string, work: () => Promise<void>) => {
    setBusy(prev => new Set(prev).add(key));
    try {
      await work();
    } finally {
      setBusy(prev => { const next = new Set(prev); next.delete(key); return next; });
    }
  };

  const approve = (ask: PendingRewardAsk) => run(ask.purchaseId, async () => {
    try {
      await approveRewardPurchase(ask.purchaseId);
      setAsks(prev => prev.filter(a => a.purchaseId !== ask.purchaseId));
      toast.success(`${ask.rewardName} approved`, { description: `${plural(ask.coins)} spent` });
    } catch (error) {
      // The other parent got there first: drop the stale row.
      if (isAlreadyHandled(error)) setAsks(prev => prev.filter(a => a.purchaseId !== ask.purchaseId));
      toast.error(error instanceof Error ? error.message : "Couldn't approve that. Please try again.");
    }
  });

  // "Not now" asks first, so the grown-up can say why; the child sees the note.
  const [denyAsk, setDenyAsk] = useState<PendingRewardAsk | null>(null);
  const deny = (ask: PendingRewardAsk, note: string) => run(ask.purchaseId, async () => {
    try {
      await denyRewardPurchase(ask.purchaseId, note, ask.rewardName);
      setAsks(prev => prev.filter(a => a.purchaseId !== ask.purchaseId));
      toast("Not this time", { description: `They will see that ${ask.rewardName} wasn't approved` });
    } catch (error) {
      if (isAlreadyHandled(error)) setAsks(prev => prev.filter(a => a.purchaseId !== ask.purchaseId));
      toast.error(error instanceof Error ? error.message : "Couldn't save that. Please try again.");
    }
  });

  // Giving asks first too: an optional note says why.
  const [giveAsk, setGiveAsk] = useState<StarsToGive | null>(null);
  const give = (item: StarsToGive, note: string) => run(item.completionId, async () => {
    try {
      // Only while none are given, so a second tap or the other parent can't give them again.
      const gave = await giveCompletionStars(item.childId, item.completionId, item.stars, note);
      setGiven(prev => new Set(prev).add(item.completionId));
      if (gave) toast.success(`${plural(item.stars)} given`);
      onChanged();
    } catch (error) {
      console.error("Error giving stars:", error);
      toast.error("Couldn't give the stars. Please try again.");
    }
  });

  const rows = kids.flatMap(child => [
    ...asks.filter(a => a.childId === child.id).map(ask => ({ key: ask.purchaseId, child, ask, item: null as StarsToGive | null })),
    ...toGive.filter(g => g.childId === child.id).map(item => ({ key: item.completionId, child, ask: null as PendingRewardAsk | null, item })),
  ]);

  if (rows.length === 0) return null;

  return (
    <section aria-labelledby="waiting-for-you" className="flex flex-col gap-2">
      <h2 id="waiting-for-you" className="pt-1 text-16 leading-[22px] font-semibold text-focus-text">Waiting for you</h2>
      <AnimatePresence initial={false}>
        {rows.map(({ key, child, ask, item }) => (
          <motion.div
            key={key}
            layout
            initial={{ opacity: 0, y: 6 }}
            animate={{ opacity: 1, y: 0 }}
            exit={{ opacity: 0, height: 0, marginTop: -8 }}
            className={cn(
              "flex flex-col gap-3 rounded-[16px] bg-focus-surface p-3 transition-opacity",
              busy.has(key) && "opacity-60 pointer-events-none",
            )}
          >
            <div className="flex items-center gap-3">
              <span className={cn(
                "shrink-0 w-9 h-9 rounded-full flex items-center justify-center",
                ask ? "bg-focus-pink/20 text-focus-pink" : "bg-focus-star/15 text-focus-star",
              )}>
                {ask ? <Gift className="w-4 h-4" aria-hidden /> : <Star className="w-4 h-4 fill-current" strokeWidth={0} aria-hidden />}
              </span>
              <div className="flex-1 min-w-0">
                <p className="text-[15px] leading-5 font-semibold text-focus-text truncate">
                  {ask ? ask.rewardName : item!.taskName}
                </p>
                <p className="text-12 leading-4 text-focus-muted truncate">
                  {ask ? `Asked for this reward · ${plural(ask.coins)}` : `Done · ${plural(item!.stars)} to give`}
                </p>
              </div>
              <span className={cn("shrink-0 h-[26px] inline-flex items-center px-2 rounded-full text-12 font-semibold leading-4", chipClass[child.id])}>
                {child.name}
              </span>
            </div>
            {ask ? (
              <div className="flex items-center gap-2">
                <Button type="button" variant="secondary" size="md" className="flex-1 bg-focus-raised hover:bg-focus-raised/80" disabled={busy.has(key)} onClick={() => setDenyAsk(ask)}>
                  Not now
                </Button>
                <Button type="button" variant="primary" size="md" className="flex-1" disabled={busy.has(key)} onClick={() => approve(ask)}>
                  Approve
                </Button>
              </div>
            ) : (
              <Button
                type="button"
                variant="primary"
                size="md"
                className="w-full"
                disabled={busy.has(key)}
                onClick={() => setGiveAsk(item)}
                aria-label={`Give ${plural(item!.stars)} for ${item!.taskName}`}
              >
                Give ★{item!.stars}
              </Button>
            )}
          </motion.div>
        ))}
      </AnimatePresence>

      <ParentNoteDialog
        open={!!denyAsk}
        onOpenChange={o => { if (!o) setDenyAsk(null); }}
        title={denyAsk ? `Not now for ${denyAsk.rewardName}?` : ""}
        description="They keep their stars and see your note, then it goes away."
        noteLabel="Why not this time? (optional)"
        placeholder="Let's save it for the weekend."
        confirmLabel="Not now"
        onConfirm={note => denyAsk ? deny(denyAsk, note) : undefined}
      />
      <ParentNoteDialog
        open={!!giveAsk}
        onOpenChange={o => { if (!o) setGiveAsk(null); }}
        title={giveAsk ? `Give ${plural(giveAsk.stars)}?` : ""}
        description="They see your note with the stars, then it goes away."
        noteLabel="Why? (optional)"
        placeholder="You got ready all by yourself!"
        confirmLabel="Give stars"
        onConfirm={note => giveAsk ? give(giveAsk, note) : undefined}
      />
    </section>
  );
};

export default WaitingForYou;
