/**
 * "Give stars": how many, and an optional note saying why. The child sees the
 * note with the stars, once. One dialog for it, opened from the Rewards panel
 * (the + beside the balance) and from "Right now" on the child's day page.
 */
import { useEffect, useState } from "react";
import { Star } from "lucide-react";
import { toast } from "sonner";
import ParentNoteDialog from "@/components/ParentNoteDialog";
import { sendParentNote } from "@/hooks/useParentNotes";

interface Props {
  childId: string;
  open: boolean;
  onOpenChange: (open: boolean) => void;
  /** Adds stars to the balance (useChildren adjustChildCoins); it shows its own message if it fails. */
  onAdjustCoins: (delta: number) => Promise<unknown>;
}

const stepBtn =
  "flex h-11 w-12 items-center justify-center rounded-[14px] bg-focus-bg text-13 font-semibold text-focus-muted transition-colors " +
  "hover:bg-focus-surface disabled:opacity-50 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-focus-lavender";

const GiveStarsDialog = ({ childId, open, onOpenChange, onAdjustCoins }: Props) => {
  const [count, setCount] = useState(1);
  // Each opening starts at one star.
  useEffect(() => {
    if (open) setCount(1);
  }, [open]);

  const give = async (note: string) => {
    try {
      await onAdjustCoins(count);
      if (!(await sendParentNote(childId, note, { kind: "star", stars: count }))) {
        toast.error("Stars given, but the note didn't save.");
      }
    } catch (error) {
      console.error("Error giving stars:", error);
    }
  };

  return (
    <ParentNoteDialog
      open={open}
      onOpenChange={onOpenChange}
      title="Give stars"
      description="They see your note with the stars, then it goes away."
      noteLabel="Why? (optional)"
      placeholder="Thanks for helping with the dishes!"
      confirmLabel={`Give ${count} star${count === 1 ? "" : "s"}`}
      onConfirm={give}
    >
      <div className="flex items-center rounded-[20px] border border-focus-iris p-1">
        <button type="button" onClick={() => setCount(c => Math.max(1, c - 1))} disabled={count <= 1} aria-label="One star fewer" className={stepBtn}>−</button>
        <div className="flex flex-1 items-center justify-center gap-2" aria-live="polite">
          <Star className="w-4 h-4 text-focus-star fill-focus-star" strokeWidth={0} />
          <span className="text-20 font-semibold leading-9 text-focus-star">{count}</span>
          <span className="sr-only">stars</span>
        </div>
        <button type="button" onClick={() => setCount(c => Math.min(99, c + 1))} aria-label="One star more" className={stepBtn}>+</button>
      </div>
    </ParentNoteDialog>
  );
};

export default GiveStarsDialog;
