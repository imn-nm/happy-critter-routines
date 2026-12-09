/**
 * Minutes a grown-up adds to one of today's tasks (task_time_adds). The child's day makes room
 * for them on every screen and the handheld (utils/liveDay applyMoreTime): the task runs longer,
 * and the tasks behind it move later.
 */
import { useCallback, useEffect, useState } from "react";
import { supabase } from "@/integrations/supabase/client";
import type { TimeAdd } from "@/utils/liveDay";
import { getPSTDateString } from "@/utils/pstDate";

/** Kept up to date this often while the page is on screen (and at once when it comes back). */
const REFRESH_MS = 60 * 1000;

export const useMoreTime = (childId?: string) => {
  const [adds, setAdds] = useState<TimeAdd[]>([]);

  const load = useCallback(async () => {
    if (!childId) return;
    const { data, error } = await supabase
      .from("task_time_adds")
      .select("id, task_id, minutes, date")
      .eq("child_id", childId)
      .eq("date", getPSTDateString())
      .order("created_at", { ascending: true });
    if (error) { console.error("more time:", error); return; }
    setAdds((data as TimeAdd[]) ?? []);
  }, [childId]);

  useEffect(() => {
    load();
    const t = setInterval(() => { if (document.visibilityState === "visible") load(); }, REFRESH_MS);
    const onShow = () => { if (document.visibilityState === "visible") load(); };
    document.addEventListener("visibilitychange", onShow);
    return () => { clearInterval(t); document.removeEventListener("visibilitychange", onShow); };
  }, [load]);

  /** More minutes on a task, today only. */
  const add = async (taskId: string, minutes: number) => {
    if (!childId) return;
    const { error } = await supabase.from("task_time_adds")
      .insert({ child_id: childId, task_id: taskId, minutes: Math.round(minutes), date: getPSTDateString() });
    if (error) throw error;
    await load();
  };

  /** Takes back everything added to a task today. */
  const takeBack = async (taskId: string) => {
    if (!childId) return;
    const { error } = await supabase.from("task_time_adds")
      .delete().eq("child_id", childId).eq("task_id", taskId).eq("date", getPSTDateString());
    if (error) throw error;
    await load();
  };

  return { adds, add, takeBack, reload: load };
};
