import { useMemo, useState, useEffect } from 'react';
import { Card } from '@/components/ui/card';
import { Badge } from '@/components/ui/badge';
import { Clock, Calendar, BookOpen, Gamepad2, Target } from "@/components/icons/Iconly";
import { Child, useChildren } from '@/hooks/useChildren';
import { Task } from '@/hooks/useTasks';
import { supabase } from '@/integrations/supabase/client';
import { format, parse, addDays, isAfter, isBefore, startOfDay, endOfDay } from 'date-fns';
import { repeatEnded } from '@/utils/repeatEnds';

interface UpcomingEvent {
  id: string;
  name: string;
  time: string;
  date: Date;
  duration?: number;
  type: 'scheduled' | 'regular' | 'flexible';
  coins?: number;
  childNames: string[];
  childIds: string[];
}

const UpcomingEventsForAll = () => {
  const { children } = useChildren();
  const [allTasks, setAllTasks] = useState<Task[]>([]);
  const [loading, setLoading] = useState(true);

  // Fetch all tasks for all children
  useEffect(() => {
    const fetchAllTasks = async () => {
      if (children.length === 0) return;
      
      try {
        const childIds = children.map(c => c.id);
        const { data, error } = await supabase
          .from('tasks')
          .select('*')
          .in('child_id', childIds)
          .order('sort_order', { ascending: true });

        if (error) throw error;
        console.log('All tasks with details:', data?.map(t => ({
          id: t.id,
          name: t.name,
          child_id: t.child_id,
          type: t.type,
          scheduled_time: t.scheduled_time,
          recurring_days: t.recurring_days,
          is_recurring: t.is_recurring
        })));
        setAllTasks((data || []) as Task[]);
      } catch (error) {
        console.error('Error fetching all tasks:', error);
      } finally {
        setLoading(false);
      }
    };

    fetchAllTasks();
  }, [children]);
  
  const allUpcomingEvents = useMemo(() => {
    // Same name + same date + same time across multiple children should show
    // up as one tile with all child badges, not one tile per child.
    const grouped = new Map<string, UpcomingEvent>();
    const now = new Date();
    const currentTime = format(now, 'HH:mm');

    // Include any non-system task with a scheduled time — recurring OR one-off.
    const systemTaskNames = ['wake', 'breakfast', 'school', 'lunch', 'dinner', 'bedtime'];
    const scheduledTasks = allTasks.filter(task => {
      if (task.is_active === false) return false;
      const hasScheduledTime = task.scheduled_time && task.scheduled_time.trim() !== '';
      if (!hasScheduledTime) return false;
      const isSystemTask = systemTaskNames.some(s => task.name.toLowerCase().includes(s));
      if (isSystemTask) return false;
      // Recurring needs days; one-off needs a task_date.
      if (task.is_recurring) return (task.recurring_days?.length ?? 0) > 0;
      return !!task.task_date;
    });

    const addEventForDate = (task: Task, child: Child, eventDate: Date, taskTime: string) => {
      const dateKey = format(eventDate, 'yyyy-MM-dd');
      const groupKey = `${task.name.toLowerCase()}|${dateKey}|${taskTime}`;
      const existing = grouped.get(groupKey);
      if (existing) {
        if (!existing.childIds.includes(child.id)) {
          existing.childIds.push(child.id);
          existing.childNames.push(child.name);
        }
      } else {
        grouped.set(groupKey, {
          id: groupKey,
          name: task.name,
          time: taskTime,
          date: eventDate,
          duration: task.duration,
          type: task.type,
          coins: task.coins,
          childNames: [child.name],
          childIds: [child.id],
        });
      }
    };

    scheduledTasks.forEach(task => {
      const child = children.find(c => c.id === task.child_id);
      if (!child) return;

      const taskTime = task.scheduled_time!.slice(0, 5);

      if (task.is_recurring) {
        // Walk the next 2 weeks and emit for each matching day-of-week.
        for (let dayOffset = 0; dayOffset <= 14; dayOffset++) {
          const eventDate = addDays(now, dayOffset);
          const dayOfWeek = format(eventDate, 'EEEE').toLowerCase();
          const dateKey = format(eventDate, 'yyyy-MM-dd');

          if (!task.recurring_days?.includes(dayOfWeek)) continue;
          if (task.excluded_dates?.includes(dateKey) || repeatEnded(task, dateKey)) continue;

          const isToday = dayOffset === 0;
          if (isToday && taskTime <= currentTime) continue;

          addEventForDate(task, child, eventDate, taskTime);
        }
      } else if (task.task_date) {
        // One-off task — only emit if it's within the next 2 weeks and still ahead.
        const eventDate = parse(task.task_date, 'yyyy-MM-dd', new Date());
        const today = startOfDay(now);
        const horizon = addDays(today, 14);
        if (eventDate < today || eventDate > horizon) return;
        const isToday = format(eventDate, 'yyyy-MM-dd') === format(now, 'yyyy-MM-dd');
        if (isToday && taskTime <= currentTime) return;
        addEventForDate(task, child, eventDate, taskTime);
      }
    });

    // Sort by date and time, take the next 5 events
    return Array.from(grouped.values())
      .sort((a, b) => {
        const dateTimeA = parse(a.time, 'HH:mm', a.date).getTime();
        const dateTimeB = parse(b.time, 'HH:mm', b.date).getTime();
        return dateTimeA - dateTimeB;
      })
      .slice(0, 5);
  }, [allTasks, children]);

  const getIcon = (name: string) => {
    if (name.toLowerCase().includes('study') || name.toLowerCase().includes('homework')) return <BookOpen className="w-4 h-4" />;
    if (name.toLowerCase().includes('play') || name.toLowerCase().includes('game')) return <Gamepad2 className="w-4 h-4" />;
    if (name.toLowerCase().includes('practice') || name.toLowerCase().includes('lesson')) return <Target className="w-4 h-4" />;
    return <Clock className="w-4 h-4" />;
  };

  const formatTime = (timeStr: string) => {
    const [hours, minutes] = timeStr.split(':');
    const hour = parseInt(hours);
    const ampm = hour >= 12 ? 'PM' : 'AM';
    const displayHour = hour === 0 ? 12 : hour > 12 ? hour - 12 : hour;
    return `${displayHour}:${minutes}${ampm}`;
  };

  const formatDate = (date: Date) => {
    const today = startOfDay(new Date());
    const tomorrow = addDays(today, 1);
    const eventDate = startOfDay(date);
    
    if (eventDate.getTime() === today.getTime()) return 'Today';
    if (eventDate.getTime() === tomorrow.getTime()) return 'Tomorrow';
    return format(date, 'MMM d');
  };

  const getTypeColor = (type: string) => {
    switch (type) {
      case 'scheduled': return 'bg-focus-iris/20 text-focus-iris';
      case 'regular': return 'bg-focus-mint/20 text-focus-mint';
      case 'flexible': return 'bg-focus-amber/20 text-focus-amber';
      default: return 'bg-focus-raised text-focus-muted';
    }
  };

  if (allUpcomingEvents.length === 0) {
    return (
      <div className="bg-focus-surface rounded-[24px] p-5">
        <div className="flex items-center gap-2 mb-4">
          <Calendar className="w-5 h-5 text-focus-muted" />
          <h2 className="font-semibold text-18 text-focus-text">Upcoming Events</h2>
        </div>
        <div className="text-center py-6">
          <div className="text-4xl mb-2">📅</div>
          <h3 className="text-16 font-semibold text-focus-text mb-1">No Scheduled Tasks</h3>
          <p className="text-focus-muted text-14">
            No scheduled tasks found for the next two weeks.
          </p>
        </div>
      </div>
    );
  }

  return (
    <Card className="p-5 bg-focus-surface rounded-[24px] border-0">
      <div className="flex items-center gap-2 mb-4">
        <Calendar className="w-5 h-5 text-focus-muted" />
        <h2 className="font-semibold text-18 text-focus-text">Upcoming Events</h2>
        <span className="text-12 text-focus-muted ml-auto">Next 2 weeks</span>
      </div>
      <div className="space-y-2">
        {allUpcomingEvents.map((event, index) => (
          <div
            key={event.id}
            className={`flex items-center gap-3 p-3 rounded-[20px] border transition-colors ${
              index === 0 ? 'border-focus-pink bg-focus-raised' : 'border-transparent bg-focus-bg/60'
            }`}
          >
            {/* Icon */}
            <div className={`p-2 rounded-full shrink-0 ${
              event.type === 'scheduled' ? 'bg-focus-iris/20 text-focus-iris' :
              event.type === 'regular' ? 'bg-focus-mint/20 text-focus-mint' : 'bg-focus-amber/20 text-focus-amber'
            }`}>
              {getIcon(event.name)}
            </div>
            
            {/* Content */}
            <div className="flex-1 min-w-0">
              <div className="flex flex-col sm:flex-row sm:items-center sm:justify-between gap-1 sm:gap-2 mb-1">
                <div className="flex items-center gap-2 min-w-0 flex-wrap">
                  <h4 className="font-semibold text-focus-text truncate text-14">{event.name}</h4>
                  {event.childNames.map((name) => (
                    <Badge key={name} variant="secondary" className="text-12 shrink-0">
                      {name}
                    </Badge>
                  ))}
                </div>
                <div className="flex flex-col sm:flex-row sm:items-center gap-1 sm:gap-2 text-12">
                  <span className="text-focus-muted">
                    {formatDate(event.date)}
                  </span>
                  <span className="font-semibold text-focus-text">
                    {formatTime(event.time)}
                  </span>
                </div>
              </div>
              
              <div className="flex items-center gap-2 flex-wrap">
                {event.duration && event.duration > 0 && (
                  <span className="text-12 text-focus-muted">
                    {Math.floor(event.duration / 60)}h {event.duration % 60}m
                  </span>
                )}
                {typeof event.coins === 'number' && event.coins > 0 && (
                  <span className="text-12 text-focus-lime font-semibold">
                    {event.coins} stars
                  </span>
                )}
              </div>
            </div>
          </div>
        ))}
      </div>
    </Card>
  );
};

export default UpcomingEventsForAll;