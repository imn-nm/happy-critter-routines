// The MyToki handheld's server (device/platform/esp32s3: CONFIG_MYTOKI_DAY_URL and _EVENTS_URL are
// both this function). The handheld sends its own token (Authorization: Bearer), tied to one child
// in mytoki_devices, so the gateway's JWT check is off for this function and it checks the token.
//   GET   the child's day plan (device/docs/day-plan.md), built from the same rows and the same
//         code as the Circle in the browser: plan.js is src/lib/devicePlan.ts, bundled by
//         `npm run device:function`. Its ETag is the child's change number (child_plan_versions,
//         bumped by every row the plan is built from), today and the plan code's build: a handheld
//         that sends it back (If-None-Match) while nothing changed gets 304, for one small query.
//   POST  one thing the child did on the handheld, saved as the browser's ChildCircleView saves it.
//         The handheld retries anything but a 2xx, oldest first, so what can never be saved (a task
//         that isn't this child's) is answered 200 "ignored" rather than blocking the rest.
import { createClient } from "https://esm.sh/@supabase/supabase-js@2.45.4";
import {
  devicePlan,
  getPSTDateString,
  toPSTDateString,
  STREAK_LOOKBACK_DAYS,
  missingSystemTaskRows,
  normalizeOutfit,
  PLAN_REV,
  resolvePetColour,
  resolvePetId,
  SYSTEM_TASK_NAMES,
} from "./plan.js";

const db = createClient(Deno.env.get("SUPABASE_URL")!, Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!, {
  auth: { persistSession: false },
});

// Browsers may ask too (the simulator page, a grown-up checking a handheld): only a handheld's
// token gets an answer, so any origin may ask.
const cors = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Headers": "authorization, content-type, if-none-match",
  "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
  "Access-Control-Expose-Headers": "etag",
};

const reply = (status: number, body: unknown, headers: Record<string, string> = {}) =>
  new Response(JSON.stringify(body), { status, headers: { "Content-Type": "application/json", ...cors, ...headers } });

const sha256 = async (text: string) =>
  [...new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(text)))]
    .map((b) => b.toString(16).padStart(2, "0"))
    .join("");

/** The handheld behind the request's token and its child's change number, or null (one call, which
 * also notes the handheld was seen, at most every 10 minutes). */
async function deviceFor(req: Request) {
  const token = req.headers.get("authorization")?.match(/^Bearer\s+(\S{20,})$/i)?.[1];
  if (!token) return null;
  const { data, error } = await db.rpc("mytoki_device_check", { p_token_hash: await sha256(token) });
  if (error) throw error;
  const row = (data as { device_id: string; child_id: string; plan_version: number | string }[] | null)?.[0];
  return row ? { id: row.device_id, child_id: row.child_id, version: String(row.plan_version) } : null;
}

const must = <T>({ data, error }: { data: T; error: unknown }) => {
  if (error) throw error;
  return data;
};

/* ------------------------------------------------------------------ GET: the day plan */
async function dayPlan(childId: string) {
  // The built-in rows first, as the child's screen does on opening (ensureSystemTasksExist).
  const builtins = must(await db.from("tasks").select("name").eq("child_id", childId).in("name", SYSTEM_TASK_NAMES)) ?? [];
  for (const row of missingSystemTaskRows(childId, builtins)) {
    const { error } = await db.from("tasks").insert(row);
    if (error && error.code !== "23505") throw error; // 23505: another screen made it first
  }
  // What the browser's hooks load (useChildren, useTasks, useRewards, useTaskSessions, useHolidays,
  // useUnseenParentNotes, useFreeTimeGrants, useMoreTime).
  const today = getPSTDateString();
  const since = new Date(Date.now() - 36 * 3600 * 1000).toISOString();
  const [child, tasks, completions, rewards, purchases, sessions, holidays, notes, freeTime, moreTime] = await Promise.all([
    db.from("children").select("*").eq("id", childId).single(),
    db.from("tasks").select("*").eq("child_id", childId).order("sort_order", { ascending: true }),
    db.from("task_completions").select("*").eq("child_id", childId).eq("date", today),
    db.from("rewards").select("*").eq("child_id", childId).order("cost", { ascending: true }),
    db.from("reward_purchases").select("*").eq("child_id", childId).order("purchased_at", { ascending: false }),
    db.from("task_sessions").select("*").eq("child_id", childId).gte("started_at", since).order("started_at", { ascending: true }),
    db.from("holidays").select("*").eq("child_id", childId).order("date", { ascending: true }),
    db.from("parent_notes").select("*").eq("child_id", childId).is("seen_at", null).order("created_at", { ascending: true }).limit(20),
    db.from("free_time_grants").select("id, minutes, starts_at").eq("child_id", childId).gte("starts_at", since).order("starts_at", { ascending: true }),
    db.from("task_time_adds").select("id, task_id, minutes, date").eq("child_id", childId).eq("date", today),
  ]);
  // Streaks, when the child has any: their marks, and when the tasks they follow were done.
  const streakRows = must(await db.from("streaks").select("*").eq("child_id", childId).eq("is_active", true)) ?? [];
  let streaks;
  if (streakRows.length) {
    const from = new Date(Date.now() - (STREAK_LOOKBACK_DAYS + 2) * 86400 * 1000).toISOString().slice(0, 10);
    const taskIds = streakRows.map((s) => s.task_id).filter(Boolean);
    const [marks, done] = await Promise.all([
      db.from("streak_marks").select("streak_id, date, done").eq("child_id", childId).gte("date", from),
      taskIds.length
        ? db.from("task_completions").select("task_id, date").eq("child_id", childId).in("task_id", taskIds).gte("date", from)
        : Promise.resolve({ data: [], error: null }),
    ]);
    streaks = { streaks: streakRows, marks: must(marks) ?? [], completions: must(done) ?? [] };
  }
  return devicePlan({
    streaks,
    child: must(child),
    tasks: must(tasks) ?? [],
    completions: must(completions) ?? [],
    rewards: must(rewards) ?? [],
    purchases: must(purchases) ?? [],
    sessions: must(sessions) ?? [],
    holidays: must(holidays) ?? [],
    notes: must(notes) ?? [],
    freeTime: must(freeTime) ?? [],
    moreTime: must(moreTime) ?? [],
  });
}

/* ------------------------------------------------------------------ POST: what the child did */
interface DeviceEvent {
  type: string;
  child_id?: string;
  task_id?: string;
  reward_id?: string;
  note_id?: string;
  date?: string;
  at?: string;
  value?: number;
  outfit?: Record<string, string | null>;
  pet_type?: string;
  pet_color?: string;
}

/** Pacific "YYYY-MM-DD" + "HH:MM" as an ISO timestamp (what the handheld did offline keeps its
 * time), or undefined to let the database stamp it now. */
function pacificIso(date?: string, at?: string) {
  if (!date || !at || !/^\d{4}-\d{2}-\d{2}$/.test(date) || !/^\d{2}:\d{2}$/.test(at)) return undefined;
  const [y, mo, d] = date.split("-").map(Number);
  const [h, mi] = at.split(":").map(Number);
  const fmt = new Intl.DateTimeFormat("en-US", {
    timeZone: "America/Los_Angeles", hourCycle: "h23",
    year: "numeric", month: "2-digit", day: "2-digit", hour: "2-digit", minute: "2-digit", second: "2-digit",
  });
  const offset = (t: number) => {
    const p = Object.fromEntries(fmt.formatToParts(new Date(t)).map((x) => [x.type, x.value]));
    return Date.UTC(+p.year, +p.month - 1, +p.day, +p.hour, +p.minute, +p.second) - t;
  };
  const wall = Date.UTC(y, mo - 1, d, h, mi);
  let t = wall - offset(wall);
  t = wall - offset(t); // once more, for a time near the clocks changing
  const iso = new Date(t).toISOString();
  return t > Date.now() + 5 * 60 * 1000 ? undefined : iso; // a handheld clock in the future: use now
}

/** The day an event belongs to. The handheld's own date when it is believable: today or one of the
 * last 7 days (it may have been out of reach). Today when the date is missing or in the future (a
 * wrong clock: it used to be taken as it came, so a "done" could land on a day that has not
 * happened). null when it is older than that: nothing to save. */
function eventDay(date?: string): string | null {
  const today = getPSTDateString();
  if (!date || !/^\d{4}-\d{2}-\d{2}$/.test(date) || date > today) return today;
  const age = Math.round((Date.parse(today) - Date.parse(date)) / 86400000);
  return age <= 7 ? date : null;
}

/** A device id that is not a uuid can never match a row (and makes the database raise an error). */
const isUuid = (id?: string) => !!id && /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i.test(id);

/** Is this row this child's? */
const owned = async (table: "tasks" | "rewards" | "parent_notes", id: string | undefined, childId: string) => {
  if (!isUuid(id)) return null;
  return must(await db.from(table).select("*").eq("id", id).eq("child_id", childId).maybeSingle());
};

const ignored = (why: string) => ({ ignored: why });

async function save(childId: string, ev: DeviceEvent) {
  if (ev.child_id && ev.child_id !== childId) return ignored("another child");
  const at = pacificIso(ev.date, ev.at);
  switch (ev.type) {
    case "task_done":
    case "chore_done": {
      if (!(await owned("tasks", ev.task_id, childId))) return ignored("not this child's task");
      const day = eventDay(ev.date);
      if (!day) return ignored("too long ago");
      const { error } = await db.from("task_completions").insert({
        child_id: childId,
        task_id: ev.task_id,
        coins_earned: 0,
        duration_spent: ev.type === "task_done" ? Math.round((ev.value ?? 0) / 60) : 0,
        date: day,
        ...(at ? { completed_at: at } : {}),
      });
      if (error && error.code !== "23505") throw error; // 23505: already done today
      if (ev.type === "task_done") {
        // as the Circle does: Biscuit cheers up, and the task's running timer stops
        const child = must(await db.from("children").select("pet_happiness").eq("id", childId).single());
        if ((child?.pet_happiness ?? 0) < 70) must(await db.from("children").update({ pet_happiness: 70 }).eq("id", childId));
        const running = must(await db.from("task_sessions").select("id, started_at").eq("child_id", childId).eq("task_id", ev.task_id!).eq("is_active", true)) ?? [];
        for (const s of running) {
          const seconds = Math.max(0, Math.round((Date.now() - new Date(s.started_at).getTime()) / 1000));
          must(await db.from("task_sessions").update({ is_active: false, ended_at: new Date().toISOString(), total_duration: seconds }).eq("id", s.id));
        }
      }
      return { saved: ev.type };
    }
    case "chore_undo": {
      // a chore checked by mistake on the handheld: today's completion goes, unless a grown-up
      // has already given stars for it (taking those back is the parent's Undo)
      if (!(await owned("tasks", ev.task_id, childId))) return ignored("not this child's task");
      const date = eventDay(ev.date);
      if (!date) return ignored("too long ago");
      const rows = must(await db.from("task_completions").select("id, coins_earned").eq("child_id", childId).eq("task_id", ev.task_id!).eq("date", date)) ?? [];
      if (rows.some((r) => (r.coins_earned ?? 0) > 0)) return ignored("stars given");
      for (const r of rows) must(await db.from("task_completions").delete().eq("id", r.id));
      return { saved: ev.type };
    }
    case "task_start":
    case "next_now": {
      if (!(await owned("tasks", ev.task_id, childId))) return ignored("not this child's task");
      must(await db.from("task_sessions").update({ is_active: false, ended_at: new Date().toISOString() }).eq("child_id", childId).eq("is_active", true));
      must(await db.from("task_sessions").insert({
        child_id: childId,
        task_id: ev.task_id,
        kind: ev.type === "task_start" ? "start" : "next_now",
        ...(at ? { started_at: at } : {}),
      }));
      return { saved: ev.type };
    }
    case "im_up": {
      // "I'm up" (or the first thing done on Wake Up): the morning runs from this minute. Kept as a
      // start on the Wake Up row, once a day; the plan lays the morning out from it (applyLateMorning).
      const wake = await owned("tasks", ev.task_id, childId);
      if (!wake || wake.name !== "Wake Up") return ignored("not this child's Wake Up");
      const since = new Date(Date.now() - 20 * 3600 * 1000).toISOString();
      const earlier = must(await db.from("task_sessions").select("started_at").eq("child_id", childId).eq("task_id", wake.id).gte("started_at", since)) ?? [];
      const day = eventDay(ev.date);
      if (!day) return ignored("too long ago");
      if (earlier.some((s) => toPSTDateString(s.started_at) === day)) return ignored("already up");
      const when = at ?? new Date().toISOString();
      must(await db.from("task_sessions").insert({ child_id: childId, task_id: wake.id, kind: "start", started_at: when, is_active: false, ended_at: when }));
      return { saved: ev.type };
    }
    case "reward_request": {
      const reward = await owned("rewards", ev.reward_id, childId);
      if (!reward) return ignored("not this child's reward");
      // the handheld may send it again after a lost answer: one waiting ask per reward
      const latest = must(await db.from("reward_purchases").select("status").eq("child_id", childId).eq("reward_id", reward.id).order("purchased_at", { ascending: false }).limit(1).maybeSingle());
      if (latest?.status === "pending") return ignored("already waiting");
      must(await db.from("reward_purchases").insert({ child_id: childId, reward_id: reward.id, coins_spent: reward.cost, status: "pending" }));
      return { saved: ev.type };
    }
    case "note_seen": {
      const note = await owned("parent_notes", ev.note_id, childId);
      if (!note) return ignored("not this child's note");
      // markParentNoteSeen: a star note clears the older star notes with it
      let q = db.from("parent_notes").update({ seen_at: new Date().toISOString() }).eq("child_id", childId).is("seen_at", null);
      q = note.kind === "star" ? q.eq("kind", "star").lte("created_at", note.created_at) : q.eq("id", note.id);
      must(await q);
      return { saved: ev.type };
    }
    case "outfit": {
      if (!ev.outfit || typeof ev.outfit !== "object") return ignored("no outfit");
      must(await db.from("children").update({ pet_outfit: normalizeOutfit(ev.outfit) }).eq("id", childId));
      return { saved: ev.type };
    }
    case "character": {
      if (!ev.pet_type) return ignored("no character");
      const petType = resolvePetId(ev.pet_type);
      must(await db.from("children").update({ pet_type: petType, pet_color: resolvePetColour(petType, ev.pet_color) }).eq("id", childId));
      return { saved: ev.type };
    }
    case "volume": {
      // the sound slider on the handheld: the app shows where it stands (the stamp of a grown-up's
      // own choice stays, so the handheld is not told its own level back as news)
      const level = Math.round(Number(ev.value));
      if (!(level >= 0 && level <= 100)) return ignored("no level");
      must(await db.from("children").update({ device_volume: level }).eq("id", childId));
      return { saved: ev.type };
    }
    default:
      return ignored(`unknown type ${ev.type}`);
  }
}

/* ------------------------------------------------------------------ the door */
Deno.serve(async (req) => {
  if (req.method === "OPTIONS") return new Response(null, { status: 204, headers: cors });
  try {
    const device = await deviceFor(req);
    if (!device) return reply(401, { error: "unknown handheld: connect it in the child's settings" });
    if (req.method === "GET") {
      // the number is read before the day is built, so a change made meanwhile shows next time
      const etag = `"${PLAN_REV}-${getPSTDateString()}-${device.child_id.slice(0, 8)}-${device.version}"`;
      // (W/: a gateway that compresses the answer may weaken the tag on the way out)
      if (req.headers.get("if-none-match")?.replace(/^W\//, "") === etag) return new Response(null, { status: 304, headers: { ETag: etag, ...cors } });
      return reply(200, await dayPlan(device.child_id), { ETag: etag });
    }
    if (req.method === "POST") {
      let ev: DeviceEvent;
      try { ev = await req.json(); } catch { return reply(200, ignored("not JSON")); }
      try {
        return reply(200, await save(device.child_id, ev));
      } catch (e) {
        // What the database will never take (bad data, a rule it breaks: error classes 22 and 23) is
        // answered 200 "ignored" too. A 500 had the handheld send it again for ever, oldest first,
        // with everything the child did afterwards held up behind it.
        const code = String((e as { code?: unknown })?.code ?? "");
        if (!/^(22|23)/.test(code)) throw e;
        console.error("mytoki-device: dropped an event it cannot save", ev.type, code, (e as { message?: string })?.message);
        return reply(200, ignored(`cannot be saved (${code})`));
      }
    }
    return reply(405, { error: "GET or POST" });
  } catch (e) {
    console.error("mytoki-device", e);
    return reply(500, { error: "try again" }); // the handheld retries
  }
});
