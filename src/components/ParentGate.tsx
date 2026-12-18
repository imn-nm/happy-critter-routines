import { useEffect, useState } from "react";
import { Outlet, useNavigate } from "react-router-dom";
import { Lock } from "lucide-react";
import { toast } from "sonner";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { useAuth } from "@/hooks/useAuth";
import { useHousehold } from "@/hooks/useHousehold";
import { supabase } from "@/integrations/supabase/client";
import { clearPinReset, isParentModeLocked, pinResetProven, requestPinReset, unlockParentMode } from "@/lib/parentLock";

/** The account can sign in with a password (not only through Google). */
const hasPassword = (user: { app_metadata?: { providers?: string[]; provider?: string }; identities?: { provider: string }[] | null } | null) =>
  !!user && (
    user.app_metadata?.providers?.includes("email")
    || user.app_metadata?.provider === "email"
    || !!user.identities?.some(i => i.provider === "email")
  );

const linkClass = "tap-target min-h-11 text-14 text-focus-muted hover:text-focus-text";

/**
 * Wraps every grown-up route. After a child's screen has been open on this
 * device, the parent PIN is needed to get back in, however the page is
 * reached ("Grown-ups", Back, a bookmark). No PIN set: nothing to check.
 *
 * "Forgot the PIN?" turns the PIN off once the signed-in grown-up shows it's
 * them: with their account password, or, for an account that has none (Google
 * sign-in), by signing in again. A new PIN is set in Settings.
 */
const ParentGate = () => {
  const navigate = useNavigate();
  const { user, signOut } = useAuth();
  const { household, isSuccess, isError, refetchHousehold, verifyParentPin, setParentPin } = useHousehold();
  const [locked, setLocked] = useState(isParentModeLocked);
  const [pin, setPin] = useState("");
  const [error, setError] = useState("");
  const [checking, setChecking] = useState(false);
  // After a few wrong guesses, pause before the next try: 10,000 four-digit
  // PINs are a lot of taps when each miss costs half a minute.
  const [misses, setMisses] = useState(0);
  const [pausedUntil, setPausedUntil] = useState(0);
  const [, setTick] = useState(0);
  const paused = pausedUntil > Date.now();
  useEffect(() => {
    if (!paused) return;
    const id = window.setInterval(() => setTick(t => t + 1), 1000);
    return () => window.clearInterval(id);
  }, [paused]);

  // "Forgot the PIN?"
  const [forgot, setForgot] = useState(false);
  const [password, setPassword] = useState("");
  // They asked, signed in again and came back: only "turn it off" is left.
  const [declined, setDeclined] = useState(false);
  const proven = !declined && pinResetProven(user);

  if (!locked) return <Outlet />;
  // Don't flash the dashboard while we find out whether there's a PIN
  // (including before sign-in has resolved, when the lookup hasn't started).
  if (!isSuccess && !isError) return null;
  // Couldn't find out: stay shut rather than wave a child through.
  const unknown = isError;
  if (!unknown && !household?.has_parent_pin) return <Outlet />;

  const submit = async (e: React.FormEvent) => {
    e.preventDefault();
    if (unknown) {
      refetchHousehold();
      return;
    }
    if (paused || checking) return;
    setChecking(true);
    try {
      if (await verifyParentPin(pin)) {
        unlockParentMode();
        setLocked(false);
        return;
      }
      const next = misses + 1;
      setMisses(next);
      setPin("");
      if (next % 5 === 0) {
        setPausedUntil(Date.now() + 30_000);
        setError("Too many tries. Wait 30 seconds.");
      } else {
        setError("That's not the PIN. Try again.");
      }
    } catch {
      setError("Couldn't check the PIN. Check the connection and try again.");
    } finally {
      setChecking(false);
    }
  };

  /** The PIN goes off (the same call Settings makes) and this device opens. */
  const turnPinOff = async () => {
    await setParentPin(null);
    clearPinReset();
    unlockParentMode();
    setLocked(false);
    toast.success("The PIN is off. Set a new one in Settings.");
  };

  const submitPassword = async (e: React.FormEvent) => {
    e.preventDefault();
    if (checking || !user?.email || !password) return;
    setChecking(true);
    setError("");
    try {
      const { error: signInError } = await supabase.auth.signInWithPassword({ email: user.email, password });
      if (signInError) {
        setPassword("");
        // Wrong password, or the sign-in service couldn't be reached.
        setError(/invalid/i.test(signInError.message)
          ? "That's not the password. Try again."
          : "Couldn't check the password. Check the connection and try again.");
        return;
      }
      await turnPinOff();
    } catch {
      // setParentPin shows its own message; say what to do next here.
      setError("Couldn't turn the PIN off. Try again.");
    } finally {
      setChecking(false);
    }
  };

  const signInAgain = async () => {
    if (!user) return;
    setChecking(true);
    requestPinReset(user.id, user.last_sign_in_at);
    // Signing out shows the sign-in page; coming back signed in leads here again.
    await signOut();
    navigate("/parent");
  };

  const confirmTurnOff = async () => {
    setChecking(true);
    setError("");
    try {
      await turnPinOff();
    } catch {
      setError("Couldn't turn the PIN off. Try again.");
    } finally {
      setChecking(false);
    }
  };

  const closeForgot = () => {
    setForgot(false);
    setPassword("");
    setError("");
  };

  const shell = (children: React.ReactNode) => (
    <div className="min-h-dvh flex items-center justify-center p-sp-6 bg-focus-bg">{children}</div>
  );
  const badge = (
    <span className="w-12 h-12 rounded-[16px] bg-focus-surface flex items-center justify-center">
      <Lock className="w-5 h-5 text-focus-muted" />
    </span>
  );
  const errorLine = <p className="min-h-5 text-12 text-focus-coral" role="alert">{error}</p>;

  // Back from signing in again.
  if (proven && !unknown) {
    return shell(
      <div className="w-full max-w-xs flex flex-col items-center gap-sp-4 text-center">
        {badge}
        <div>
          <h1 className="text-20 font-bold text-focus-text">Turn off the PIN?</h1>
          <p className="mt-1 text-14 text-focus-muted">
            You signed in again, so we know it's you. You can set a new PIN in Settings.
          </p>
        </div>
        {errorLine}
        <Button type="button" variant="primary" size="md" className="w-full" disabled={checking} onClick={confirmTurnOff}>
          Turn off the PIN
        </Button>
        <button type="button" className={linkClass} onClick={() => { clearPinReset(); setDeclined(true); setError(""); }}>
          Keep the PIN
        </button>
      </div>,
    );
  }

  if (forgot && !unknown) {
    const withPassword = hasPassword(user);
    return shell(
      <form onSubmit={withPassword ? submitPassword : (e) => { e.preventDefault(); signInAgain(); }} className="w-full max-w-xs flex flex-col items-center gap-sp-4 text-center">
        {badge}
        <div>
          <h1 className="text-20 font-bold text-focus-text">Forgot the PIN?</h1>
          <p className="mt-1 text-14 text-focus-muted break-words">
            {withPassword
              ? `Type the password for ${user?.email ?? "your account"}. That turns the PIN off, and you can set a new one in Settings.`
              : `This account has no password, so sign in again${user?.email ? ` as ${user.email}` : ""} to show it's you. Then you can turn the PIN off.`}
          </p>
        </div>
        {withPassword && (
          <Input
            type="password"
            autoComplete="current-password"
            aria-label="Account password"
            placeholder="Password"
            value={password}
            onChange={(e) => { setPassword(e.target.value); setError(""); }}
            autoFocus
          />
        )}
        {errorLine}
        <Button type="submit" variant="primary" size="md" className="w-full" disabled={checking || (withPassword && !password)}>
          {withPassword ? "Turn off the PIN" : "Sign in again"}
        </Button>
        <button type="button" className={linkClass} onClick={closeForgot}>
          Back to the PIN
        </button>
      </form>,
    );
  }

  return shell(
    <form onSubmit={submit} className="w-full max-w-xs flex flex-col items-center gap-sp-4 text-center">
      {badge}
      <div>
        <h1 className="text-20 font-bold text-focus-text">Grown-ups only</h1>
        <p className="mt-1 text-14 text-focus-muted">
          {unknown ? "Couldn't check the PIN. Check the connection and try again." : "Enter the parent PIN to continue."}
        </p>
      </div>
      {!unknown && <Input
        type="password"
        inputMode="numeric"
        autoComplete="off"
        aria-label="Parent PIN"
        value={pin}
        onChange={(e) => { setPin(e.target.value.replace(/\D/g, "")); setError(""); }}
        maxLength={6}
        autoFocus
        className="text-center text-24 font-mono tracking-[0.4em]"
      />}
      {errorLine}
      <Button type="submit" variant="primary" size="md" className="w-full" disabled={!unknown && (pin.length < 4 || paused || checking)}>
        {unknown ? "Try again" : "Unlock"}
      </Button>
      <div className="flex flex-col items-center">
        {!unknown && (
          <button type="button" className={linkClass} onClick={() => { setForgot(true); setError(""); }}>
            Forgot the PIN?
          </button>
        )}
        <button type="button" onClick={() => navigate("/kids")} className={linkClass}>
          Back to the kids' screen
        </button>
      </div>
    </form>,
  );
};

export default ParentGate;
