import { forwardRef } from "react";
import type { LucideIcon, LucideProps } from "lucide-react";
import { ICONLY_PATHS, ICONLY_VIEWBOX, type IconlyName } from "./iconlyPaths";

// Line weight on a 24px icon, the same unit lucide's `strokeWidth` uses.
const DEFAULT_STROKE = 1.5;

/**
 * An icon from the MyToki set (Figma: "Icons · Iconly Pro") as a component
 * that is a drop-in for a lucide icon: 24px unless `size` or `className`
 * sizes it, coloured by `text-*` through currentColor, and `strokeWidth` is
 * in 24px units.
 */
export function iconly(name: IconlyName): LucideIcon {
  const Icon = forwardRef<SVGSVGElement, LucideProps>(
    ({ size = 24, strokeWidth = DEFAULT_STROKE, color = "currentColor", absoluteStrokeWidth: _a, ...props }, ref) => (
      <svg
        ref={ref}
        xmlns="http://www.w3.org/2000/svg"
        viewBox={ICONLY_VIEWBOX}
        width={size}
        height={size}
        fill="none"
        stroke={color}
        strokeWidth={Number(strokeWidth) * 5}
        strokeLinecap="round"
        strokeLinejoin="round"
        aria-hidden="true"
        focusable="false"
        {...props}
      >
        {ICONLY_PATHS[name].map((d, i) =>
          d.startsWith("S") ? (
            <path key={i} d={d.slice(1)} fill={color} stroke="none" />
          ) : d.startsWith("F") ? (
            <path key={i} d={d.slice(1)} fill={color} />
          ) : (
            <path key={i} d={d} />
          ),
        )}
      </svg>
    ),
  );
  Icon.displayName = `Iconly(${name})`;
  return Icon as LucideIcon;
}

// Interface icons, named after the lucide icons they replace so a file can
// switch by changing only its import.
export const Check = iconly("check");
export const ChevronRight = iconly("chevron-right");
export const ChevronLeft = iconly("chevron-left");
export const ChevronDown = iconly("chevron-down");
export const ChevronUp = iconly("chevron-up");
export const Plus = iconly("plus");
export const X = iconly("close");
export const Gift = iconly("gift");
export const Clock = iconly("clock");
export const Calendar = iconly("calendar");
export const CalendarDays = iconly("calendar");
export const PartyPopper = iconly("party");
export const Sun = iconly("sun");
export const Moon = iconly("moon");
export const Sunrise = iconly("sunrise");
export const Sparkles = iconly("sparkles");
export const RefreshCw = iconly("refresh");
export const Play = iconly("play");
export const ListChecks = iconly("clipboard");
export const List = iconly("list");
export const Settings = iconly("settings");
export const Eye = iconly("eye");
export const AlertTriangle = iconly("warning");
export const Lock = iconly("lock");
export const Hourglass = iconly("hourglass");
export const Timer = iconly("stopwatch");
export const Bell = iconly("bell");
export const BellRing = iconly("bell-ring");
export const AlarmClock = iconly("alarm");
export const Puzzle = iconly("puzzle");
export const Volume2 = iconly("volume");
export const ShoppingCart = iconly("cart");
export const Gamepad2 = iconly("gamepad");
export const BookOpen = iconly("book");
export const Users = iconly("users");
export const Trash2 = iconly("trash");
export const Backpack = iconly("backpack");
export const Trophy = iconly("cup");
// Redrawn from Lucide onto the set's artboard (see ICONLY_FROM_LUCIDE).
export const Utensils = iconly("utensils");
export const Star = iconly("star");
export const ArrowRight = iconly("arrow-right");
export const ArrowLeft = iconly("arrow-left");
export const ArrowUp = iconly("arrow-up");
export const Undo2 = iconly("undo");
export const RotateCcw = iconly("rotate-ccw");
export const CheckCircle = iconly("check-circle");
export const CheckCircle2 = iconly("check-circle");
export const XCircle = iconly("close-circle");
export const AlertCircle = iconly("alert-circle");
export const PlayCircle = iconly("play-circle");
export const Circle = iconly("circle");
export const CircleDot = iconly("circle-dot");
export const CircleSlash = iconly("circle-slash");
export const Copy = iconly("copy");
export const Shuffle = iconly("shuffle");
export const GripVertical = iconly("grip");
export const MoreHorizontal = iconly("more");
export const Minus = iconly("minus");
export const LogOut = iconly("log-out");
export const Loader2 = iconly("loader");
export const Coins = iconly("coins");
export const Mail = iconly("mail");
export const User = iconly("user");
export const Bookmark = iconly("bookmark");
export const Award = iconly("award");
export const Target = iconly("target");
export const TrendingUp = iconly("trending-up");
export const Layers = iconly("layers");
export const History = iconly("history");
export const Ruler = iconly("ruler");
export const StickyNote = iconly("sticky-note");
export const Sofa = iconly("sofa");
export const Smile = iconly("smile");
export const Coffee = iconly("coffee");
export const Pointer = iconly("pointer");
export const CloudOff = iconly("cloud-off");
export const Unplug = iconly("unplug");
export const AlarmClockOff = iconly("alarm-off");
export const CalendarClock = iconly("calendar-clock");
export const CalendarCog = iconly("calendar-cog");
export const ListOrdered = iconly("list-ordered");
export const ArrowDown = iconly("arrow-down");
export const BarChart3 = iconly("bar-chart");
export const Dot = iconly("dot");
export const Edit = iconly("edit");
export const Image = iconly("image");
export const MoveHorizontal = iconly("move-horizontal");
export const PanelLeft = iconly("panel-left");
export const Heart = iconly("heart");
export const Search = iconly("search");
export const WifiOff = iconly("wifi-off");
