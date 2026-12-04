-- How loud the child's MyToki is, 0..100, set in the app or on the MyToki itself.
-- device_volume: the level now (the MyToki reports its own slider, a grown-up sets it in the child's
--   settings); null until either has.
-- device_volume_at: when a grown-up last set it. The day plan carries both (child.volume,
--   child.volume_set) and the MyToki takes the level once, when the stamp is new to it, so the
--   child's own slider stays free after. A level the MyToki reports leaves the stamp alone.
-- Both bump the child's plan version (the children trigger), so the handheld sees a change within
-- its 30 s look.
alter table public.children
  add column if not exists device_volume smallint check (device_volume between 0 and 100),
  add column if not exists device_volume_at timestamptz;
