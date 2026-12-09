-- Streaks: something a child does several planned days in a row (src/utils/streaks.ts). It follows a
-- task or chore (task_id: each planned day it is done counts), or anything else a grown-up ticks
-- themself ("Stayed in bed all night"). A missed planned day starts it again, quietly. Reaching the
-- goal is a win; the stars for it are given by a grown-up (streak_wins), never by themselves.

create table if not exists public.streaks (
  id uuid primary key default gen_random_uuid(),
  child_id uuid not null references public.children(id) on delete cascade,
  title text not null check (char_length(title) between 1 and 40),
  icon text,
  -- the task or chore it follows; null: a grown-up ticks each day
  task_id uuid references public.tasks(id) on delete set null,
  goal integer not null default 5 check (goal between 2 and 31),
  -- the stars a grown-up is offered to give at the goal
  stars integer not null default 5 check (stars between 0 and 100),
  -- a night streak ("5 nights"): the handheld shows its row at bedtime
  night boolean not null default false,
  is_active boolean not null default true,
  -- the household's day (Pacific) it counts from
  starts_on date not null default ((now() at time zone 'America/Los_Angeles')::date),
  created_by uuid default auth.uid() references auth.users(id) on delete set null,
  created_at timestamptz not null default now()
);
create index if not exists streaks_child_idx on public.streaks (child_id);

-- A grown-up's word for one day: done, or not that day. For a streak with no task it is the only
-- record; for one that follows a task it overrides what the task's completions say.
create table if not exists public.streak_marks (
  id uuid primary key default gen_random_uuid(),
  streak_id uuid not null references public.streaks(id) on delete cascade,
  child_id uuid not null references public.children(id) on delete cascade,
  date date not null,
  done boolean not null,
  created_at timestamptz not null default now(),
  unique (streak_id, date)
);
create index if not exists streak_marks_child_idx on public.streak_marks (child_id, date);

-- The stars a grown-up gave for reaching the goal on a day (once per win).
create table if not exists public.streak_wins (
  id uuid primary key default gen_random_uuid(),
  streak_id uuid not null references public.streaks(id) on delete cascade,
  child_id uuid not null references public.children(id) on delete cascade,
  reached_on date not null,
  stars integer not null default 0 check (stars between 0 and 100),
  created_by uuid default auth.uid() references auth.users(id) on delete set null,
  created_at timestamptz not null default now(),
  unique (streak_id, reached_on)
);

do $$
declare
  t text;
begin
  foreach t in array array['streaks', 'streak_marks', 'streak_wins'] loop
    execute format('alter table public.%I enable row level security', t);
    execute format('create policy "%s_select_household" on public.%I for select using (child_id in (select c.id from public.children c where public.is_household_member(c.household_id)))', t, t);
    execute format('create policy "%s_insert_household" on public.%I for insert with check (child_id in (select c.id from public.children c where public.is_household_member(c.household_id)))', t, t);
    execute format('create policy "%s_update_household" on public.%I for update using (child_id in (select c.id from public.children c where public.is_household_member(c.household_id)))', t, t);
    execute format('create policy "%s_delete_household" on public.%I for delete using (child_id in (select c.id from public.children c where public.is_household_member(c.household_id)))', t, t);
  end loop;
  -- the handheld's day plan is built from the first two: a change bumps the child's change number
  foreach t in array array['streaks', 'streak_marks'] loop
    execute format('drop trigger if exists bump_child_plan_version on public.%I', t);
    execute format('create trigger bump_child_plan_version after insert or update or delete on public.%I
                    for each row execute function public.bump_child_plan_version(''child_id'')', t);
  end loop;
end;
$$;
