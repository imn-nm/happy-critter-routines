import { useState, type ReactNode } from "react";
import PetAvatar from "@/components/PetAvatar";
import { ArrowRight, Check, Clock3, House, Music2, Puzzle, Star, Sun, ToyBrick, Utensils, BookOpen, Palette } from "lucide-react";
import "./FreshChildUiPreview.css";

type Scene = "steps" | "done" | "free" | "task" | "nearly" | "star";

const scenes: { id: Scene; label: string; hint: string }[] = [
  { id: "steps", label: "Get Dressed · Steps", hint: "Morning" },
  { id: "done", label: "Get Dressed · All done!", hint: "Morning" },
  { id: "free", label: "Free time · Spin", hint: "25 min left" },
  { id: "task", label: "Homework", hint: "10 min or more" },
  { id: "nearly", label: "Homework", hint: "Under 10 min" },
  { id: "star", label: "You got a star!", hint: "Rewards" },
];

const FreshChildUiPreview = () => {
  const [scene, setScene] = useState<Scene>("steps");

  return (
    <main className="fresh-preview">
      <header className="fresh-intro">
        <div className="fresh-brand"><span className="fresh-brand-mark"><Sun size={19} /></span><span>MyToki Circle</span></div>
        <div className="fresh-heading-row">
          <div><p className="fresh-kicker">Background exploration</p><h1>The day, in six moments</h1></div>
          <p className="fresh-intro-copy">The original screen typography and layout stay in place. Select a screen to compare the new background artwork.</p>
        </div>
      </header>

      <div className="fresh-workbench">
        <section className="fresh-device-column" aria-label="Child screen preview">
          <div className="fresh-device">
            <div className={`fresh-screen fresh-screen--${scene}`}>
              <div className="fresh-background-art" aria-hidden="true">
                <span className="fresh-art-glow" />
                <span className="fresh-art-orbit fresh-art-orbit--one" />
                <span className="fresh-art-orbit fresh-art-orbit--two" />
                <span className="fresh-art-landscape fresh-art-landscape--far" />
                <span className="fresh-art-landscape fresh-art-landscape--near" />
                <span className="fresh-art-flower fresh-art-flower--one">✳</span>
                <span className="fresh-art-flower fresh-art-flower--two">✳</span>
                <span className="fresh-art-star fresh-art-star--one">✦</span>
                <span className="fresh-art-star fresh-art-star--two">✦</span>
              </div>

              {(scene === "steps" || scene === "done" || scene === "free" || scene === "task" || scene === "nearly") && <div className={`fresh-rim-timer fresh-rim-timer--${scene}`} aria-hidden="true" />}

              {(scene === "steps" || scene === "done" || scene === "free" || scene === "task" || scene === "nearly") && (
                <div className="fresh-header-block">
                  <span className="fresh-source-clock">{scene === "steps" ? "7:16am" : scene === "done" ? "7:22am" : scene === "free" ? "5:35pm" : scene === "task" ? "3:48pm" : "3:56pm"}</span>
                  <h2 className="fresh-source-title">{scene === "steps" || scene === "done" ? "Get Dressed" : scene === "free" ? "" : "Homework"}</h2>
                  <span className={`fresh-source-pill ${scene === "done" || scene === "nearly" ? "fresh-source-pill--hurry" : ""}`}>
                    <Clock3 size={15} /> {scene === "steps" || scene === "task" ? "12 min left" : scene === "done" ? "8 min left" : scene === "free" ? "25 min left" : "4 min left"}
                  </span>
                </div>
              )}

              {scene === "steps" && <>
                <div className="fresh-task-steps">
                  <div className="fresh-step-row fresh-step-row--edge">pajamas <span className="fresh-step-circle" /></div>
                  <div className="fresh-step-row fresh-step-row--focus"><span className="fresh-step-number">2.</span><span>Put on your<br />pants</span><span className="fresh-step-circle" /></div>
                  <div className="fresh-step-row fresh-step-row--edge fresh-step-row--lower"><span className="fresh-step-number">3.</span><span>Put on your<br />shirt</span><span className="fresh-step-circle" /></div>
                </div>
                <Hill next="Breakfast" time="7:30" icon={<Utensils size={17} />} />
              </>}

              {scene === "done" && <>
                <div className="fresh-rabbit-stage"><PetAvatar petType="rabbit" happiness={92} emotion="excited" size="xl" /></div>
                <button className="fresh-done-cue"><Check size={15} /> All done! <span className="fresh-step-circle" /></button>
                <Hill next="Breakfast" time="7:30" icon={<Utensils size={17} />} />
              </>}

              {scene === "free" && <>
                <div className="fresh-spin-wheel">
                  <div className="fresh-wheel-slice fresh-wheel-slice--draw"><Palette size={14} /><span>Draw</span></div>
                  <div className="fresh-wheel-slice fresh-wheel-slice--lego"><ToyBrick size={14} /><span>Lego</span></div>
                  <div className="fresh-wheel-slice fresh-wheel-slice--read"><BookOpen size={14} /><span>Read</span></div>
                  <div className="fresh-wheel-slice fresh-wheel-slice--outside"><Sun size={14} /><span>Outside</span></div>
                  <div className="fresh-wheel-slice fresh-wheel-slice--puzzle"><Puzzle size={14} /><span>Puzzle</span></div>
                  <div className="fresh-wheel-slice fresh-wheel-slice--dance"><Music2 size={14} /><span>Dance</span></div>
                  <span className="fresh-wheel-pointer" />
                  <button className="fresh-wheel-center">Spin</button>
                </div>
                <SideNav />
                <Hill next="Dinner" time="6:00" icon={<Utensils size={16} />} button="Games" />
              </>}

              {scene === "task" && <>
                <SideNav />
                <Hill next="Soccer Practice" time="4:15" icon={<span className="fresh-ball">◉</span>} />
              </>}

              {scene === "nearly" && <>
                <div className="fresh-rabbit-stage"><PetAvatar petType="rabbit" happiness={88} emotion="happy" size="xl" /></div>
                <Hill next="Soccer Practice" time="4:15" icon={<span className="fresh-ball">◉</span>} />
              </>}

              {scene === "star" && <>
                <div className="fresh-header-block fresh-header-block--reward">
                  <span className="fresh-source-clock">3:48pm</span>
                  <h2 className="fresh-source-title">You got a star!</h2>
                  <span className="fresh-source-reward"><Star size={15} fill="currentColor" /> 27 to spend</span>
                </div>
                <div className="fresh-parent-note"><Star size={14} fill="currentColor" /><span>For tidying up<br />without asking</span></div>
              </>}
            </div>
          </div>
          <div className="fresh-device-caption"><span className="fresh-status-dot" /> The foreground keeps its original scale and placement</div>
        </section>

        <aside className="fresh-controls">
          <p className="fresh-control-label">SOURCE SCREENS</p>
          <h2>Choose a moment.</h2>
          <div className="fresh-scene-list" role="tablist" aria-label="Choose a child screen">
            {scenes.map((item, index) => <button key={item.id} role="tab" aria-selected={scene === item.id} className={`fresh-scene-choice ${scene === item.id ? "is-active" : ""}`} onClick={() => setScene(item.id)}>
              <span className="fresh-scene-number">{String(index + 1).padStart(2, "0")}</span><span className="fresh-scene-labels"><b>{item.label}</b><small>{item.hint}</small></span><ArrowRight size={17} className="fresh-choice-arrow" />
            </button>)}
          </div>
          <div className="fresh-principle"><span className="fresh-principle-spark">✳</span><p><b>Same Biscuit, same flow.</b><br />Only the illustrated screen backgrounds are being explored.</p></div>
        </aside>
      </div>
      <footer className="fresh-footer"><span>MYTOKI · CHILD EXPERIENCE</span><span>Calm routines, a little room to play.</span></footer>
    </main>
  );
};

const Hill = ({ next, time, icon, button }: { next: string; time: string; icon: ReactNode; button?: string }) => (
  <div className={`fresh-hill-ui ${button ? "fresh-hill-ui--button" : ""}`}>
    <div className="fresh-next-line"><span>Next {time}</span></div>
    <div className="fresh-next-task">{icon}<span>{next}</span></div>
    {button && <button className="fresh-games-button">{button}</button>}
  </div>
);

const SideNav = () => (
  <div className="fresh-side-nav" aria-label="Side navigation">
    <button aria-label="Stars"><Star size={18} /></button>
    <button aria-label="My day"><House size={18} /></button>
  </div>
);

export default FreshChildUiPreview;
