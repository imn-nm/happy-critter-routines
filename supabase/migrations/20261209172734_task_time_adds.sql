-- "More time": a grown-up adds minutes to one of today's tasks. The task gets longer on that day
-- only, the movable tasks behind it move later, and School, events and bedtime hold their time
-- (utils/liveDay applyMoreTime). Every screen and the handheld read it from here.

create table if not exists public.task_time_adds (
  id uuid primary key default gen_random_uuid(),
  child_id uuid not null references public.children(id) on delete cascade,
  task_id uuid not null references public.tasks(id) on delete cascade,
  minutes integer not null check (minutes between 1 and 120),
  -- the household's day (Pacific) it counts for
  date date not null default ((now() at time zone 'America/Los_Angeles')::date),
  created_by uuid default auth.uid() references auth.users(id) on delete set null,
  created_at timestamptz not null default now()
);

create index if not exists task_time_adds_child_idx on public.task_time_adds (child_id, date);

alter table public.task_time_adds enable row level security;

create policy "task_time_adds_select_household"
  on public.task_time_adds for select
  using (child_id in (
    select c.id from public.children c where public.is_household_member(c.household_id)
  ));

create policy "task_time_adds_insert_household"
  on public.task_time_adds for insert
  with check (child_id in (
    select c.id from public.children c where public.is_household_member(c.household_id)
  ));

-- "Take it back"
create policy "task_time_adds_delete_household"
  on public.task_time_adds for delete
  using (child_id in (
    select c.id from public.children c where public.is_household_member(c.household_id)
  ));

-- the handheld's day plan is built from it: a change bumps the child's change number
drop trigger if exists bump_child_plan_version on public.task_time_adds;
create trigger bump_child_plan_version after insert or update or delete on public.task_time_adds
  for each row execute function public.bump_child_plan_version('child_id');
