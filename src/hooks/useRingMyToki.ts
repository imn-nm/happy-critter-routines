/**
 * "Ring MyToki now": a ping. Within about half a minute (its next look at the day) MyToki plays the
 * alarm's sound over whatever it is showing, for up to 30 s; a touch or its button stops it. It is
 * not the alarm: no sleeping, no "You're up!", and wake-up doesn't move. One path for it, used by
 * the alarm sheet and by "Right now" on the child's day page.
 */
import { useState } from "react";
import { toast } from "sonner";
import type { Child } from "@/hooks/useChildren";

export const useRingMyToki = (childId: string, onUpdateChild: (id: string, updates: Partial<Child>) => Promise<unknown>) => {
  const [ringing, setRinging] = useState(false);
  const ring = async () => {
    setRinging(true);
    try {
      await onUpdateChild(childId, { alarm_test_at: new Date().toISOString() });
      toast.success("MyToki will ring in a moment, for up to 30 seconds. A tap or its button stops it.");
    } catch {
      toast.error("Couldn't reach MyToki. Please try again.");
    } finally {
      setRinging(false);
    }
  };
  return { ring, ringing };
};
