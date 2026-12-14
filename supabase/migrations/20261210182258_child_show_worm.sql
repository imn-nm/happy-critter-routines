-- Running late shows the worm eating fun time (the default). Off: nothing
-- shows on the child's screen; nice-to-have tasks still give up their time.
alter table public.children
  add column if not exists show_worm boolean not null default true;
