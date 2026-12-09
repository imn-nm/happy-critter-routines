/**
 * A child's streaks (streaks, streak_marks, streak_wins) and where each stands today
 * (utils/streaks). A streak follows a task or chore, or is ticked by a grown-up; the stars at
 * its goal are given by a grown-up here, never by themselves.
 */
import { useCallback, useEffect, useState } from "react";
import type { SupabaseClient } from "@supabase/supabase-js";
import { supabase } from "@/integrations/supabase/client";
import { getPSTDateString } from "@/utils/pstDate";
import { addDays, STREAK_LOOKBACK_DAYS, type Streak, type StreakMark, type StreakRows, type StreakWin } from "@/utils/streaks";

// (the three tables are newer than the generated types)
const db = supabase as unknown as SupabaseClient;

export interface NewStreak {
  title: string;
  task_id: string | null;
  goal: number;
  stars: number;
  night: boolean;
}

export const useStreaks = (childId?: string) => {
  const [rows, setRows] = useState<StreakRows>({ streaks: [], marks: [], completions: [] });
  const [wins, setWins] = useState<StreakWin[]>([]);
  const [loading, setLoading] = useState(true);

  const load = useCallback(async () => {
    if (!childId) return;
    const from = addDays(getPSTDateString(), -STREAK_LOOKBACK_DAYS);
    const { data: streaks, error } = await db.from("streaks").select("*").eq("child_id", childId).eq("is_active", true).order("created_at", { ascending: true });
    if (error) { console.error("streaks:", error); setLoading(false); return; }
    const list = (streaks as Streak[]) ?? [];
    const taskIds = list.map(s => s.task_id).filter((id): id is string => !!id);
    const [marks, won, done] = await Promise.all([
      db.from("streak_marks").select("streak_id, date, done").eq("child_id", childId).gte("date", from),
      db.from("streak_wins").select("streak_id, reached_on, stars").eq("child_id", childId).gte("reached_on", from),
      taskIds.length
        ? db.from("task_completions").select("task_id, date").eq("child_id", childId).in("task_id", taskIds).gte("date", from)
        : Promise.resolve({ data: [], error: null }),
    ]);
    if (marks.error || won.error || done.error) console.error("streaks:", marks.error || won.error || done.error);
    setRows({ streaks: list, marks: (marks.data as StreakMark[]) ?? [], completions: (done.data as { task_id: string; date: string }[]) ?? [] });
    setWins((won.data as StreakWin[]) ?? []);
    setLoading(false);
  }, [childId]);

  useEffect(() => {
    load();
    const onShow = () => { if (document.visibilityState === "visible") load(); };
    document.addEventListener("visibilitychange", onShow);
    return () => document.removeEventListener("visibilitychange", onShow);
  }, [load]);

  const create = async (s: NewStreak) => {
    if (!childId) return;
    const { error } = await db.from("streaks").insert({ child_id: childId, ...s, starts_on: getPSTDateString() });
    if (error) throw error;
    await load();
  };

  /** Stops the streak (its history stays in the database, out of sight). */
  const remove = async (id: string) => {
    const { error } = await db.from("streaks").update({ is_active: false }).eq("id", id);
    if (error) throw error;
    await load();
  };

  /** A grown-up's word for a day: done, not that day, or (null) no word. */
  const mark = async (streakId: string, date: string, done: boolean | null) => {
    if (!childId) return;
    const { error } = done === null
      ? await db.from("streak_marks").delete().eq("streak_id", streakId).eq("date", date)
      : await db.from("streak_marks").upsert({ streak_id: streakId, child_id: childId, date, done }, { onConflict: "streak_id,date" });
    if (error) throw error;
    await load();
  };

  /** Notes that the stars for a win were given (the stars themselves are the caller's to give). False if it was already noted. */
  const noteWin = async (streakId: string, reachedOn: string, stars: number) => {
    if (!childId) return false;
    const { error } = await db.from("streak_wins").insert({ streak_id: streakId, child_id: childId, reached_on: reachedOn, stars });
    if (error) {
      if (error.code === "23505") { await load(); return false; }   // another grown-up was first
      throw error;
    }
    await load();
    return true;
  };

  return { rows, wins, loading, create, remove, mark, noteWin, reload: load };
};
