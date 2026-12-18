import { useState, useEffect, useCallback, useRef } from "react";
import { useParams, useNavigate } from "react-router-dom";
import { Button } from "@/components/ui/button";
import PetAvatar from "@/components/PetAvatar";
import TimeSqueeze from "@/components/TimeSqueeze";
import CircularTimer, { TimerStatus } from "@/components/CircularTimer";
import ChildTaskFocus from "@/components/ChildTaskFocus";
import { calculateTimeReserve } from "@/utils/timeReserve";
import TaskChecklistView from "@/components/TaskChecklistView";
import SlideToConfirm from "@/components/SlideToConfirm";
import StatusBadge from "@/components/StatusBadge";
import VisualTimeline from "@/components/VisualTimeline";
import CritterPet from "@/components/critters/CritterPet";
import Playtime from "@/components/pets/playtime/Playtime";
import { petLook, petNick } from "@/components/pets/petCatalog";
import { SLEEP_RE, SPORTS_RE, WIND_DOWN_RE, activityForTask, type PetActivity } from "@/components/pets/spriteClips";
import { personalityFor, pickFreeTimeActivity } from "@/components/pets/personality";
import PetFace from "@/components/pets/PetFace";
import AmbientClock from "@/components/AmbientClock";
import LoadingScreen from "@/components/LoadingScreen";
import ScheduleSoundCues from "@/components/ScheduleSoundCues";
import { sounds, unlockSounds } from "@/lib/sounds";
import SpinningWheel from "@/components/SpinningWheel";
import { wheelOptionsFor } from "@/lib/spinningWheel";
import { getTaskIcon } from "@/utils/taskIcon";
import { formatDuration } from "@/utils/formatDuration";
import { resolveDropStart } from "@/utils/dragSnap";
import { orderByAnchors } from "@/utils/afterAnchors";
import { displayDuration, displayStart, eventPhase, getReadyLength, withGetReadyTime } from "@/utils/eventWindow";
import RewardsShop from "@/components/RewardsShop";
import { ArrowLeft, ArrowRight, Coins, Star, Calendar, CircleDot, CalendarDays, Settings, ChevronRight, Check, CheckCircle2, ListChecks, AlertCircle, Shuffle, CloudOff, Undo2, Sunrise, Sun, Moon, Play, AlarmClock, Sofa, PartyPopper, Gift, Sparkles } from "lucide-react";
import { useChildren } from "@/hooks/useChildren";
import { useTasks } from "@/hooks/useTasks";
import { useTaskSessions } from "@/hooks/useTaskSessions";
import { useHolidays } from "@/hooks/useHolidays";
import { supabase } from "@/integrations/supabase/client";
import { broadcastCoins } from "@/utils/coinSync";
import { toast } from "sonner";
import { ensureSystemTasksExist, getSystemTaskScheduleForDay, isSystemTaskName, systemRowAddedOn } from "@/utils/systemTasks";
import { isBedtimeRoutine, tieDay } from "@/utils/dayTies";
import { clampScheduleOverlaps } from "@/utils/scheduleOverlap";
import { buildTodaysSchedule } from "@/utils/todaysSchedule";
import { applyFreeTime, applyLateMorning, applyMoreTime, applyNextNow, minuteOfDay, moreTimeByTask, morningUp, applyRunWindows, canPullForward, freeWindows, hhmm as hhmmOf, markMissed, pausedBy, runWindows, runningRemaining, startsByTask, toMin as minOf } from "@/utils/liveDay";
import { useFreeTimeGrants } from "@/hooks/useFreeTimeGrants";
import { useMoreTime } from "@/hooks/useMoreTime";
import { format } from 'date-fns';
import { cn } from "@/lib/utils";
import { lockParentMode } from "@/lib/parentLock";
import { isRestDate } from "@/utils/restDays";
import { realtimeChannel } from "@/lib/realtime";
import { onResync, resyncOnReconnect } from "@/lib/resync";
import { getPSTDate, getPSTDateString, getPSTTimeString, getPSTDayName } from '@/utils/pstDate';
import { AnimatePresence, motion } from "motion/react";
import { useMotionPrefs, springs, durations, staggerContainerVariants, staggerItemVariants, overlayMotion, sheetMotion } from "@/lib/motion";
import { displayModeFor, type DisplayMode } from "@/utils/displayMode";
import { speak } from "@/lib/speech";
import StarBadge from "@/components/StarBadge";
import ParentNoteOverlay from "@/components/ParentNoteOverlay";
import { useUnseenParentNotes } from "@/hooks/useParentNotes";
import { repeatEnded } from '@/utils/repeatEnds';

interface ChildInterfaceProps {
  childId?: string;
  /** Setup's preview: no parent lock, and these win over the child's settings. */
  preview?: { displayMode?: DisplayMode; scheduleOpen?: boolean };
}

const ChildInterface = ({ childId: propChildId, preview }: ChildInterfaceProps = {}) => {
  const { childId: paramChildId } = useParams();
  const navigate = useNavigate();

  const childId = propChildId || paramChildId;
  const { t: tMotion } = useMotionPrefs();
  const { children, loading: childrenLoading, loadError: childrenLoadError, refetch: refetchChildren, updateChildHappiness, updateChild } = useChildren();
  const { tasks, completions, completeTask, uncompleteTask, pendingCount, updateTask, getTasksWithCompletionStatus, refetch: refetchTasks } = useTasks(childId);
  const { sessions, startSession, endSession, getActiveSessionForTask } = useTaskSessions(childId);
  const { grants: freeTimeGrants } = useFreeTimeGrants(childId);
  const { adds: moreTime } = useMoreTime(childId);
  const { holidays, isHoliday } = useHolidays(childId);

  const [showSchedule, setShowSchedule] = useState(false);
  const [showRewardsShop, setShowRewardsShop] = useState(false);
  const [systemTasksReady, setSystemTasksReady] = useState(false);
  const [nextTapped, setNextTapped] = useState(false);
  const [petCelebrating, setPetCelebrating] = useState(false);
  // Name of a reward a grown-up just approved — drives the full-screen
  // celebration. Cleared after a few seconds.
  const [approvedReward, setApprovedReward] = useState<string | null>(null);
  // A grown-up's note (why stars came, why a reward was a no), shown once.
  const { current: parentNote, dismiss: dismissParentNote } = useUnseenParentNotes(childId);
  // Full-screen play with the rabbit; only reachable during free time. Holds
  // the free-time window it was opened in: when the schedule moves on
  // Playtime unmounts without closing itself, and a plain on/off flag then
  // popped it back up, full screen, in the next free-time window.
  const [playFor, setPlayFor] = useState<string | null>(null);
  // A chore just ticked, offered back for a few seconds in case the tap was
  // a mistake. Chores saving right now, so a second tap does nothing.
  const [recentChore, setRecentChore] = useState<{ id: string; name: string } | null>(null);
  const recentChoreTimer = useRef<number | null>(null);
  const choreSaving = useRef(new Set<string>());
  // The free-time window in which the child chose Biscuit over the wheel.
  // Free time opens on the wheel when there's one and the window is long
  // enough for what it picks; Biscuit is the other choice.
  const [petFor, setPetFor] = useState<string | null>(null);
  // Free-time windows whose "get ready" reminder already showed.
  const remindedFor = useRef(new Set<string>());
  // Snapshot of the just-completed task; while non-null, the active-task UI
  // stays frozen on this task so the celebration can play out
  // before the schedule advances.
  const [frozenTask, setFrozenTask] = useState<any>(null);
  // Finished early: the minutes saved, and the next task that can start
  // now instead of waiting for its time (utils/liveDay).
  const [earlyOffer, setEarlyOffer] = useState<{ savedMinutes: number; next: { id: string; name: string; icon?: string | null } | null } | null>(null);
  const earlyTimer = useRef<number | null>(null);
  const [returnGreeting, setReturnGreeting] = useState<{ id: number; text: string } | null>(null);
  const [, setTick] = useState(0);
  const hiddenAtRef = useRef<number | null>(null);
  const greetingIdRef = useRef(0);
  const freeTimeActivityRef = useRef<{ key: string; activity: PetActivity }>({ key: "", activity: "reading" });

  // Floating "+N" coin deltas. Each entry self-removes after its animation.
  const [coinDeltas, setCoinDeltas] = useState<{ id: number; amount: number }[]>([]);
  const prevCoinsRef = useRef<number | null>(null);
  const coinDeltaIdRef = useRef(0);

  // Per-day subtask completion state, keyed by taskId → set of subtask ids checked.
  // Persisted to localStorage so refresh/tab-switch doesn't lose state within the day.
  const subtaskStorageKey = `subtasks:${childId}:${getPSTDateString()}`;
  const loadSubtasks = (key: string): Record<string, string[]> => {
    try {
      const raw = window.localStorage.getItem(key);
      return raw ? JSON.parse(raw) : {};
    } catch {
      return {};
    }
  };
  // Ticks belong to one day. On a screen that never reloads, midnight used to
  // save yesterday's ticks under today's key, so routines started pre-ticked.
  const [subtaskState, setSubtaskState] = useState(() => ({ key: subtaskStorageKey, checked: loadSubtasks(subtaskStorageKey) }));
  if (subtaskState.key !== subtaskStorageKey) {
    setSubtaskState({ key: subtaskStorageKey, checked: loadSubtasks(subtaskStorageKey) });
  }
  const checkedSubtasks = subtaskState.key === subtaskStorageKey ? subtaskState.checked : {};

  // This device is showing a child's screen now: the grown-up side needs the
  // parent PIN again (if one is set).
  const isPreview = !!preview;
  useEffect(() => { if (!isPreview) lockParentMode(); }, [isPreview]);

  useEffect(() => {
    try {
      window.localStorage.setItem(subtaskState.key, JSON.stringify(subtaskState.checked));
      // Earlier days' ticks for this child are never read again.
      const prefix = `subtasks:${childId}:`;
      for (let i = window.localStorage.length - 1; i >= 0; i--) {
        const k = window.localStorage.key(i);
        if (k && k.startsWith(prefix) && k !== subtaskState.key) window.localStorage.removeItem(k);
      }
    } catch {
      /* ignore storage errors */
    }
  }, [subtaskState, childId]);

  const toggleSubtask = (taskId: string, subtaskId: string) => {
    setSubtaskState(prev => {
      const current = prev.checked[taskId] ?? [];
      const next = current.includes(subtaskId)
        ? current.filter(id => id !== subtaskId)
        : [...current, subtaskId];
      return { ...prev, checked: { ...prev.checked, [taskId]: next } };
    });
  };

  const child = children.find(c => c.id === childId);
  const tasksWithCompletion = getTasksWithCompletionStatus();

  const today = getPSTDateString();
  const todaysHoliday = isHoliday(today);

  // Watch the coin balance and spawn a floating "+N" delta on increase.
  useEffect(() => {
    const current = child?.currentCoins;
    if (current == null) return;
    const prev = prevCoinsRef.current;
    prevCoinsRef.current = current;
    if (prev == null || current <= prev) return;
    const id = ++coinDeltaIdRef.current;
    const amount = current - prev;
    setCoinDeltas((d) => [...d, { id, amount }]);
    const timeout = window.setTimeout(() => {
      setCoinDeltas((d) => d.filter((x) => x.id !== id));
    }, 1000);
    return () => window.clearTimeout(timeout);
  }, [child?.currentCoins]);

  // Close the reward loop: when a parent approves a request, take the stars
  // off and celebrate here the moment it happens. Deny needs no fanfare — the
  // shop shows a gentle "not this time" on the card.
  useEffect(() => {
    if (!childId) return;
    let cancelled = false;
    const celebrated = new Set<string>();
    // Requests we've seen waiting; polled as a fallback in case the realtime
    // update never arrives (device asleep, socket dropped).
    const pending = new Set<string>();
    const timers: number[] = [];

    // Re-read the balance from the database and push it to every view. The
    // parent's approve flips the status a moment before the stars come off,
    // so read again shortly after to land on the final number.
    const refreshCoins = async () => {
      const { data } = await supabase.from('children').select('current_coins').eq('id', childId).maybeSingle();
      if (!cancelled && data) broadcastCoins({ childId, balance: data.current_coins });
    };

    const onApproved = async (purchaseId: string, rewardId: string) => {
      pending.delete(purchaseId);
      if (celebrated.has(purchaseId)) return;
      celebrated.add(purchaseId);
      refreshCoins();
      timers.push(window.setTimeout(refreshCoins, 1500));
      const { data: reward } = await supabase.from('rewards').select('name').eq('id', rewardId).maybeSingle();
      if (cancelled) return;
      const name = reward?.name ?? 'Your reward';
      toast.success('You got your reward!', { description: `${name} is yours. Enjoy!`, icon: '🎁', duration: 6000 });
      setApprovedReward(name);
      setPetCelebrating(true);
      timers.push(window.setTimeout(() => {
        setApprovedReward(null);
        setPetCelebrating(false);
      }, 5000));
    };

    const poll = async () => {
      const { data } = await supabase
        .from('reward_purchases')
        .select('id, reward_id, status')
        .eq('child_id', childId)
        .in('status', ['pending', 'approved'])
        .order('purchased_at', { ascending: false })
        .limit(20);
      if (cancelled || !data) return;
      for (const row of data) {
        if (row.status === 'pending') pending.add(row.id);
        else if (pending.has(row.id)) onApproved(row.id, row.reward_id);
      }
    };
    poll();
    const interval = window.setInterval(() => { if (pending.size > 0) poll(); }, 4000);

    const channel = realtimeChannel(`reward-outcomes-${childId}`)
      .on(
        'postgres_changes',
        { event: '*', schema: 'public', table: 'reward_purchases', filter: `child_id=eq.${childId}` },
        payload => {
          if (payload.eventType === 'DELETE') return;
          const row = payload.new as { id: string; reward_id: string; status: string };
          const was = (payload.old as { status?: string })?.status;
          if (row.status === 'pending') pending.add(row.id);
          // A grown-up said yes to an ask (UPDATE), or redeemed one for them
          // from the parent app (INSERT, already approved).
          else if (row.status === 'approved' && (payload.eventType === 'INSERT' || was !== 'approved')) onApproved(row.id, row.reward_id);
          else pending.delete(row.id);
        },
      )
      .subscribe(resyncOnReconnect());
    const stopResync = onResync(poll);
    return () => {
      cancelled = true;
      window.clearInterval(interval);
      timers.forEach(window.clearTimeout);
      supabase.removeChannel(channel);
      stopResync();
    };
  }, [childId]);

  // Sound cues. Audio needs a user gesture first, so unlock on the first
  // pointer event; after that the cues fire from schedule changes alone.
  useEffect(() => {
    const unlock = () => unlockSounds();
    window.addEventListener('pointerdown', unlock, { passive: true });
    return () => window.removeEventListener('pointerdown', unlock);
  }, []);

  useEffect(() => {
    if (approvedReward) sounds.approved();
  }, [approvedReward]);

  // Ensure system tasks exist
  useEffect(() => {
    if (!childId) return;
    const setup = async () => {
      try {
        await ensureSystemTasksExist(childId);
        setSystemTasksReady(true);
        refetchTasks();
      } catch {
        setSystemTasksReady(true);
      }
    };
    setup();
  }, [childId]);

  // Tick every second for live timers
  useEffect(() => {
    const interval = setInterval(() => setTick(prev => prev + 1), 1000);
    return () => clearInterval(interval);
  }, []);

  // Refetch data when tab becomes visible (fixes stale state after overnight)
  useEffect(() => {
    const handleVisibility = () => {
      if (document.visibilityState === 'hidden') {
        hiddenAtRef.current = Date.now();
      } else {
        refetchTasks();
        if (hiddenAtRef.current && Date.now() - hiddenAtRef.current >= 15_000) {
          setReturnGreeting({ id: ++greetingIdRef.current, text: `You’re back!` });
          window.setTimeout(() => setReturnGreeting(null), 2800);
        }
        hiddenAtRef.current = null;
      }
    };
    document.addEventListener('visibilitychange', handleVisibility);
    return () => document.removeEventListener('visibilitychange', handleVisibility);
  }, []);

  if (childrenLoading) {
    return <LoadingScreen label="Getting ready…" fullScreen={!propChildId} />;
  }

  if (!child) {
    // Couldn't load (offline, server down) is not "this child was removed":
    // show a friendly face and keep trying instead of a dead end.
    if (childrenLoadError) {
      return <ConnectionTrouble fullScreen={!propChildId} onRetry={refetchChildren} />;
    }
    return (
      <div className={`${!propChildId ? 'min-h-dvh' : ''} bg-focus-bg p-4`}>
        <div className="max-w-2xl mx-auto text-center py-16">
          <p className="text-focus-muted text-14">Child Not Found</p>
          {!propChildId && (
            <Button variant="outline" onClick={() => navigate("/kids")} className="mt-3 rounded-full" size="sm">
              Back
            </Button>
          )}
        </div>
      </div>
    );
  }

  if (!systemTasksReady) {
    return <LoadingScreen label="Getting your day ready…" fullScreen={!propChildId} />;
  }

  const isRestDay = isRestDate(child, today);

  // Get current time in PST
  const getCurrentTime = getPSTDate;

  // Context-aware pet message. Returns null when no special message is needed.
  const getPetMessage = (): string | null => {
    if (!activeTask || !isActiveTaskOverdue() || !activeTask.is_important) return null;
    return timeReserve.reserve ? `You've got this!` : null;
  };

  const formatTime = (timeString?: string) => {
    if (!timeString) return '';
    const [hours, minutes] = timeString.split(':');
    const hour = parseInt(hours);
    const ampm = hour >= 12 ? 'pm' : 'am';
    const displayHour = hour === 0 ? 12 : hour > 12 ? hour - 12 : hour;
    return `${displayHour}:${minutes}${ampm}`;
  };

  // Seconds → "MM:SS" (or "-MM:SS" when negative).
  const formatRemaining = (seconds: number) => {
    const neg = seconds < 0;
    const s = Math.abs(seconds);
    const hours = Math.floor(s / 3600);
    const minutes = Math.floor((s % 3600) / 60);
    const secs = s % 60;
    const sign = neg ? '-' : '';
    if (hours > 0) return `${sign}${hours}:${minutes.toString().padStart(2, '0')}:${secs.toString().padStart(2, '0')}`;
    return `${sign}${minutes}:${secs.toString().padStart(2, '0')}`;
  };

  // Build today's schedule (src/utils/todaysSchedule.ts: the Circle runs on the same day)
  const getTodaysSchedule = () => buildTodaysSchedule({ tasksWithCompletion, child, holidays, todaysHoliday });

  // Setup's preview jumps the clock to a time of day: whatever ended before
  // then counts as done, as if the day had gone to plan.
  // What the child did today: Start taps and "next now" pulls.
  const startMarks = startsByTask(sessions);
  const nowMinLive = (() => { const [h, m] = getPSTTimeString().split(':').map(Number); return h * 60 + m; })();
  const plannedSchedule = (() => {
    // Free time a grown-up gave makes room in the day (utils/liveDay applyFreeTime).
    // The morning starts when the child does: laid out from when they got up, or from now while it waits.
    const today = getTodaysSchedule();
    const wakeDone = completions.find(c => c.task_id === today.find(t => t.name === 'Wake Up')?.id);
    const late = applyLateMorning(today, morningUp(today, startMarks, nowMinLive).up, wakeDone ? minuteOfDay(wakeDone.completed_at) : null);
    const planned = applyFreeTime(applyMoreTime(applyNextNow(late, startMarks), moreTimeByTask(moreTime, getPSTDateString())), freeWindows(freeTimeGrants, getPSTDateString()));
    if (!preview) return planned;
    const now = getPSTDate();
    const nowMin = now.getHours() * 60 + now.getMinutes();
    return planned.map(t => {
      if (t.isCompleted || t.type === 'floating' || !t.scheduled_time || !t.duration) return t;
      const [h, m] = t.scheduled_time.slice(0, 5).split(':').map(Number);
      return h * 60 + m + t.duration <= nowMin ? { ...t, isCompleted: true } : t;
    });
  })();
  // A task waiting for its Start tap, or started, takes its full length from
  // the press: its window stretches to hold the wait and any meal in the way.
  const liveWindows = runWindows(plannedSchedule, startMarks, nowMinLive);
  const liveSchedule = applyRunWindows(plannedSchedule, liveWindows);
  const timeReserve = calculateTimeReserve(liveSchedule, completions, getCurrentTime());
  // Keep the original end fixed: time given up to a late day delays the start
  // of a task set to "shorten" or "skip if needed" (fun time included).
  const todaysSchedule = markMissed(liveSchedule.map(task => {
    const lost = timeReserve.losses[task.id] || 0;
    if (!lost || !task.scheduled_time || !task.duration) return task;
    const [h, m] = task.scheduled_time.split(':').map(Number);
    const lostMinutes = Math.min(task.duration, Math.ceil(lost / 60));
    const start = h * 60 + m + lostMinutes;
    return { ...task, duration: task.duration - lostMinutes,
      scheduled_time: `${Math.floor(start / 60).toString().padStart(2, '0')}:${Math.floor(start % 60).toString().padStart(2, '0')}` };
  }), liveWindows);

  // Today's wake-up time, per-day changes included. The profile's wake_time
  // is only the default: a 9:00 Saturday must not wake the rabbit at 7.
  const wakeTimeToday = (todaysSchedule.find(t => t.name === 'Wake Up')?.scheduled_time || child.wake_time || '07:00').slice(0, 5);

  // Progress — measured against today's schedule only (it used to count every
  // task the child ever had, which pinned the pet at one mood forever).
  const completedTasks = todaysSchedule.filter(t => t.isCompleted).length;
  const totalTasks = todaysSchedule.length;
  const progressPercent = totalTasks > 0 ? (completedTasks / totalTasks) * 100 : 0;

  // Pet "energy": only ever climbs during the day. The child never sees a
  // number, and the pet never gets sadder — decision: always encouraging.
  const calculateHappiness = () => {
    const fromToday = progressPercent >= 60 ? 95 : completedTasks > 0 ? 70 : 50;
    return Math.max(child?.petHappiness ?? 0, fromToday);
  };

  // Get today's chores (floating tasks)
  const getTodaysChores = () => {
    const currentDay = getPSTDayName();
    const todayStr = getPSTDateString();
    return tasksWithCompletion.filter(task => {
      if (task.type !== 'floating') return false;
      if (!task.is_active) return false;
      // Repeating chores show on their weekdays; one-offs pin to a date.
      if (task.is_recurring && task.recurring_days?.length) {
        return task.recurring_days.includes(currentDay) && !task.excluded_dates?.includes(todayStr) && !repeatEnded(task, todayStr);
      }
      if (task.task_date) return task.task_date === todayStr;
      // Legacy fallback: chores added before task_date existed pin to created_at.
      if (task.created_at) {
        const createdDate = format(new Date(task.created_at), 'yyyy-MM-dd');
        return createdDate === todayStr;
      }
      return false;
    });
  };

  const todaysChores = getTodaysChores();

  // Chores whose window covers the current PST time. Completed chores stay
  // in the list (rendered as struck-through) so the kid can see what they've
  // done — they don't vanish on tap.
  const getActiveWindowChores = () => {
    const now = getPSTTimeString();
    const [nh, nm] = now.split(':').map(Number);
    const nowMin = nh * 60 + nm;
    return todaysChores.filter(task => {
      // Anytime chores (no window) — surface them whenever the kid is on
      // the main view; they're optional but visible.
      if (!task.window_start && !task.window_end) return true;
      const [sh, sm] = (task.window_start || '00:00').split(':').map(Number);
      const [eh, em] = (task.window_end || '23:59').split(':').map(Number);
      const startMin = sh * 60 + sm;
      const endMin = eh * 60 + em;
      return nowMin >= startMin && nowMin <= endMin;
    });
  };

  // Check if the day is over (past the last *timed* task's end time).
  // Untimed chores (rendered as "Today") sort to the end of the schedule
  // but mustn't trigger bedtime mode at midnight.
  const isDayOver = () => {
    const timed = todaysSchedule.filter(
      t => t.scheduled_time && t.scheduled_time.toString().trim() !== '',
    );
    if (timed.length === 0) return false;
    const currentTimeString = getPSTTimeString();

    const lastTask = timed[timed.length - 1];
    const lastTime = lastTask.scheduled_time!.slice(0, 5);
    const [lh, lm] = lastTime.split(':').map(Number);
    const lastEnd = lh * 60 + lm + (lastTask.duration || 0);
    const lastEndStr = `${Math.floor(lastEnd / 60).toString().padStart(2, '0')}:${(lastEnd % 60).toString().padStart(2, '0')}`;

    return currentTimeString >= lastEndStr;
  };

  const dayOver = isDayOver();

  // The last 40 minutes before bedtime: the rabbit starts yawning on its own.
  const drowsy = (() => {
    const bed = todaysSchedule.find(t => isBedtimeRow(t.name))?.scheduled_time;
    if (!bed) return false;
    const [bh, bm] = bed.slice(0, 5).split(':').map(Number);
    const [nh, nm] = getPSTTimeString().split(':').map(Number);
    const until = bh * 60 + bm - (nh * 60 + nm);
    return until > 0 && until <= 40;
  })();

  // Simplified categorization: current (in-progress) + upcoming
  // A task is "current" only when current time is within its time window
  // Otherwise it's upcoming and we show free time
  const categorizeTasks = () => {
    if (dayOver) return { current: null as any, upcoming: [] as any[], freeTimeUntil: '', stillToDo: [] as any[] };

    const currentTimeString = getPSTTimeString();
    const [nowH, nowM] = currentTimeString.split(':').map(Number);
    const nowMinutes = nowH * 60 + nowM;

    // Exclude floating/chore tasks — they're rendered separately as chore
    // tiles via getActiveWindowChores() and should never become the "active" task.
    const incompleteTasks = todaysSchedule.filter(t => !t.isCompleted && t.type !== 'floating' && !t.missed);

    let current: (typeof incompleteTasks)[0] | null = null;
    const upcoming: typeof incompleteTasks = [];
    const overdueImportant: typeof incompleteTasks = [];
    let freeTimeUntil = '';

    for (const task of incompleteTasks) {
      const taskTime = (task.scheduled_time || '00:00').slice(0, 5);
      const [h, m] = taskTime.split(':').map(Number);
      const taskStartMinutes = h * 60 + m;
      // Chores (floating) use window_end for their time window, since they
      // have no duration — duration is undefined for chores.
      let endMinutes: number;
      if (task.type === 'floating' && task.window_end) {
        const [eh, em] = task.window_end.split(':').map(Number);
        endMinutes = eh * 60 + em;
      } else {
        const taskDuration = task.duration || 0;
        endMinutes = taskStartMinutes + taskDuration;
      }
      const taskEndTime = `${Math.floor(endMinutes / 60).toString().padStart(2, '0')}:${(endMinutes % 60).toString().padStart(2, '0')}`;

      // Task's window has fully passed
      if (currentTimeString >= taskEndTime) {
        // Important tasks stay in play — the child still has to do them.
        if (task.is_important) overdueImportant.push(task);
        continue;
      }

      // Task is "current" if we're within its time window (start <= now < end)
      if (!current && nowMinutes >= taskStartMinutes && nowMinutes < endMinutes) {
        current = task;
      } else {
        upcoming.push(task);
        // If no current task yet, note the free time until this next task
        if (!current && !freeTimeUntil) {
          freeTimeUntil = taskTime;
        }
      }
    }

    // A started (or waiting) task stops for a meal or event: that row takes
    // the screen and the task carries on after it.
    if (current && liveWindows.has(current.id)) {
      const pauser = pausedBy(liveWindows.get(current.id), nowMinutes);
      const row = pauser ? upcoming.find(t => t.id === pauser) : undefined;
      if (row) {
        const paused = current;
        current = row;
        upcoming.splice(upcoming.indexOf(row), 1);
        upcoming.unshift(paused);
      }
    }

    // Done with the bedtime routine (finished early, or its time is up) and
    // bed is next: straight to bed, no free time in between.
    if (!current && upcoming[0] && isBedtimeRow(upcoming[0].name)) {
      const startOf = (t: { scheduled_time?: string | null }) => {
        const [sh, sm] = (t.scheduled_time || '00:00').slice(0, 5).split(':').map(Number);
        return sh * 60 + sm;
      };
      const bedStart = startOf(upcoming[0]);
      const before = todaysSchedule
        .filter(t => t.type !== 'floating' && t.scheduled_time && startOf(t) < bedStart)
        .pop();
      if (before && isBedtimeRoutine(before.name) && (before.isCompleted || nowMinutes >= startOf(before))) {
        current = upcoming.shift()!;
        freeTimeUntil = '';
      }
    }

    // Keep the unfinished activity in focus while the wall-clock schedule
    // continues underneath it. Bedtime remains a fixed end to the day, and so
    // does an event: the game starts when it starts.
    const sorted = [...overdueImportant].sort((a, b) =>
      (a.scheduled_time || '').localeCompare(b.scheduled_time || '')
    );
    let stillToDo = sorted;
    if (sorted.length > 0 && !isBedtimeRow(current?.name) && !current?.is_event) {
      if (current) upcoming.unshift(current);
      current = sorted[0];
      stillToDo = sorted.slice(1);
    }

    return { current, upcoming: upcoming.slice(0, 3), freeTimeUntil, stillToDo };
  };

  const { current: activeTask, upcoming: upcomingTasks, freeTimeUntil, stillToDo } = categorizeTasks();
  // The "focus" task — the in-progress task if any, otherwise the next upcoming task.
  // Used to highlight the "current" row in Today's Schedule so both children see
  // a consistent view regardless of whether a task is actively running.
  const focusTask = activeTask || upcomingTasks[0] || null;

  // Compute countdown for the free-time window (when no task is currently active).
  // total = length of the free-time window, remaining = seconds until the next task starts.
  const getFreeTimeCountdown = () => {
    if (activeTask || !upcomingTasks[0]) return null;
    const nextTask = upcomingTasks[0];
    if (!nextTask.scheduled_time) return null;

    const now = getCurrentTime();
    const secondsNow = now.getHours() * 3600 + now.getMinutes() * 60 + now.getSeconds();
    const gap = timeReserve.freeWindows.find(window => secondsNow >= window.originalStart && secondsNow < window.end);
    // Spent reserve is not offered again as a fresh free-time window.
    if (gap && secondsNow < gap.start) return null;
    if (gap) return { total: gap.end - gap.start, remaining: gap.end - secondsNow, nextTask };
    const spentActivity = plannedSchedule.some(task => {
      if (!task.scheduled_time || !task.duration || !timeReserve.losses[task.id]) return false;
      const [h, m] = task.scheduled_time.split(':').map(Number);
      const start = (h * 60 + m) * 60;
      return secondsNow >= start && secondsNow < start + timeReserve.losses[task.id];
    });
    if (spentActivity) return null;
    const [nh, nm] = nextTask.scheduled_time.split(':').map(Number);
    const nextStart = new Date(now);
    nextStart.setHours(nh, nm, 0, 0);

    // Window start = end of previous completed/passed task, or child's wake time
    const incomplete = todaysSchedule.filter(t => !t.isCompleted);
    const nextIdx = incomplete.findIndex(t => t.id === nextTask.id);
    let windowStart: Date;
    if (nextIdx > 0) {
      const prev = incomplete[nextIdx - 1];
      const [ph, pm] = (prev.scheduled_time || '06:00').split(':').map(Number);
      windowStart = new Date(now);
      windowStart.setHours(ph, pm + (prev.duration || 0), 0, 0);
    } else {
      // Use today's wake time instead of a hardcoded 6 AM
      const [wh, wm] = wakeTimeToday.split(':').map(Number);
      windowStart = new Date(now);
      windowStart.setHours(wh, wm, 0, 0);
    }

    // If window started in the past, clamp to now so the bar doesn't show
    // absurdly long free-time durations (e.g. 7+ hours from wake to first task).
    if (windowStart.getTime() < now.getTime()) {
      windowStart = now;
    }

    const total = Math.max(60, Math.floor((nextStart.getTime() - windowStart.getTime()) / 1000));
    const remaining = Math.max(0, Math.floor((nextStart.getTime() - now.getTime()) / 1000));
    return { total, remaining, nextTask };
  };

  const freeTimeCountdown = getFreeTimeCountdown();

  // Pet context for the quiet spaces between tasks. It plays during longer
  // breaks, then looks up as the next scheduled activity gets close.
  // Games (and the wheel) stop five minutes before the next thing: that
  // stretch is for getting ready. A child already playing is waved off.
  const playSecondsLeft = freeTimeCountdown ? freeTimeCountdown.remaining - GET_READY_SECONDS : 0;
  const canPlay = playSecondsLeft > 0;
  const petIsCheckingClock = !!freeTimeCountdown && !canPlay;
  const nowMinutes = (() => {
    const [h, m] = getPSTTimeString().split(':').map(Number);
    return h * 60 + m;
  })();
  // Getting ready for an event, or at the event itself.
  const activePhase = activeTask ? eventPhase(activeTask, nowMinutes) : null;
  const wakeMinutes = (() => {
    const [h, m] = wakeTimeToday.split(':').map(Number);
    return h * 60 + m;
  })();
  const beforeWake = nowMinutes < wakeMinutes;
  // Night: before wake-up with nothing scheduled yet. The screen is a quiet
  // sleeping rabbit, not hours of "Free Time" with games and chores.
  const sleepTime = beforeWake && !activeTask && !frozenTask && !dayOver && !isRestDay;
  // Nothing timed today at all (only chores, or an empty day): "all done"
  // would be wrong from the first minute, so it reads as a free day.
  const hasTimedTasks = todaysSchedule.some(t => t.type !== 'floating');

  // Free-time windows for Today's Schedule: the gaps left between one timed
  // task finishing and the next one starting. Only real breaks get a row, and
  // only when the earlier task has a length — otherwise "Bedtime routine",
  // which deliberately shows no duration, would invent free time before bed.
  /** A schedule row is either a real task or a free-time gap between two of them. */
  type ScheduleRowItem =
    | { kind: 'task'; task: (typeof todaysSchedule)[number] }
    | { kind: 'free'; id: string; startMin: number; durationMin: number };

  const scheduleRows: ScheduleRowItem[] = (() => {
    const FREE_TIME_MIN_MINUTES = 15;
    const startOf = (t: { scheduled_time?: string | null }) => {
      if (!t.scheduled_time) return null;
      const [h, m] = t.scheduled_time.slice(0, 5).split(':').map(Number);
      return h * 60 + m;
    };
    const rows: ScheduleRowItem[] = [];
    todaysSchedule.forEach((task, i) => {
      rows.push({ kind: 'task', task });
      const next = todaysSchedule[i + 1];
      if (!next) return;
      const start = startOf(task);
      const nextStart = startOf(next);
      if (start === null || nextStart === null) return;
      const duration = task.duration ?? 0;
      if (duration <= 0) return;
      const gapStart = start + duration;
      const gapMinutes = nextStart - gapStart;
      if (gapMinutes < FREE_TIME_MIN_MINUTES) return;
      // The bedtime routine runs straight into bed.
      if (isBedtimeRoutine(task.name) && isBedtimeRow(next.name)) return;
      rows.push({ kind: 'free', id: `free-${task.id}`, startMin: gapStart, durationMin: gapMinutes });
    });
    return rows;
  })();

  // Pick once per free-time block so the pet has a believable activity rather
  // than changing its mind on every one-second timer render.
  const freeTimeKey = freeTimeCountdown?.nextTask.id ?? "after-tasks";
  const playKey = `${today}:${freeTimeKey}`;
  if (freeTimeActivityRef.current.key !== freeTimeKey) {
    // Never a screen: reading, a ball, crayons, bubbles or a leaf outside.
    // Each child's rabbit has its favourites, so siblings side by side
    // usually do different things.
    freeTimeActivityRef.current = {
      key: freeTimeKey,
      activity: pickFreeTimeActivity(personalityFor(child.id)),
    };
  }

  const promptForTask = (name: string): string | null => {
    const normalized = name.toLowerCase();
    if (WIND_DOWN_RE.test(normalized)) return "Let’s get cozy for bed!";
    if (SPORTS_RE.test(normalized)) return "Let’s get moving!";
    if (/school|class|lesson|learn/.test(normalized)) return "Let’s learn together!";
    if (/wake|morning/.test(normalized)) return "Good morning!";
    if (/breakfast|lunch|dinner|snack|meal/.test(normalized)) return "Let’s eat together!";
    if (/brush|teeth|tooth/.test(normalized)) return "Brush, brush, brush!";
    if (/read|book|homework|study/.test(normalized)) return "I’ll do it with you!";
    return null;
  };

  const petMoodForTask = (name: string) => {
    const normalized = name.trim().toLowerCase();
    if (/wake|morning/.test(normalized)) return 'excited' as const;
    // The bedtime routine is awake and yawning; only Bedtime (or a nap) sleeps.
    if (WIND_DOWN_RE.test(normalized)) return 'drowsy' as const;
    if (SLEEP_RE.test(normalized)) return 'sleep' as const;
    return drowsy ? 'drowsy' as const : 'happy' as const;
  };

  const getTodaysTaskCompletion = () => {
    const completedCount = todaysSchedule.filter(task => task.isCompleted).length;
    return { completed: completedCount, total: todaysSchedule.length };
  };

  // Is the current active task overdue — its scheduled window has fully passed
  // but it's still in play (only important tasks reach this state; others
  // auto-advance to the next task).
  const secondsOfNow = () => {
    const now = getCurrentTime();
    return now.getHours() * 3600 + now.getMinutes() * 60 + now.getSeconds();
  };
  const activeLive = activeTask ? liveWindows.get(activeTask.id) : undefined;
  const isActiveTaskOverdue = () => {
    if (!activeTask || !activeTask.scheduled_time || !activeTask.duration) return false;
    // Started by the child: over once its full length has run (pauses aside).
    if (activeLive) return !activeLive.waiting && runningRemaining(activeLive, secondsOfNow()) < 0;
    const nowStr = getPSTTimeString();
    const [h, m] = activeTask.scheduled_time.split(':').map(Number);
    const endMin = h * 60 + m + activeTask.duration;
    const endStr = `${Math.floor(endMin / 60).toString().padStart(2, '0')}:${(endMin % 60).toString().padStart(2, '0')}`;
    return nowStr >= endStr;
  };

  // Calculate remaining time for active task. For important tasks the value
  // is allowed to go negative — the timer keeps counting into overtime so the
  // child sees the shrinking free-time window visually.
  const getActiveTaskRemainingTime = () => {
    if (!activeTask || !activeTask.scheduled_time || !activeTask.duration) return 0;
    if (activeLive) {
      // Waiting: the whole length is still ahead. Started: it runs from the press.
      if (activeLive.waiting) return (activeLive.plannedEnd - activeLive.plannedStart) * 60;
      const seconds = Math.floor(runningRemaining(activeLive, secondsOfNow()));
      return activeTask.is_important ? seconds : Math.max(0, seconds);
    }

    const currentTime = getCurrentTime();
    const [taskHours, taskMinutes] = activeTask.scheduled_time.split(':').map(Number);
    const taskStartDate = new Date(currentTime);
    taskStartDate.setHours(taskHours, taskMinutes, 0, 0);

    const taskEndDate = new Date(taskStartDate.getTime() + activeTask.duration * 60 * 1000);
    const seconds = Math.floor((taskEndDate.getTime() - currentTime.getTime()) / 1000);

    // Important tasks run into negative (overtime) until the child taps Done.
    if (activeTask.is_important) return seconds;
    // Non-important tasks clamp at zero; handleTimerComplete auto-advances.
    return Math.max(0, seconds);
  };

  const getTimerStatus = (): TimerStatus => {
    if (!activeTask || !activeTask.scheduled_time || !activeTask.duration) return "on-track";
    const remaining = getActiveTaskRemainingTime();
    const fraction = remaining / (activeTask.duration * 60);
    if (fraction < 0.1) return "critical";
    return "on-track";
  };

  // Handle "I'm done" — any task can be finished early. Whatever is left of
  // its window becomes free time (calculateTimeReserve frees it from the
  // moment it was done), so the screen moves straight to Free Time.
  const handleNextTap = async () => {
    if (!activeTask) return;

    // Micro animation
    setNextTapped(true);
    setTimeout(() => setNextTapped(false), 400);

    // Freeze the current task on screen while the pet celebrates, then
    // advance. Kept short — a long hold made the child wait on a static
    // screen before the next task appeared.
    // Done early with a next task that can move: the saved minutes are theirs
    // as free time, or the next task can start right now (utils/liveDay).
    const savedMinutes = Math.max(0, Math.floor(getActiveTaskRemainingTime() / 60));
    const next = upcomingTasks[0];
    const offerNext = !!next && savedMinutes >= 1 && !isBedtimeRow(next.name)
      && canPullForward(next, startMarks) && minOf(next.scheduled_time) > nowMinLive;
    const offer = savedMinutes >= 1 ? { savedMinutes, next: offerNext ? next : null } : null;
    setEarlyOffer(offer);
    const CELEBRATE_MS = offerNext ? 8000 : 3000;
    setFrozenTask(activeTask);
    setPetCelebrating(true);
    if (earlyTimer.current) window.clearTimeout(earlyTimer.current);
    earlyTimer.current = window.setTimeout(() => {
      setPetCelebrating(false);
      setFrozenTask(null);
      setEarlyOffer(null);
    }, CELEBRATE_MS);

    await markDone(activeTask);
    const session = getActiveSessionForTask(activeTask.id);
    if (session) endSession(session.id, Math.max(0, Math.round((Date.now() - new Date(session.started_at).getTime()) / 1000))).catch(() => undefined);
  };

  /** "Next now": the next task starts this minute and the ones behind it move up (utils/liveDay). */
  const startNextNow = async (task: { id: string }) => {
    if (earlyTimer.current) window.clearTimeout(earlyTimer.current);
    setEarlyOffer(null);
    setFrozenTask(null);
    setPetCelebrating(false);
    try {
      sounds.start();
      await startSession(task.id, 'next_now');
    } catch (error) {
      console.error('Error starting next task:', error);
    }
  };

  /** The Start tap on a task that waits for one: its timer runs from now. */
  const startWaiting = async (task: { id: string }) => {
    try {
      sounds.start();
      await startSession(task.id, 'start');
    } catch (error) {
      console.error('Error starting task:', error);
    }
  };

  /** Take the saved minutes as free time: the celebration ends, the day goes on. */
  const takeFreeTime = () => {
    if (earlyTimer.current) window.clearTimeout(earlyTimer.current);
    setEarlyOffer(null);
    setFrozenTask(null);
    setPetCelebrating(false);
  };

  /**
   * Record a task or chore as done. Never pays stars — only a grown-up gives
   * those, from the parent app. Routine tasks are still never required: one
   * that isn't checked off simply flows by with the clock.
   */
  const markDone = async (task: { id: string; duration?: number | null }) => {
    try {
      sounds.done();
      await completeTask(task.id, 0, task.duration ?? 0);
      await updateChildHappiness(child.id, calculateHappiness());
    } catch (error) {
      console.error('Error completing task:', error);
    }
  };

  const markChoreDone = async (chore: { id: string; name: string; isCompleted?: boolean }) => {
    // Done is done, apart from the few seconds after the tap (below). A second
    // tap while the first is saving does nothing: no second row, no second
    // sound.
    if (chore.isCompleted || choreSaving.current.has(chore.id)) return;
    choreSaving.current.add(chore.id);
    setPetCelebrating(true);
    window.setTimeout(() => setPetCelebrating(false), 3000);
    setRecentChore({ id: chore.id, name: chore.name });
    if (recentChoreTimer.current) window.clearTimeout(recentChoreTimer.current);
    recentChoreTimer.current = window.setTimeout(() => setRecentChore(null), 6000);
    try {
      await markDone({ id: chore.id, duration: 0 });
    } finally {
      choreSaving.current.delete(chore.id);
    }
  };

  // A mistaken tap can be taken back right away. After that only a grown-up
  // can change it (stars only ever come from them, so nothing is gamed).
  const undoRecentChore = async () => {
    if (!recentChore) return;
    const { id } = recentChore;
    setRecentChore(null);
    setPetCelebrating(false);
    await uncompleteTask(id);
  };

  /** Chore tiles for whatever state the screen is in (they used to vanish in some). */
  const renderChores = (className?: string) => {
    const activeChores = getActiveWindowChores();
    if (activeChores.length === 0) return null;
    return (
      <div className={cn("w-full flex flex-col gap-2.5", className)}>
        {picture
          ? <ListChecks className="w-6 h-6 text-focus-lavender" aria-label="Chores" />
          : <p className="text-16 font-semibold text-focus-text leading-none">Chores</p>}
        <div className="w-full grid grid-cols-3 gap-2">
          {activeChores.map(chore => {
            const done = !!chore.isCompleted;
            return (
              <button
                key={chore.id}
                type="button"
                onClick={() => markChoreDone(chore)}
                aria-pressed={done}
                className={cn(
                  "min-h-20 min-w-0 flex flex-col items-center justify-center gap-1.5 px-2 py-2.5 rounded-[18px] transition-colors",
                  done
                    ? "bg-focus-lavender text-focus-sheet hover:bg-focus-lavender/90"
                    : "bg-focus-surface text-focus-text hover:bg-focus-raised",
                )}
              >
                {done ? (
                  <Check className={picture ? "w-8 h-8 text-focus-bg" : "w-5 h-5 text-focus-bg"} strokeWidth={picture ? 3 : 2} />
                ) : picture ? (
                  getTaskIcon(chore.name, "w-8 h-8 text-focus-text", chore.icon)
                ) : (
                  <Sparkles className="w-4 h-4 text-focus-muted" aria-hidden />
                )}
                <span className="w-full text-13 text-center leading-[17px] break-words">
                  {chore.name}
                </span>
              </button>
            );
          })}
        </div>
        <AnimatePresence>
          {recentChore && activeChores.some(c => c.id === recentChore.id) && (
            <motion.button
              type="button"
              onClick={undoRecentChore}
              className="self-center mt-sp-1 flex items-center gap-1.5 min-h-11 px-4 rounded-pill bg-focus-surface text-13 text-focus-muted hover:text-focus-text"
              initial={{ opacity: 0, y: -4 }}
              animate={{ opacity: 1, y: 0 }}
              exit={{ opacity: 0 }}
              transition={tMotion({ duration: durations.quick })}
            >
              <Undo2 className={picture ? "w-6 h-6" : "w-4 h-4"} aria-hidden />
              <span className={words}>Oops, Not Done Yet</span>
            </motion.button>
          )}
        </AnimatePresence>
      </div>
    );
  };

  /** "Next · Soccer Practice · 4:00pm" — the Figma Next Task row. */
  const renderNext = (next: { name: string; icon?: string | null; scheduled_time?: string | null; event_start?: string | null }) => (
    <div className="w-full min-h-14 flex items-center justify-between gap-sp-3">
      <div className="flex flex-col gap-1 min-w-0">
        {picture
          ? <ArrowRight className="w-6 h-6 text-focus-muted" aria-label="Next" />
          : <span className="text-14 text-focus-muted">Next</span>}
        <div className="flex items-center gap-2 min-w-0">
          {picture && (
            <span className="shrink-0 w-10 h-10 rounded-[14px] bg-focus-surface flex items-center justify-center">
              {getTaskIcon(next.name, "w-6 h-6 text-focus-text", next.icon)}
            </span>
          )}
          <span className={cn(picture ? "text-18" : "text-[17px]", "font-semibold text-focus-text truncate")}>{next.name}</span>
        </div>
      </div>
      {displayStart(next) && (
        <StatusBadge variant="time">{formatTime(displayStart(next)!)}</StatusBadge>
      )}
    </div>
  );

  // Timer hits zero. Regular tasks simply flow to the next one by the clock
  // (categorizeTasks drops them once their window ends) — nothing is recorded
  // as done or missed, because nobody had to check them off. Important tasks
  // stay pinned until the child holds Done.
  const handleTimerComplete = () => {
    // Intentionally a no-op; the one-second tick re-categorizes the schedule.
  };

  // Picture view: big pictures, the day in blocks, spoken prompts. Detailed
  // view: exact times and a line about each task.
  const mode: DisplayMode = preview?.displayMode ?? displayModeFor(child);
  const picture = mode === 'picture';
  const scheduleOpen = preview?.scheduleOpen ?? showSchedule;
  const placedStart = (task: { id: string; scheduled_time?: string | null }) =>
    todaysSchedule.find(t => t.id === task.id)?.scheduled_time ?? task.scheduled_time ?? null;
  const timeRange = (start: string | null | undefined, minutes?: number | null, withLength = true) => {
    if (!start) return undefined;
    const [h, m] = start.slice(0, 5).split(':').map(Number);
    const end = h * 60 + m + (minutes ?? 0);
    const endStr = `${String(Math.floor(end / 60) % 24).padStart(2, '0')}:${String(end % 60).padStart(2, '0')}`;
    if (!minutes) return formatTime(start.slice(0, 5));
    const range = `${formatTime(start.slice(0, 5))} – ${formatTime(endStr)}`;
    return withLength ? `${range} · ${formatDuration(minutes)}` : range;
  };
  const explainTask = (
    task: { name: string; is_important?: boolean; is_fun_time?: boolean; subtasks?: unknown[] | null; scheduled_time?: string | null; duration?: number | null; event_start?: string | null },
    phase?: 'prep' | 'event' | null,
  ) => {
    if (phase) {
      const start = displayStart(task) || '00:00';
      const [h, m] = start.split(':').map(Number);
      const endMin = h * 60 + m + displayDuration(task);
      const end = `${String(Math.floor(endMin / 60) % 24).padStart(2, '0')}:${String(endMin % 60).padStart(2, '0')}`;
      if (phase === 'event') return `Have fun! It ends by itself at ${formatTime(end)}.`;
      return task.subtasks?.length
        ? `Tick off each step to get ready. ${task.name} starts at ${formatTime(start)}.`
        : `Time to get ready. ${task.name} starts at ${formatTime(start)}.`;
    }
    if (task.is_fun_time) return 'Fun time! Enjoy it until the timer runs out.';
    if (!phase && liveWindows.get((task as { id?: string }).id ?? '')?.waiting) return 'Press Start when you’re ready. The timer runs from then.';
    if (task.is_important) return 'Must finish. Slide Mark as Done when it’s all finished.';
    if (task.subtasks?.length) return 'Do each step, then slide Mark as Done. Finish early and the extra time is yours.';
    return 'Finish early? Slide Mark as Done and the extra time is yours.';
  };
  const currentStep = (task: { id: string; subtasks?: { id: string; text: string }[] | null }) =>
    task.subtasks?.find(s => !(checkedSubtasks[task.id] ?? []).includes(s.id))?.text;
  // Picture view keeps words for screen readers only; Biscuit's bubbles
  // become emoji.
  const words = picture ? "sr-only" : undefined;
  const say = (text: string | null, emoji: string | null) => (picture ? emoji : text);
  const greeting = returnGreeting ? say(returnGreeting.text, "👋") : null;
  const taskEmoji = (name: string) => {
    const n = name.toLowerCase();
    if (WIND_DOWN_RE.test(n)) return "🌙";
    if (SPORTS_RE.test(n)) return "⚽";
    if (/school|class|lesson|learn/.test(n)) return "📚";
    if (/wake|morning/.test(n)) return "☀️";
    if (/breakfast|lunch|dinner|snack|meal/.test(n)) return "🍽️";
    if (/brush|teeth|tooth/.test(n)) return "🪥";
    if (/bath|shower/.test(n)) return "🛁";
    if (/read|book|homework|study/.test(n)) return "📖";
    return null;
  };

  return (
    <div className={`${!propChildId ? 'min-h-dvh' : ''} bg-focus-bg text-focus-text px-5 py-6`}>
      <div className="max-w-[420px] min-[600px]:max-w-[660px] mx-auto relative">
        {/* The same day on the MyToki Circle (the handheld's round screen). */}
        {!propChildId && !isPreview && (
          <button
            type="button"
            onClick={() => navigate(`/child/${child.id}`)}
            aria-label="Show the day on the MyToki Circle"
            title="MyToki Circle"
            className="absolute -top-2 right-0 z-10 w-9 h-9 rounded-full bg-focus-surface/80 flex items-center justify-center text-focus-muted hover:text-focus-text"
          >
            <CircleDot className="w-5 h-5" aria-hidden />
          </button>
        )}
        {!isRestDay && (
          <ScheduleSoundCues
            speakPrompts={picture}
            // An event starts twice: getting ready, then the event itself.
            activeTaskId={activeTask ? `${activeTask.id}${activePhase ? `:${activePhase}` : ''}` : null}
            activeTaskName={activeTask?.name ?? null}
            announce={activePhase === 'prep' ? `Time to get ready for ${activeTask.name}!`
              : activePhase === 'event' ? `Time for ${activeTask.name}. Have fun!` : null}
            // At bedtime the day is over for chimes too: no "still to do"
            // ping on top of the goodnight one.
            stillToDoIds={isBedtimeRow(activeTask?.name) ? [] : stillToDo.map(t => t.id)}
            dayOver={dayOver}
          />
        )}
        {/* Parent pill removed — parent portal is at /parent */}

        {/* Greeting + coin chip row — matches Figma "Child Dashboard - overtime-new":
            greeting 20px Semi Bold, lime stars pill (Child / Focus — redesigned). */}
        {!dayOver && !sleepTime && (
          <div className="flex items-center justify-between gap-sp-3 min-h-11 mb-5">
            <div className="flex items-center gap-2 min-w-0">
              <p className="text-20 font-semibold text-focus-text leading-none truncate">{picture ? `👋 ${child.name}` : `Hi, ${child.name}!`}</p>
            </div>
            <StarBadge
              onClick={() => setShowRewardsShop(true)}
              aria-label="Open rewards shop"
              className="relative"
              count={
                <motion.span
                  key={child.currentCoins}
                  className="inline-block"
                  initial={{ scale: 1.25 }}
                  animate={{ scale: 1 }}
                  transition={tMotion(springs.bouncy)}
                >
                  {child.currentCoins}
                </motion.span>
              }
            >
              <AnimatePresence>
                {coinDeltas.map((d) => (
                  <motion.span
                    key={d.id}
                    aria-hidden
                    className="pointer-events-none absolute -top-1 right-2 text-12 font-bold text-focus-lime"
                    initial={{ y: 0, opacity: 0 }}
                    animate={{ y: -24, opacity: [0, 1, 0] }}
                    exit={{ opacity: 0 }}
                    transition={tMotion({ duration: 0.9, ease: "easeOut" })}
                  >
                    +{d.amount}
                  </motion.span>
                ))}
              </AnimatePresence>
            </StarBadge>
          </div>
        )}

        {/* A "done" that couldn't be sent yet is kept on this screen and
            retried; say so quietly rather than showing an error. */}
        {pendingCount > 0 && (
          <p className="-mt-sp-3 mb-sp-3 flex items-center justify-end gap-1.5 text-12 text-focus-muted" role="status">
            <CloudOff className={picture ? "w-5 h-5" : "w-3.5 h-3.5"} aria-hidden />
            <span className={words}>Saved here. Sending when the internet is back.</span>
          </p>
        )}

        {/* Rest day: no schedule, but stars, the shop and chores still work. */}
        {isRestDay && !dayOver && (
          <motion.div
            className="flex flex-col items-center gap-5 mb-5"
            initial={{ opacity: 0, scale: 0.96 }}
            animate={{ opacity: 1, scale: 1 }}
            transition={tMotion(springs.gentle)}
          >
            <CritterPet petType={child.petType} petColor={child.pet_color} outfit={child.pet_outfit} seed={child.id} mood="happy" activity="reading" size={168} interactive picture={picture} prompt={say("Cozy day!", "🛋️")} />
            {picture && <Sofa className="w-12 h-12 text-focus-lavender" aria-hidden />}
            <h2 className={cn("text-24 font-semibold text-focus-text text-center leading-tight", words)}>Cozy rest day</h2>
            <p className={cn("text-14 text-focus-muted text-center max-w-xs", words)}>
              No plans today. {petNick(child.petType)} is resting too!
            </p>
            {renderChores()}
          </motion.div>
        )}

        {/* Current Task — front and center.
            When `frozenTask` is set we hold the just-completed task in place
            (timer paused, slide disabled, "Done" badge, never-worried pet) so
            the celebration plays out without any layout shift. */}
        <AnimatePresence mode="wait" initial={false}>
        {!isRestDay && (frozenTask || activeTask) && (() => {
          const displayTask = frozenTask ?? activeTask;
          const isFrozen = !!frozenTask;
          // Only the built-in Bedtime row says goodnight; "Bedtime routine" is a task.
          const isBedtime = isBedtimeRow(displayTask.name);

          if (isBedtime) {
            return (
              <motion.div
                key={`bedtime-${displayTask.id}`}
                className="flex flex-col items-center gap-5 mb-5"
                initial={{ opacity: 0, scale: 0.96 }}
                animate={{ opacity: 1, scale: 1 }}
                exit={{ opacity: 0, scale: 0.96 }}
                transition={tMotion(springs.gentle)}
              >
                {picture && <Moon className="w-12 h-12 text-focus-lavender" aria-hidden />}
                <h2 className={cn("text-24 font-semibold text-focus-text text-center leading-tight", words)}>
                  Goodnight, {child.name}! 🌙
                </h2>
                {!picture && <StatusBadge variant="info">Time to Rest</StatusBadge>}
                <CritterPet petType={child.petType} petColor={child.pet_color} outfit={child.pet_outfit} seed={child.id} mood="sleep" size={168} interactive picture={picture} prompt={say("Sweet dreams!", "💤")} />
                <p className={cn("text-14 text-focus-muted text-center max-w-xs", words)}>
                  {petNick(child.petType)} is going to sleep too. See you tomorrow!
                </p>
              </motion.div>
            );
          }

          // An event: getting ready first (the ring counts down to its start),
          // then the event itself. Neither has a done button: finishing the
          // get-ready steps never ends the event.
          const phase = eventPhase(displayTask, nowMinutes);
          const untilEventStart = () => {
            const now = getCurrentTime();
            const [eh, em] = (displayStart(displayTask) || '00:00').split(':').map(Number);
            return Math.max(0, eh * 3600 + em * 60 - (now.getHours() * 3600 + now.getMinutes() * 60 + now.getSeconds()));
          };
          const totalSecs = phase === 'prep'
            ? Math.max(60, getReadyLength(displayTask) * 60)
            : phase === 'event'
              ? Math.max(60, displayDuration(displayTask) * 60)
              : displayTask.duration ? displayTask.duration * 60 : 1800;
          // While frozen, hold remaining at totalSecs so the ring stays full
          // and the timer doesn't visually tick during the celebrate + pause.
          const remaining = isFrozen ? totalSecs : phase === 'prep' ? untilEventStart() : getActiveTaskRemainingTime();
          const live = isFrozen ? undefined : liveWindows.get(displayTask.id);
          const waiting = !!live?.waiting;
          // A started task stopped for this meal or event; it carries on after.
          const pausedTask = !isFrozen && upcomingTasks[0] && pausedBy(liveWindows.get(upcomingTasks[0].id), nowMinutes) === displayTask.id ? upcomingTasks[0] : null;
          const petMood = petCelebrating ? 'celebrate' : petMoodForTask(displayTask.name);
          const checkedIds = checkedSubtasks[displayTask.id] ?? [];
          const stepsAll = !!displayTask.subtasks?.length
            && displayTask.subtasks.every(sub => checkedIds.includes(sub.id));
          const ready = phase === 'prep' && stepsAll;
          // Every step ticked on a task: "All done!" and Mark as Done glows; one more slide
          // finishes it. The steps never finish it on their own (they may only get it ready).
          const stepsDone = !phase && stepsAll && !isFrozen && !waiting;
          const petPrompt = phase === 'prep'
            ? (ready ? say("You're ready!", "🎉") : say("Let's get ready!", "🎒"))
            : waiting ? say(`${displayTask.name} is waiting`, "⏳")
            : stepsDone ? say("All done!", "🎉")
            : say(promptForTask(displayTask.name), taskEmoji(displayTask.name));

          return (
            <motion.div
              key={`task-${displayTask.id}`}
              className="flex flex-col items-center gap-5 mb-5"
              initial={{ opacity: 0, y: 12 }}
              animate={{ opacity: 1, y: 0 }}
              exit={{ opacity: 0, y: -8 }}
              transition={tMotion(springs.gentle)}
            >
              <ChildTaskFocus
                name={displayTask.name}
                icon={displayTask.icon}
                variant={mode}
                timeLabel={phase
                  ? timeRange(displayStart(displayTask), displayDuration(displayTask), !picture)
                  : waiting && live
                    ? `Waiting since ${formatTime(hhmmOf(live.plannedStart))} · ${formatDuration(live.plannedEnd - live.plannedStart)}`
                    : live
                      ? timeRange(hhmmOf(live.runStart), live.plannedEnd - live.plannedStart, !picture)
                      : timeRange(placedStart(displayTask), displayTask.planned_duration ?? displayTask.duration, !picture)}
                explanation={explainTask(displayTask, phase)}
                onSpeak={() => {
                  const step = currentStep(displayTask);
                  if (phase === 'prep') {
                    speak(step ? `Get ready for ${displayTask.name}. Next step: ${step}` : ready ? `You're ready for ${displayTask.name}!` : `Time to get ready for ${displayTask.name}!`, { force: true });
                  } else if (phase === 'event') {
                    speak(`Have fun at ${displayTask.name}!`, { force: true });
                  } else {
                    speak(step ? `${displayTask.name}. Next step: ${step}` : `Time for ${displayTask.name}!`, { force: true });
                  }
                }}
                phase={phase ?? undefined}
                totalSeconds={live ? (live.plannedEnd - live.plannedStart) * 60 : totalSecs}
                remainingSeconds={remaining}
                done={isFrozen}
                waiting={waiting}
                onStart={() => startWaiting(displayTask)}
                showDone={!displayTask.is_fun_time && !displayTask.is_event && !waiting && !phase}
                doneReady={stepsDone}
                onDone={handleNextTap}
                onTimeUp={handleTimerComplete}
                // The worm only appears while the child is running late on a
                // must-do task; on time, or on any other task, nothing is eaten.
                // ...and while a task waits for its Start tap: the wait is eating the day the same way.
                // With the worm turned off for this child nothing shows: the time is still taken.
                reserve={child.show_worm !== false && ((displayTask.is_important && isActiveTaskOverdue()) || waiting) ? timeReserve.reserve : null}
                overdue={!isFrozen && !!displayTask.is_important && isActiveTaskOverdue()}
                companion={<CritterPet timerFrame petType={child.petType} petColor={child.pet_color} outfit={child.pet_outfit} seed={child.id} mood={petMood}
                  activity={petCelebrating || phase === 'prep' ? undefined : activityForTask(displayTask.name)}
                  size={112} interactive picture={picture}
                  prompt={greeting ?? petPrompt}
                  reaction={returnGreeting ? "Wave" : undefined} reactionKey={returnGreeting?.id}
                  className="w-full h-full" />}
                // An event's steps are for getting ready, so they go once it starts.
                checklist={displayTask.subtasks?.length && phase !== 'event' ? <TaskChecklistView
                  picture={picture}
                  subtasks={displayTask.subtasks}
                  checkedIds={checkedIds}
                  doneLabel={phase === 'prep' ? "You're Ready!" : undefined}
                  onToggle={(subId) => {
                    const finishing = !checkedIds.includes(subId)
                      && displayTask.subtasks!.every(sub => sub.id === subId || checkedIds.includes(sub.id));
                    toggleSubtask(displayTask.id, subId);
                    // The last step: Biscuit cheers. Ready to go, the event stays on; on a task,
                    // "All done!" waits for Mark as Done.
                    if (finishing) {
                      if (phase === 'prep') sounds.done();
                      if (picture) speak(phase === 'prep' ? "You're ready!" : "All done!");
                      setPetCelebrating(true);
                      window.setTimeout(() => setPetCelebrating(false), 3000);
                    }
                  }} /> : undefined}
              />

              {/* Done early: the minutes saved, and the choice. Nothing pressed
                  and it slides into free time by itself. */}
              {isFrozen && earlyOffer && (
                <div className="w-full flex flex-col items-center gap-sp-2" role="status">
                  <p className="text-18 font-semibold text-focus-lime text-center">
                    {picture ? <span className="inline-flex items-center gap-2"><Sparkles className="w-6 h-6" aria-hidden />{earlyOffer.savedMinutes} min</span> : `You saved ${earlyOffer.savedMinutes} minute${earlyOffer.savedMinutes === 1 ? '' : 's'}!`}
                  </p>
                  {earlyOffer.next && (
                    <div className="w-full grid grid-cols-2 gap-sp-2">
                      <button
                        type="button"
                        onClick={() => startNextNow(earlyOffer.next!)}
                        className="min-h-12 px-3 rounded-[16px] bg-focus-lime text-focus-bg text-14 font-semibold flex items-center justify-center gap-1.5"
                      >
                        <Play className="w-5 h-5 shrink-0" aria-hidden />
                        <span className={cn("truncate", words)}>Start {earlyOffer.next.name} now</span>
                        {picture && getTaskIcon(earlyOffer.next.name, "w-6 h-6", earlyOffer.next.icon)}
                      </button>
                      <button
                        type="button"
                        onClick={takeFreeTime}
                        className="min-h-12 px-3 rounded-[16px] bg-focus-raised text-focus-text text-14 font-semibold flex items-center justify-center gap-1.5"
                      >
                        {getTaskIcon("Free time", "w-5 h-5 text-focus-mint shrink-0", "free")}
                        <span className={words}>Free Time</span>
                      </button>
                    </div>
                  )}
                </div>
              )}
              {pausedTask && (
                <p className={cn("text-14 text-focus-muted text-center", words)}>
                  {pausedTask.name} carries on after {displayTask.name}.
                </p>
              )}

              {stillToDo.length > 0 && <>
        {/* Still to do — important tasks whose time ran out while something
            else is on the clock. Never nagging: one warm card per task with
            its own Done, and the rest of the day keeps moving underneath. */}
        <details className="w-full text-focus-muted"><summary className="min-h-11 cursor-pointer py-3 text-14">{picture ? (
          <span className="inline-flex items-center gap-2 align-middle"><AlertCircle className="w-6 h-6 text-focus-amber" aria-hidden /><span className="text-16 text-focus-text">{stillToDo.length}</span><span className="sr-only">Other Things to Finish</span></span>
        ) : "Other Things to Finish"}</summary><AnimatePresence initial={false}>
          {!frozenTask && stillToDo.map(task => (
            <motion.div
              key={`still-${task.id}`}
              className="mb-sp-3 p-sp-3 rounded-[20px] bg-focus-surface border border-focus-amber/30 flex flex-col gap-sp-2"
              initial={{ opacity: 0, y: -8 }}
              animate={{ opacity: 1, y: 0 }}
              exit={{ opacity: 0, y: -8 }}
              transition={tMotion({ duration: durations.quick })}
            >
              <div className="flex items-center gap-sp-2">
                {getTaskIcon(task.name, "w-5 h-5 text-focus-amber", task.icon)}
                <div className="flex-1 min-w-0">
                  <p className="text-16 font-medium text-focus-text truncate">{task.name}</p>
                  <p className={cn("text-12 text-focus-muted", words)}>
                    Still to do. {petNick(child.petType)} knows you can!
                  </p>
                </div>
              </div>
              <SlideToConfirm
                iconOnly={picture}
                label="I Did It!"
                onConfirm={async () => {
                  setPetCelebrating(true);
                  window.setTimeout(() => setPetCelebrating(false), 3000);
                  await markDone(task);
                }}
              />
            </motion.div>
          ))}
        </AnimatePresence></details>

              </>}
              {/* Chore tiles — between the focus card and the Next row, per Figma
                  "Child / Focus — redesigned". */}
              {!isFrozen && !displayTask.is_event && renderChores()}

              {/* Next Task row with StatusBadge time */}
              {upcomingTasks.length > 0 && renderNext(upcomingTasks[0])}
            </motion.div>
          );
        })()}
        </AnimatePresence>

        {/* Free Time — no active task, upcoming ones exist. Mirrors the
            active-task layout exactly so the screen doesn't visually flip
            after a child marks a task done. */}
        {!isRestDay && !sleepTime && !frozenTask && !activeTask && freeTimeCountdown && (
          <motion.div
            className="flex flex-col items-center gap-5 mb-5"
            initial={{ opacity: 0, scale: 0.96 }}
            animate={{ opacity: 1, scale: 1 }}
            transition={tMotion(springs.gentle)}
          >
            <section className="w-full flex flex-col items-center gap-sp-3 p-4 rounded-[28px] bg-focus-surface" aria-label="Free Time">
            <div className="w-full min-h-9 flex items-center justify-between gap-sp-2">
              <h2 className="text-[26px] font-semibold leading-tight text-focus-text">
                {picture ? <>{getTaskIcon("Free time", "w-10 h-10 text-focus-mint", "free")}<span className="sr-only">Free Time</span></> : "Free Time"}
              </h2>
              <StatusBadge variant="time">{formatRemaining(freeTimeCountdown.remaining)}</StatusBadge>
            </div>
            {(() => {
              // The wheel is configured by a parent (stored on the child record).
              // The child can only flip between the wheel and the pet — never
              // edit it. Free time opens on the wheel when one is set up and
              // the free time is long enough to do what it picks. The last
              // few minutes are for getting ready: no wheel, no games.
              const wheelOptions = wheelOptionsFor(child.spinning_wheel_options);
              const canSpin = freeTimeCountdown.total > WHEEL_MIN_SECONDS && canPlay;
              const showingWheel = canSpin && petFor !== playKey;
              return (
                <AnimatePresence mode="wait">
                  {showingWheel ? (
                    <motion.div
                      key="wheel"
                      className="w-full flex flex-col items-center"
                      initial={{ opacity: 0, scale: 0.9, rotateY: 90 }}
                      animate={{ opacity: 1, scale: 1, rotateY: 0 }}
                      exit={{ opacity: 0, scale: 0.9, rotateY: -90 }}
                      transition={tMotion(springs.gentle)}
                    >
                      <SpinningWheel options={wheelOptions} sizePx={240} />
                      <button
                        type="button"
                        onClick={() => setPetFor(playKey)}
                        aria-label={picture ? `Show ${petNick(child.petType)}` : undefined}
                        className="mt-2 flex items-center gap-2 min-h-11 px-4 rounded-[16px] bg-focus-sheet text-14 text-focus-muted hover:text-focus-text transition-colors"
                      >
                        {picture
                          ? <PetFace outfit={child.pet_outfit} look={petLook(child.petType, child.pet_color)} scale={2} />
                          : <><PetFace outfit={child.pet_outfit} look={petLook(child.petType, child.pet_color)} scale={1} />Show {petNick(child.petType)}</>}
                      </button>
                    </motion.div>
                  ) : (
                    <motion.div
                      key="pet"
                      className="w-full flex flex-col items-center"
                      initial={{ opacity: 0, scale: 0.9, rotateY: -90 }}
                      animate={{ opacity: 1, scale: 1, rotateY: 0 }}
                      exit={{ opacity: 0, scale: 0.9, rotateY: 90 }}
                      transition={tMotion(springs.gentle)}
                    >
                      <CircularTimer
                        totalSeconds={freeTimeCountdown.total}
                        remainingSeconds={freeTimeCountdown.remaining}
                        status="ahead"
                        sizePx={260}
                        isRunning={true}
                        frameContent
                      >
                        <CritterPet
                          timerFrame
                          petType={child.petType} petColor={child.pet_color}
                          outfit={child.pet_outfit}
                          mood={petCelebrating ? "celebrate" : beforeWake ? "sleep" : petIsCheckingClock ? "excited" : drowsy ? "drowsy" : "happy"}
                          activity={petCelebrating || beforeWake || petIsCheckingClock || drowsy ? undefined : freeTimeActivityRef.current.activity}
                          size={168}
                          interactive
                          picture={picture}
                          prompt={
                            greeting
                            ?? (beforeWake
                              ? say("Still sleepy…", "💤")
                              : petIsCheckingClock
                                ? say(`Get ready for ${freeTimeCountdown.nextTask.name}!`, "⏰")
                                : say(...FREE_TIME_PROMPTS[freeTimeActivityRef.current.activity] ?? ["Let’s have some fun!", "🎉"]))
                          }
                          reaction={returnGreeting ? "Wave" : petIsCheckingClock ? "Curious" : undefined}
                          reactionKey={returnGreeting?.id ?? (petIsCheckingClock ? freeTimeCountdown.nextTask.id : freeTimeKey)}
                          onTap={canPlay ? () => setPlayFor(playKey) : undefined}
                          className="w-full h-full"
                        />
                      </CircularTimer>
                      {/* What to do with the free time: play with Biscuit, or
                          go back to the wheel. Nothing once it's time to get
                          ready: Biscuit's bubble says what's next. */}
                      {canPlay && (
                      <div className="w-full mt-sp-3 grid grid-cols-1 min-[360px]:grid-flow-col min-[360px]:auto-cols-fr gap-sp-2">
                        {/* Biscuit's own face and "Play". */}
                        <button
                          type="button"
                          onClick={() => setPlayFor(playKey)}
                          aria-label={picture ? `Play with ${petNick(child.petType)}` : undefined}
                          className={cn("flex items-center justify-center gap-2 rounded-[16px] bg-focus-lavender text-focus-sheet font-semibold hover:bg-focus-lavender/90 transition-colors", picture ? "min-h-[72px] px-7 text-24" : "min-h-12 px-4 text-14")}
                        >
                          <PetFace outfit={child.pet_outfit} look={petLook(child.petType, child.pet_color)} scale={picture ? 2 : 1} />
                          {picture ? "Play" : <>Play With {petNick(child.petType)}</>}
                        </button>
                        {canSpin && (
                          <button
                            type="button"
                            onClick={() => setPetFor(null)}
                            aria-label={picture ? "Spin the wheel" : undefined}
                            className={cn("flex items-center justify-center gap-1.5 rounded-[16px] bg-focus-raised text-focus-text text-14 font-semibold hover:bg-focus-raised/80 transition-colors", picture ? "min-h-14 px-7" : "min-h-12 px-4")}
                          >
                            <Shuffle className={picture ? "w-8 h-8" : "w-4 h-4"} aria-hidden />
                            {!picture && "Spin the Wheel"}
                          </button>
                        )}
                      </div>
                      )}
                    </motion.div>
                  )}
                </AnimatePresence>
              );
            })()}
            </section>
            {/* The next task can start now instead of waiting for its time. */}
            {canPullForward(freeTimeCountdown.nextTask, startMarks) && !isBedtimeRow(freeTimeCountdown.nextTask.name) && minOf(freeTimeCountdown.nextTask.scheduled_time) > nowMinutes && (
              <button
                type="button"
                onClick={() => startNextNow(freeTimeCountdown.nextTask)}
                className="w-full min-h-12 px-4 rounded-[16px] bg-focus-lime text-focus-bg text-14 font-semibold flex items-center justify-center gap-2"
              >
                <Play className="w-5 h-5 shrink-0" aria-hidden />
                {picture && getTaskIcon(freeTimeCountdown.nextTask.name, "w-6 h-6", freeTimeCountdown.nextTask.icon)}
                <span className={cn("truncate", words)}>Start {freeTimeCountdown.nextTask.name} now</span>
              </button>
            )}
            {/* Chore tiles — also visible during free time so kids can
                knock out chores between scheduled tasks. */}
            {renderChores()}
            {/* Next task row — same shape as the active-task block. */}
            {renderNext(freeTimeCountdown.nextTask)}
          </motion.div>
        )}
        {/* Waiting for the next thing, but it isn't free time (the worm already
            ate this stretch, or the next task has no set time). Keep the pet
            and the clock instead of dropping to a bare list. */}
        {!isRestDay && !sleepTime && !frozenTask && !activeTask && !freeTimeCountdown && upcomingTasks.length > 0 && (
          <motion.div
            className="flex flex-col items-center gap-5 mb-5"
            initial={{ opacity: 0, scale: 0.96 }}
            animate={{ opacity: 1, scale: 1 }}
            transition={tMotion(springs.gentle)}
          >
            <AmbientClock picture={picture} next={{ name: upcomingTasks[0].name, time: displayStart(upcomingTasks[0]), icon: upcomingTasks[0].icon }} />
            <CritterPet
              petType={child.petType} petColor={child.pet_color}
              outfit={child.pet_outfit} seed={child.id}
              mood={petCelebrating ? "celebrate" : drowsy ? "drowsy" : "happy"}
              size={168}
              interactive picture={picture}
              prompt={greeting}
              reaction={returnGreeting ? "Wave" : undefined}
              reactionKey={returnGreeting?.id}
            />
            {renderChores()}
          </motion.div>
        )}

        {/* Schedule Button — Figma "Today’s Schedule" (339:180): focus-sheet,
            radius 16, 48 tall, Inter 16 in focus-muted. */}
        {!dayOver && !sleepTime && !isRestDay && (
          <button
            type="button"
            onClick={() => setShowSchedule(true)}
            className="w-full h-12 px-5 flex items-center justify-center rounded-[16px] bg-focus-sheet text-16 leading-[1.15] text-focus-muted hover:text-focus-text transition-colors focus-visible:outline focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-focus-lavender"
            aria-label={picture ? "Today’s Schedule" : undefined}
          >
            {picture ? <CalendarDays className="w-7 h-7" aria-hidden /> : "Today’s Schedule"}
          </button>
        )}

        {/* Still night: before wake-up. No free time, games or chores. */}
        {sleepTime && (
          <motion.div
            className="flex flex-col items-center gap-5 mt-sp-4"
            initial={{ opacity: 0, scale: 0.96 }}
            animate={{ opacity: 1, scale: 1 }}
            transition={tMotion(springs.gentle)}
          >
            <CritterPet petType={child.petType} petColor={child.pet_color} outfit={child.pet_outfit} seed={child.id} mood="sleep" size={192} interactive picture={picture} prompt={say("Zzz…", "💤")} />
            <h2 className={cn("text-24 font-semibold text-focus-text text-center leading-tight", words)}>
              Still sleepy time, {child.name}
            </h2>
            <StatusBadge variant="info">
              {picture
                ? <span className="inline-flex items-center gap-1.5"><Sunrise className="w-4 h-4" aria-label="Wake up at" />{formatTime(wakeTimeToday)}</span>
                : <>Wake up at {formatTime(wakeTimeToday)}</>}
            </StatusBadge>
            <p className={cn("text-14 text-focus-muted text-center max-w-xs", words)}>
              {petNick(child.petType)} is still asleep. See you in the morning!
            </p>
          </motion.div>
        )}

        {/* Goodnight — day is over */}
        {dayOver && (
          <motion.div
            className="flex flex-col items-center gap-5 mt-sp-4"
            initial={{ opacity: 0, scale: 0.96 }}
            animate={{ opacity: 1, scale: 1 }}
            transition={tMotion(springs.gentle)}
          >
            {/* The lying-down clip carries its own breathing and Zs; no extra motion. */}
            <CritterPet petType={child.petType} petColor={child.pet_color} outfit={child.pet_outfit} seed={child.id} mood="sleep" size={192} interactive picture={picture} prompt={say("Sweet dreams!", "💤")} />
            {picture && <Moon className="w-12 h-12 text-focus-lavender" aria-hidden />}
            <h2 className={cn("text-24 font-semibold text-focus-text text-center leading-tight", words)}>
              Goodnight, {child.name}! 🌙
            </h2>
            {!picture && <StatusBadge variant="info">Sleep Tight</StatusBadge>}
            <p className={cn("text-14 text-focus-muted text-center max-w-xs", words)}>
              {petNick(child.petType)} is going to sleep too. See you tomorrow!
            </p>
          </motion.div>
        )}

        {/* All done — during the day, no more tasks */}
        {!isRestDay && !sleepTime && !frozenTask && !dayOver && !activeTask && upcomingTasks.length === 0 && !freeTimeCountdown && (
          <motion.div
            className="flex flex-col items-center gap-5 mt-sp-4"
            initial={{ opacity: 0, scale: 0.96 }}
            animate={{ opacity: 1, scale: 1 }}
            transition={tMotion(springs.gentle)}
          >
            <AmbientClock next={null} picture={picture} />
            <CritterPet
              petType={child.petType} petColor={child.pet_color}
              outfit={child.pet_outfit} seed={child.id}
              mood="excited"
              activity={freeTimeActivityRef.current.activity}
              size={168}
              interactive picture={picture}
              prompt={greeting ?? (hasTimedTasks ? say("We did it!", "🎉") : say("Let's have fun!", "😊"))}
              reaction={returnGreeting ? "Wave" : undefined}
              reactionKey={returnGreeting?.id}
            />
            {hasTimedTasks ? (
              <>
                {picture && <PartyPopper className="w-12 h-12 text-focus-lavender" aria-hidden />}
                <h2 className={cn("text-24 font-semibold text-focus-text text-center leading-tight", words)}>All done for today!</h2>
                {!picture && (
                  <div className="px-3 py-1.5 rounded-pill bg-focus-mint flex items-center">
                    <span className="text-12 font-medium text-focus-bg">Nice Work</span>
                  </div>
                )}
                <p className={cn("text-14 text-focus-muted text-center max-w-xs", words)}>
                  Great job {child.name}. {petNick(child.petType)} is so proud of you.
                </p>
              </>
            ) : (
              <>
                {picture && <Sun className="w-12 h-12 text-focus-lavender" aria-hidden />}
                <h2 className={cn("text-24 font-semibold text-focus-text text-center leading-tight", words)}>A free day!</h2>
                <p className={cn("text-14 text-focus-muted text-center max-w-xs", words)}>
                  Nothing planned today, {child.name}. {petNick(child.petType)} is happy to hang out.
                </p>
              </>
            )}
            {renderChores()}
          </motion.div>
        )}

        {/* Today's Schedule — slide-up sheet matching Figma node 78:120.
            Greeting + coins stay visible above the sheet's rounded top edge.
            Tap the dimmed backdrop or scroll-down on the handle to dismiss. */}
        {/* Backdrop — light dim above the sheet so the greeting stays legible */}
        <motion.div
          className={cn(
            "fixed inset-0 z-40 bg-focus-scrim/85 backdrop-blur-md",
            !scheduleOpen && "pointer-events-none",
          )}
          initial={false}
          animate={{ opacity: scheduleOpen ? 1 : 0 }}
          transition={tMotion(overlayMotion.transition)}
          onClick={() => setShowSchedule(false)}
          aria-hidden
        />
        {/* Sheet */}
        <motion.div
          className={cn(
            "fixed left-0 right-0 bottom-0 z-50 mx-auto max-w-[420px]",
            "rounded-t-[28px] px-sp-2 pt-sp-6 pb-sp-8 bg-focus-sheet",
          )}
          initial={false}
          animate={{ y: scheduleOpen ? 0 : "100%" }}
          transition={tMotion(scheduleOpen ? sheetMotion.transition : sheetMotion.exitTransition)}
          style={{
            top: 110,
          }}
          role="dialog"
          aria-label="Today's schedule"
          aria-hidden={!scheduleOpen}
          // @ts-expect-error inert is valid HTML; React 18 types lack it
          inert={scheduleOpen ? undefined : ""}
        >
          {/* Drag handle */}
          <button
            type="button"
            onClick={() => setShowSchedule(false)}
            aria-label="Close schedule"
            className="absolute top-0 left-1/2 -translate-x-1/2 w-24 h-11 flex items-center justify-center cursor-pointer"
          >
            <span className="w-10 h-1 rounded-pill bg-focus-muted/40" />
          </button>

          <div className="h-full overflow-y-auto flex flex-col gap-sp-2 px-sp-2">
            {picture ? (
              <CalendarDays className="w-7 h-7 text-focus-text mx-sp-2" aria-label="Today’s Schedule" />
            ) : (
              <p className="text-16 font-semibold text-focus-text px-sp-2">
                Today’s Schedule
              </p>
            )}

            {todaysSchedule.length === 0 ? (
              <div className="rounded-[24px] bg-focus-surface p-sp-6 text-center">
                <p className="text-16 text-focus-text mb-1">No Schedule</p>
                <p className="text-14 text-focus-muted">Nothing scheduled for today.</p>
              </div>
            ) : picture ? (
              <PictureDay rows={scheduleRows} focusTaskId={focusTask?.id ?? null} nowMinutes={nowMinutes} />
            ) : (
              <motion.ul
                className="flex flex-col gap-sp-1"
                variants={staggerContainerVariants}
                initial="hidden"
                animate={scheduleOpen ? "visible" : "hidden"}
              >
                {scheduleRows.map(row => {
                  if (row.kind === 'free') {
                    const ended = nowMinutes >= row.startMin + row.durationMin;
                    const running = !ended && nowMinutes >= row.startMin;
                    return (
                      <motion.li
                        key={row.id}
                        variants={staggerItemVariants}
                        transition={tMotion(springs.gentle)}
                      >
                        <FreeTimeRow
                          startMin={row.startMin}
                          durationMin={row.durationMin}
                          state={ended ? 'done' : running ? 'now' : 'upcoming'}
                        />
                      </motion.li>
                    );
                  }
                  const task = row.task;
                  const isNow = focusTask?.id === task.id && !task.isCompleted;
                  const done = !!task.isCompleted;
                  return (
                    <motion.li
                      key={task.id}
                      variants={staggerItemVariants}
                      transition={tMotion(springs.gentle)}
                    >
                      <ScheduleRow
                        time={displayStart(task) ?? undefined}
                        windowStart={task.window_start?.slice(0, 5)}
                        windowEnd={task.window_end?.slice(0, 5)}
                        isChore={task.type === 'floating'}
                        name={task.name}
                        icon={task.icon}
                        durationMin={getReadyLength(task) > 0 || task.is_event ? displayDuration(task) : task.planned_duration ?? task.duration}
                        getReadyAt={getReadyLength(task) > 0 ? task.scheduled_time?.slice(0, 5) : undefined}
                        important={task.is_important}
                        fun={task.is_fun_time}
                        note={(() => {
                          if (task.missed) return 'Didn’t get to it';
                          const live = liveWindows.get(task.id);
                          if (!live || done) return undefined;
                          if (live.waiting) return 'Waiting to start';
                          return `Started ${formatTime(hhmmOf(live.runStart))} · until ${formatTime(hhmmOf(live.effEnd))} · ${formatDuration(live.plannedEnd - live.plannedStart)}`;
                        })()}
                        state={done ? 'done' : task.missed ? 'missed' : isNow ? 'now' : 'upcoming'}
                      />
                    </motion.li>
                  );
                })}
              </motion.ul>
            )}
          </div>
        </motion.div>
      </div>

      {/* Rewards Shop popup */}
      <RewardsShop
        picture={picture}
        childId={child.id}
        childName={child.name}
        currentCoins={child.currentCoins}
        open={showRewardsShop}
        onClose={() => setShowRewardsShop(false)}
      />

      {/* Free-time play: full screen. Five minutes before the next thing
          Biscuit waves goodbye and it closes, so there's time to get ready. */}
      <AnimatePresence>
        {playFor === playKey && freeTimeCountdown && !activeTask && (
          <Playtime
            picture={picture}
            childId={child.id}
            petType={child.petType} petColor={child.pet_color}
            secondsLeft={Math.max(0, playSecondsLeft)}
            nextName={freeTimeCountdown.nextTask.name}
            nextIcon={freeTimeCountdown.nextTask.icon}
            onClose={() => setPlayFor(null)}
            outfit={child.pet_outfit ?? null}
            onOutfitChange={(outfit) => { void updateChild(child.id, { pet_outfit: outfit }); }}
          />
        )}
      </AnimatePresence>

      {/* Five minutes before the next thing, Biscuit says it's time to get
          ready. In Playtime its goodbye says so instead. */}
      {!isRestDay && !sleepTime && !activeTask && freeTimeCountdown && (
        <GetReadyReminder
          quiet={playFor === playKey}
          speakPrompt={picture}
          nextIcon={freeTimeCountdown.nextTask.icon}
          nextTime={displayStart(freeTimeCountdown.nextTask) ? formatTime(displayStart(freeTimeCountdown.nextTask)!) : undefined}
          windowKey={playKey}
          remaining={freeTimeCountdown.remaining}
          nextName={freeTimeCountdown.nextTask.name}
          petType={child.petType} petColor={child.pet_color}
          outfit={child.pet_outfit}
          reminded={remindedFor.current}
        />
      )}

      {/* A grown-up's note: shown once, then marked seen. Waits for the
          reward celebration so the two never stack. */}
      {!preview && (
        <ParentNoteOverlay
          note={approvedReward ? null : parentNote}
          child={child}
          picture={picture}
          onDone={dismissParentNote}
        />
      )}

      {/* A grown-up said yes — full-screen celebration with the pet */}
      <AnimatePresence>
        {approvedReward && (
          <motion.div
            className="fixed inset-0 z-[80] flex flex-col items-center justify-center gap-sp-4 px-sp-6 bg-focus-scrim/85 backdrop-blur-md"
            initial={{ opacity: 0 }}
            animate={{ opacity: 1 }}
            exit={{ opacity: 0 }}
            transition={tMotion({ duration: durations.quick })}
            role="status"
            aria-live="polite"
          >
            {/* Star burst */}
            <div aria-hidden className="pointer-events-none absolute inset-0 flex items-center justify-center">
              {Array.from({ length: 14 }, (_, i) => {
                const angle = (i / 14) * Math.PI * 2;
                const dist = 140 + (i % 3) * 40;
                return (
                  <motion.span
                    key={i}
                    className="absolute"
                    initial={{ x: 0, y: 0, scale: 0, opacity: 0 }}
                    animate={{ x: Math.cos(angle) * dist, y: Math.sin(angle) * dist - 40, scale: [0, 1.2, 0.9], opacity: [0, 1, 0] }}
                    transition={tMotion({ duration: 1.6, delay: 0.1 + (i % 4) * 0.08, ease: 'easeOut' })}
                  >
                    <Star className="w-6 h-6 text-focus-star fill-current" strokeWidth={0} />
                  </motion.span>
                );
              })}
            </div>
            <motion.div
              initial={{ scale: 0.6 }}
              animate={{ scale: 1 }}
              transition={tMotion(springs.bouncy)}
            >
              <CritterPet petType={child.petType} petColor={child.pet_color} outfit={child.pet_outfit} seed={child.id} mood="celebrate" size={192} />
            </motion.div>
            {picture && <Gift className="w-12 h-12 text-focus-lime" aria-hidden />}
            <p className={cn("text-24 font-semibold text-focus-text text-center", words)}>You got your reward!</p>
            <p className="text-18 font-semibold text-focus-lime text-center">🎁 {approvedReward}</p>
            <p className={cn("text-16 text-focus-muted text-center", words)}>
              {petNick(child.petType)} is so happy for you, {child.name}!
            </p>
          </motion.div>
        )}
      </AnimatePresence>
    </div>
  );
};

/** The wheel is only offered in free time longer than this: a spin needs time to do what it picks. */
const WHEEL_MIN_SECONDS = 10 * 60;

/** The built-in Bedtime row, the day's goodnight. Not "Bedtime routine", which is an ordinary task. */
const isBedtimeRow = (name?: string | null) => name === 'Bedtime';
/** Biscuit's "get ready" heads-up comes this long before the next task; games end then too. */
const GET_READY_SECONDS = 5 * 60;

/**
 * "5 minutes until Soccer! Time to get ready." Shown once per free-time
 * window, on top of the wheel, with a gentle chime. Closes itself after a
 * while, when the child taps OK, or when free time ends.
 */
function GetReadyReminder({ windowKey, remaining, nextName, nextIcon, nextTime, petType, petColor, outfit, reminded, speakPrompt, quiet }: {
  /** Picture view: say it out loud, and show pictures instead of a sentence. */
  speakPrompt?: boolean;
  /** The child is in Playtime, whose own goodbye says it: count it as said. */
  quiet?: boolean;
  nextIcon?: string | null;
  /** "3:30pm": when the next thing starts. */
  nextTime?: string;
  windowKey: string;
  remaining: number;
  nextName: string;
  petType: string;
  petColor?: string | null;
  outfit?: Parameters<typeof CritterPet>[0]['outfit'];
  /** Windows already reminded; kept by the parent so a remount can't repeat it. */
  reminded: Set<string>;
}) {
  const { t } = useMotionPrefs();
  const [open, setOpen] = useState(false);
  useEffect(() => {
    if (remaining <= 0 || remaining > GET_READY_SECONDS || reminded.has(windowKey)) return;
    reminded.add(windowKey);
    if (quiet) return;
    setOpen(true);
    sounds.soon();
    if (speakPrompt) window.setTimeout(() => speak(`Get ready! ${nextName} is next.`), 700);
  }, [remaining, windowKey, reminded, speakPrompt, nextName, quiet]);
  useEffect(() => {
    if (!open) return;
    const id = window.setTimeout(() => setOpen(false), 15_000);
    return () => window.clearTimeout(id);
  }, [open]);
  useEffect(() => {
    if (remaining <= 0) setOpen(false);
  }, [remaining]);
  const minutes = Math.max(1, Math.ceil(remaining / 60));
  return (
    <AnimatePresence>
      {open && (
        <motion.div
          className="fixed inset-x-0 top-sp-4 z-[75] flex justify-center px-sp-4"
          initial={{ opacity: 0, y: -16 }}
          animate={{ opacity: 1, y: 0 }}
          exit={{ opacity: 0, y: -12 }}
          transition={t(springs.gentle)}
        >
          <div role="status" aria-live="polite" className="w-full max-w-sm rounded-[24px] bg-focus-sheet/95 border border-focus-lavender/40 shadow-xl p-sp-3 flex items-center gap-sp-3">
            <div className="w-16 h-14 shrink-0 flex items-center justify-center">
              <CritterPet petType={petType} petColor={petColor} outfit={outfit} mood="excited" size={56} reaction="Wave" reactionKey={windowKey} />
            </div>
            {speakPrompt ? (
              <div className="flex-1 min-w-0 flex items-center gap-2" aria-label={`${minutes} minute${minutes === 1 ? '' : 's'} until ${nextName}. Time to get ready.`}>
                <AlarmClock className="w-8 h-8 text-focus-lavender shrink-0" aria-hidden />
                <ArrowRight className="w-5 h-5 text-focus-muted shrink-0" aria-hidden />
                <span className="w-12 h-12 shrink-0 rounded-[14px] bg-focus-surface flex items-center justify-center" aria-hidden>
                  {getTaskIcon(nextName, 'w-7 h-7 text-focus-text', nextIcon)}
                </span>
                {nextTime && <span className="text-18 font-semibold text-focus-text tabular-nums" aria-hidden>{nextTime}</span>}
              </div>
            ) : (
              <div className="flex-1 min-w-0">
                <p className="text-16 font-semibold text-focus-text leading-tight">
                  {minutes} minute{minutes === 1 ? '' : 's'} until {nextName}!
                </p>
                <p className="text-13 text-focus-muted">Time to get ready.</p>
              </div>
            )}
            <button
              type="button"
              onClick={() => setOpen(false)}
              aria-label={speakPrompt ? 'OK' : undefined}
              className="shrink-0 min-h-11 px-4 rounded-[16px] bg-focus-lavender text-focus-sheet text-14 font-semibold"
            >
              {speakPrompt ? <Check className="w-6 h-6" strokeWidth={3} aria-hidden /> : 'OK!'}
            </button>
          </div>
        </motion.div>
      )}
    </AnimatePresence>
  );
}

/**
 * The child's screen couldn't load (offline, server down). Friendly, and it
 * keeps trying on its own: the device may be on a shelf with nobody around
 * to press anything.
 */
function ConnectionTrouble({ fullScreen, onRetry }: { fullScreen: boolean; onRetry: () => void }) {
  useEffect(() => {
    const id = window.setInterval(onRetry, 15_000);
    return () => window.clearInterval(id);
  }, [onRetry]);
  return (
    <div className={cn(fullScreen && 'min-h-dvh', 'flex items-center justify-center p-sp-6')}>
      <div className="max-w-xs flex flex-col items-center gap-sp-4 text-center" role="status">
        <CritterPet petType="rabbit" mood="happy" size={150} />
        <h1 className="text-20 font-semibold text-focus-text">Can't Reach the Internet</h1>
        <p className="text-14 text-focus-muted">We'll keep trying. Your day will show up as soon as we're back.</p>
        <Button variant="secondary" size="md" onClick={onRetry}>Try Again</Button>
      </div>
    </div>
  );
}

/**
 * One row in Today's Schedule slide-up. Matches Figma node 78:123 — time
 * column (16px hour + 12px am/pm), vertical divider, task name. Active
 * task gets a stronger iris-tinted bg; completed rows fade out with a
 * strikethrough title.
 */
function ScheduleRow({
  time,
  windowStart,
  windowEnd,
  isChore,
  name,
  icon,
  durationMin,
  important,
  fun,
  getReadyAt,
  note,
  state,
}: {
  time?: string;
  /** Instead of the usual line: "Didn’t get to it", "Waiting to start". */
  note?: string;
  windowStart?: string;
  windowEnd?: string;
  isChore?: boolean;
  name: string;
  icon?: string | null;
  durationMin?: number;
  important?: boolean;
  fun?: boolean;
  /** An event's get-ready start ("HH:MM"), before its own time. */
  getReadyAt?: string;
  state: 'done' | 'now' | 'upcoming' | 'missed';
}) {
  // Time column rules:
  //   chore + no window → "Today"
  //   chore + window    → window_start time, with full window range subtitle
  //   any other task    → its scheduled time (parent's drop position)
  const hasWindow = !!windowStart && !!windowEnd;
  const showToday = !!isChore && !hasWindow;
  const displayTime = !showToday && (time || windowStart) ? (time || windowStart) : null;
  const [hourMin, ampm] = displayTime ? splitTime12(displayTime) : ['', ''];
  // Bedtime marks the end of the day, not a timed activity — don't show a duration.
  const isBedtime = isBedtimeRow(name);
  const subtitle = (() => {
    if (note) return note;
    if (hasWindow) {
      const [s, sap] = splitTime12(windowStart!);
      const [e, eap] = splitTime12(windowEnd!);
      return `${s}${sap} – ${e}${eap}`;
    }
    if (!isBedtime && displayTime && durationMin && durationMin > 0) {
      // Exact end time too, and what kind of task it is.
      const [h, m] = displayTime.split(':').map(Number);
      const end = h * 60 + m + durationMin;
      const [e, eap] = splitTime12(`${String(Math.floor(end / 60) % 24).padStart(2, '0')}:${String(end % 60).padStart(2, '0')}`);
      const kind = important ? ' · Must finish' : fun ? ' · Fun time'
        : getReadyAt ? ` · Get ready ${splitTime12(getReadyAt).join('')}` : '';
      return `Until ${e}${eap} · ${formatDuration(durationMin)}${kind}`;
    }
    return null;
  })();

  return (
    <div
      className={cn(
        'flex items-stretch gap-sp-3 p-sp-4 rounded-[24px]',
        state === 'now'
          ? 'bg-focus-lavender/20 ring-1 ring-focus-lavender'
          : 'bg-focus-surface',
        (state === 'done' || state === 'missed') && 'opacity-60',
      )}
    >
      {/* Time column */}
      <div className="shrink-0 w-11 text-right text-focus-text flex flex-col items-end justify-center">
        {showToday ? (
          <span className="text-12 leading-tight uppercase tracking-wider">Today</span>
        ) : displayTime ? (
          <>
            <span className="text-16 leading-tight">{hourMin}</span>
            <span className="text-12 leading-tight">{ampm}</span>
          </>
        ) : (
          <span className="text-12 leading-tight uppercase tracking-wider">Today</span>
        )}
      </div>

      {/* Divider */}
      <div className="shrink-0 w-px self-stretch bg-focus-muted/30" />

      {/* Info */}
      <div className="flex-1 min-w-0 flex items-center gap-sp-2">
        {getTaskIcon(name, "w-5 h-5 text-focus-muted shrink-0", icon)}
        <div className="flex-1 min-w-0 flex flex-col justify-center">
          <p
            className={cn(
              'text-16 text-focus-text truncate',
              state === 'done' && 'line-through',
            )}
          >
            {name}
          </p>
          {subtitle && (
            <p className="text-12 text-focus-muted truncate">{subtitle}</p>
          )}
        </div>
      </div>
    </div>
  );
}

/**
 * The breathing room between two tasks, shown to the child so the day reads as
 * "busy, then yours" rather than a wall of obligations. Dashed and unfilled so
 * it never looks like something to tick off.
 */
function FreeTimeRow({
  startMin,
  durationMin,
  state,
}: {
  startMin: number;
  durationMin: number;
  state: 'done' | 'now' | 'upcoming';
}) {
  const hhmm = `${Math.floor(startMin / 60).toString().padStart(2, '0')}:${(startMin % 60).toString().padStart(2, '0')}`;
  const [hourMin, ampm] = splitTime12(hhmm);

  return (
    <div
      className={cn(
        'flex items-stretch gap-sp-3 p-sp-4 rounded-[24px] border border-dashed',
        state === 'now'
          ? 'border-focus-mint/70 bg-focus-mint/10'
          : 'border-focus-muted/30 bg-transparent',
        state === 'done' && 'opacity-40',
      )}
    >
      {/* Time column */}
      <div className="shrink-0 w-11 text-right text-focus-muted flex flex-col items-end justify-center">
        <span className="text-16 leading-tight">{hourMin}</span>
        <span className="text-12 leading-tight">{ampm}</span>
      </div>

      {/* Divider */}
      <div className="shrink-0 w-px self-stretch bg-focus-muted/20" />

      {/* Info */}
      <div className="flex-1 min-w-0 flex items-center gap-sp-2">
        {getTaskIcon("Free time", "w-5 h-5 text-focus-mint shrink-0", "free")}
        <div className="flex-1 min-w-0 flex flex-col justify-center">
          <p className="text-16 text-focus-text/80 truncate">Free Time</p>
          <p className="text-12 text-focus-muted truncate">{formatDuration(durationMin)} all yours</p>
        </div>
      </div>
    </div>
  );
}

/** What Biscuit says (or, in picture view, the emoji) while playing in free time. */
const FREE_TIME_PROMPTS: Partial<Record<PetActivity, [string, string]>> = {
  reading: ["A little quiet time!", "📖"],
  sports: ["Let’s get moving!", "⚽"],
  drawing: ["Let’s draw a picture!", "🎨"],
  bubbles: ["Bubbles!", "✨"],
  outside: ["Let’s play outside!", "🍃"],
};

type PictureRow =
  | { kind: 'task'; task: { id: string; name: string; icon?: string | null; duration?: number; scheduled_time?: string | null; event_start?: string | null; window_start?: string | null; type?: string; isCompleted?: boolean } }
  | { kind: 'free'; id: string; startMin: number; durationMin: number };

const PARTS = ['Morning', 'Afternoon', 'Evening', 'Anytime'] as const;
const PART_ICONS: Record<(typeof PARTS)[number], typeof Sun> = { Morning: Sunrise, Afternoon: Sun, Evening: Moon, Anytime: ListChecks };

/**
 * Picture view's day: morning / afternoon / evening, a big picture for each
 * thing, when it starts, and its length as blocks (one per ten minutes), so
 * a child still learning the clock sees the time next to something they know.
 */
function PictureDay({ rows, focusTaskId, nowMinutes }: { rows: PictureRow[]; focusTaskId: string | null; nowMinutes: number }) {
  const startOf = (row: PictureRow) => {
    if (row.kind === 'free') return row.startMin;
    // An event shows at its own time, not when getting ready starts.
    const t = displayStart(row.task) || row.task.window_start;
    if (!t || row.task.type === 'floating') return null;
    const [h, m] = t.slice(0, 5).split(':').map(Number);
    return h * 60 + m;
  };
  const partOf = (start: number | null) =>
    start == null ? 'Anytime' : start < 12 * 60 ? 'Morning' : start < 17 * 60 ? 'Afternoon' : 'Evening';
  const groups = PARTS.map(part => ({ part, rows: rows.filter(r => partOf(startOf(r)) === part) })).filter(g => g.rows.length);
  return (
    <div className="flex flex-col gap-sp-3">
      {groups.map(({ part, rows: partRows }) => (
        <section key={part} aria-label={part} className="flex flex-col gap-sp-1">
          {(() => {
            const PartIcon = PART_ICONS[part];
            return <PartIcon className="w-7 h-7 text-focus-muted mx-sp-2" aria-hidden />;
          })()}
          {partRows.map(row => {
            const start = startOf(row);
            const minutes = row.kind === 'free' ? row.durationMin : displayDuration(row.task);
            const done = row.kind === 'task'
              ? !!row.task.isCompleted
              : start != null && nowMinutes >= start + minutes;
            const now = row.kind === 'task'
              ? focusTaskId === row.task.id && !done
              : start != null && !done && nowMinutes >= start;
            const name = row.kind === 'free' ? 'Free Time' : row.task.name;
            const blocks = Math.min(6, Math.max(1, Math.round(minutes / 10)));
            const isBedtime = isBedtimeRow(name);
            return (
              <div
                key={row.kind === 'free' ? row.id : row.task.id}
                className={cn(
                  'flex items-center gap-sp-3 p-sp-3 rounded-[24px]',
                  row.kind === 'free' ? 'border border-dashed border-white/25' : 'bg-focus-surface',
                  now && 'bg-focus-lavender/20 ring-1 ring-focus-lavender',
                  done && 'opacity-50',
                )}
              >
                <span className="shrink-0 w-14 h-14 rounded-[18px] bg-focus-raised flex items-center justify-center">
                  {row.kind === 'free'
                    ? getTaskIcon('Free time', 'w-8 h-8 text-focus-mint', 'free')
                    : getTaskIcon(name, 'w-8 h-8 text-focus-text', row.task.icon)}
                </span>
                <div className="flex-1 min-w-0 flex flex-col gap-1.5">
                  <p className={cn('text-18 text-focus-text truncate', done && 'line-through')}>{name}</p>
                  <span className="flex items-center gap-2.5">
                    {start != null && (() => {
                      const [hm, ampm] = splitTime12(`${String(Math.floor(start / 60)).padStart(2, '0')}:${String(start % 60).padStart(2, '0')}`);
                      return <span className="text-16 font-semibold text-focus-text tabular-nums">{hm}<span className="text-12 font-normal ml-0.5">{ampm}</span></span>;
                    })()}
                    {minutes > 0 && !isBedtime && (
                      <span className="flex gap-1" aria-label={`About ${formatDuration(minutes)}`}>
                        {Array.from({ length: blocks }, (_, i) => (
                          <span key={i} className={cn('w-3.5 h-3.5 rounded-[4px]', row.kind === 'free' ? 'bg-focus-mint/60' : 'bg-focus-lavender/60')} />
                        ))}
                      </span>
                    )}
                  </span>
                </div>
                {now && (
                  <span className="shrink-0 w-9 h-9 rounded-full bg-focus-lavender text-focus-sheet flex items-center justify-center" aria-label="Now">
                    <Play className="w-4 h-4 fill-current ml-0.5" aria-hidden />
                  </span>
                )}
                {done && <Check className="shrink-0 w-6 h-6 text-focus-mint" aria-label="Done" />}
              </div>
            );
          })}
        </section>
      ))}
    </div>
  );
}

function splitTime12(hhmm: string): [string, string] {
  const [h, m] = hhmm.split(':');
  const hour = parseInt(h, 10);
  const ampm = hour >= 12 ? 'pm' : 'am';
  const display = hour === 0 ? 12 : hour > 12 ? hour - 12 : hour;
  return [`${display}:${m}`, ampm];
}

export default ChildInterface;
