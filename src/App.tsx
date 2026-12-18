import React from "react";
import { TooltipProvider } from "@/components/ui/tooltip";
import { QueryClient, QueryClientProvider } from "@tanstack/react-query";
import { BrowserRouter, Routes, Route, Navigate, useLocation } from "react-router-dom";
import AuthProvider from "@/components/AuthProvider";
import ParentGate from "@/components/ParentGate";
import ImportantTaskNotifier from "@/components/ImportantTaskNotifier";
import RewardRequestNotifier from "@/components/RewardRequestNotifier";
import MissedImportantNotifier from "@/components/MissedImportantNotifier";
import RealtimeQuerySync from "@/components/RealtimeQuerySync";
import Dashboard from "./pages/Dashboard";
import ChildSetup from "./pages/ChildSetup";
import ParentSettings from "./pages/ParentSettings";
import ChildInterface from "./pages/ChildInterface";
import ChildCircle from "./pages/ChildCircle";
import ChildDashboard from "./pages/ChildDashboard";
import NotFound from "./pages/NotFound";
import ChildNameGate from "./pages/ChildNameGate";
import ChildrenTogether from "./pages/ChildrenTogether";
import ChecklistPreview from "./pages/ChecklistPreview";
import ChorePreview from "./pages/ChorePreview";
import ChildOverduePreview from "./pages/ChildOverduePreview";
import ChildOverdueSubtasksPreview from "./pages/ChildOverdueSubtasksPreview";
import ChildOverdueSubtasksCompactPreview from "./pages/ChildOverdueSubtasksCompactPreview";
import CrittersPreview from "./pages/CrittersPreview";
import SpritePetPreview from "./pages/SpritePetPreview";
import PlaytimePreview from "./pages/PlaytimePreview";
import CritterEditor from "./pages/CritterEditor";
import Reports from "./pages/Reports";
import Login from "./pages/Login";
import AcceptInvite from "./pages/AcceptInvite";
import { Toaster as Sonner } from "@/components/ui/sonner";
import AppErrorBoundary from "@/components/AppErrorBoundary";
import TimeReservePreview from "./pages/TimeReservePreview";
import FreshChildUiPreview from "./pages/FreshChildUiPreview";
import PetMotionPreview from "./pages/PetMotionPreview";
import { MotionConfig } from "motion/react";
import { useHousehold } from "@/hooks/useHousehold";
import { isParentModeLocked, pinResetPending } from "@/lib/parentLock";

// Design/preview tool pages only exist in local dev builds. They are never
// linked from the app and must not ship to the deployed site.
const DEV_TOOLS = import.meta.env.DEV;

const queryClient = new QueryClient();

// Grown-up alerts ("…hasn't finished Homework", "…wants a reward!"). The
// child's screen runs inside the same signed-in app, so these stay off it.
const ParentNotifiers = () => {
  const { pathname } = useLocation();
  if (pathname.startsWith("/child/") || pathname === "/kids") return null;
  return (
    <>
      <ImportantTaskNotifier />
      <RewardRequestNotifier />
      <MissedImportantNotifier />
    </>
  );
};

/**
 * Where a signed-in grown-up lands. Normally the dashboard. On a shared device
 * that is locked for the children (a child's screen has been open here and the
 * family has a parent PIN), it stays the "who's using this?" picker, so a child
 * who opens the app is not met by the PIN screen.
 */
const Home = () => {
  const { household, isSuccess, isError } = useHousehold();
  // Not locked, or back from signing in again after "Forgot the PIN?" (the gate takes it from there).
  if (!isParentModeLocked() || pinResetPending()) return <Navigate to="/parent" replace />;
  // Find out whether there is a PIN before choosing (nothing flashes meanwhile).
  if (!isSuccess && !isError) return null;
  // Couldn't find out: treat it as locked, like ParentGate does.
  if (isError || household?.has_parent_pin) return <ChildNameGate />;
  return <Navigate to="/parent" replace />;
};

const ProtectedRoutes = () => (
  <Routes>
    <Route path="/" element={<Home />} />
    {/* The picker itself, always reachable ("Kids' screen" on the dashboard). */}
    <Route path="/kids" element={<ChildNameGate />} />
    <Route path="/dashboard" element={<Navigate to="/parent" replace />} />
    {/* Up to three children side by side on an iPad or computer. */}
    <Route path="/child/together" element={<ChildrenTogether />} />
    {/* The child's screen is the MyToki Circle: the handheld's round screen, run by its
        firmware on the child's real day. The older list view is a tap away. */}
    <Route path="/child/:childId" element={<ChildCircle />} />
    <Route path="/child/:childId/circle" element={<Navigate to=".." replace relative="path" />} />
    <Route path="/child/:childId/list" element={<ChildInterface />} />
    {/* Grown-up side: behind the parent PIN once a child's screen has been
        open on this device. */}
    <Route element={<ParentGate />}>
      <Route path="/parent" element={<Dashboard />} />
      <Route path="/setup" element={<ChildSetup />} />
      <Route path="/settings" element={<ParentSettings />} />
      <Route path="/child-dashboard/:childId" element={<ChildDashboard />} />
      <Route path="/reports/:childId" element={<Reports />} />
    </Route>
    {DEV_TOOLS && (
      <>
        <Route path="/preview/checklist" element={<ChecklistPreview />} />
        <Route path="/preview/chore" element={<ChorePreview />} />
        <Route path="/preview/overdue" element={<ChildOverduePreview />} />
        <Route path="/preview/overdue-subtasks" element={<ChildOverdueSubtasksPreview />} />
        <Route path="/preview/overdue-subtasks-compact" element={<ChildOverdueSubtasksCompactPreview />} />
      </>
    )}
    <Route path="*" element={<NotFound />} />
  </Routes>
);

const App = () => (
  // Motion for React: every animation in the app follows the device's
  // reduce-motion setting.
  <MotionConfig reducedMotion="user">
  <QueryClientProvider client={queryClient}>
    <TooltipProvider>
      {/* The one toast system. hooks/use-toast.ts is a thin shim over it. */}
      <Sonner />
      <BrowserRouter>
        <AppErrorBoundary>
        <Routes>
          {/* Public routes — outside AuthProvider so unauth'd users can reach them. */}
          <Route path="/login" element={<Login />} />
          <Route path="/accept-invite" element={<AcceptInvite />} />
          {DEV_TOOLS && (
            <>
              <Route path="/preview/critters" element={<CrittersPreview />} />
              <Route path="/preview/time-reserve" element={<TimeReservePreview />} />
              <Route path="/preview/sprite-pet" element={<SpritePetPreview />} />
              <Route path="/preview/playtime" element={<AuthProvider><PlaytimePreview /></AuthProvider>} />
              <Route path="/preview/critter-editor" element={<CritterEditor />} />
              <Route path="/preview/fresh-child-ui" element={<FreshChildUiPreview />} />
              <Route path="/preview/pet-motion" element={<PetMotionPreview />} />
            </>
          )}
          <Route
            path="*"
            element={
              <AuthProvider>
                <RealtimeQuerySync />
                <ParentNotifiers />
                <ProtectedRoutes />
              </AuthProvider>
            }
          />
        </Routes>
        </AppErrorBoundary>
      </BrowserRouter>
    </TooltipProvider>
  </QueryClientProvider>
  </MotionConfig>
);

export default App;
