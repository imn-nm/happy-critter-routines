/**
 * Kid mode for a shared device. Opening a child's screen locks the grown-up
 * side on this device; the parent PIN unlocks it. Kept in localStorage so a
 * reload, the browser's Back button or a typed URL can't skip the PIN.
 * Only enforced when the household has a PIN set.
 */
const KEY = "petpals:parent-locked";

export const lockParentMode = () => {
  try {
    window.localStorage.setItem(KEY, "1");
  } catch {
    /* storage unavailable: nothing to remember */
  }
};

export const unlockParentMode = () => {
  try {
    window.localStorage.removeItem(KEY);
  } catch {
    /* ignore */
  }
};

export const isParentModeLocked = () => {
  try {
    return window.localStorage.getItem(KEY) === "1";
  } catch {
    return false;
  }
};

/**
 * "Forgot the PIN?" for an account with no password (Google sign-in): the
 * grown-up signs in again to show it's them. Before they sign out we remember
 * who asked and when they last signed in; a later, newer sign-in by the same
 * person is the proof. Kept in localStorage so it survives the trip to Google
 * and back, and only for a short while.
 */
const RESET_KEY = "mytoki:pin-reset";
const RESET_MAX_AGE_MS = 15 * 60 * 1000;

export const requestPinReset = (userId: string, lastSignInAt: string | null | undefined) => {
  try {
    window.localStorage.setItem(RESET_KEY, JSON.stringify({ userId, lastSignInAt: lastSignInAt ?? null, askedAt: Date.now() }));
  } catch {
    /* storage unavailable: signing in again just leads back to the PIN */
  }
};

export const clearPinReset = () => {
  try {
    window.localStorage.removeItem(RESET_KEY);
  } catch {
    /* ignore */
  }
};

/** A reset was asked for on this device a short while ago (by anyone). */
export const pinResetPending = () => {
  try {
    const raw = window.localStorage.getItem(RESET_KEY);
    if (!raw) return false;
    const asked = JSON.parse(raw) as { askedAt?: number };
    return typeof asked.askedAt === "number" && Date.now() - asked.askedAt < RESET_MAX_AGE_MS;
  } catch {
    return false;
  }
};

/** This person asked for a reset and has signed in again since. */
export const pinResetProven = (user: { id: string; last_sign_in_at?: string | null } | null | undefined) => {
  if (!user || !pinResetPending()) return false;
  try {
    const asked = JSON.parse(window.localStorage.getItem(RESET_KEY) ?? "{}") as { userId?: string; lastSignInAt?: string | null };
    return asked.userId === user.id && !!user.last_sign_in_at && user.last_sign_in_at !== asked.lastSignInAt;
  } catch {
    return false;
  }
};
