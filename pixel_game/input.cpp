// Buttons: what each press and release does while you're playing (on a text screen, a press
// goes to that screen instead: see pressOnScreen in screens.cpp), and everything about a
// player that runs on a timer while a button is held.
#include "world.h"

namespace game {
    const int DIR_BUTTON[4] = { UP, RIGHT, DOWN, LEFT };   // the button for each of DIRS

    static int buttonDir(int button)
    {
        for (int d = 0; d < 4; d++) if(DIR_BUTTON[d] == button) return d;
        return -1;
    }

    // Was direction d pressed more recently than direction e?
    static bool newerPress(const Player& p, int d, int e) { return since(p.in.pressedAt[DIR_BUTTON[d]]) < since(p.in.pressedAt[DIR_BUTTON[e]]); }

    // The direction button being held, or -1. If several are held, the newest one.
    static int heldDirection(const Player& p)
    {
        int best = -1;
        for (int d = 0; d < 4; d++) if(p.in.held[DIR_BUTTON[d]] && (best < 0 || newerPress(p, d, best))) best = d;
        return best;
    }

    // RUN: stops running, and the direction being held no longer counts. Pressing one
    // again (after letting go) starts over.
    void stopRunning(Player& p) { p.in.heldDir = -1; }

    // RUN (a ghost always has it): keep holding that way to run. It's noted before the step: if
    // the step pauses you on a text screen, that stops it; into another room, the wait starts
    // over (see placePlayer).
    static void startRunning(Player& p, int dir)
    {
        p.in.heldDir = dir;
        p.in.nextRunStep = millis() + RUN_HOLD_MS;
    }

    // B has been held long enough for the shield: at once with AEGIS, otherwise HOLD_MS.
    // That's when the shield rises (see updatePlayer), and it's what LIGHTNING needs,
    // whatever's happened to the shield since (pushed down, say, or broken).
    static bool shieldCharged(const Player& p) { return p.shieldHold && (p.upgrades.aegis || since(p.in.pressedAt[BTN_B]) >= HOLD_MS); }

    // Points your lightning shots in a new direction. Returns false if none are out.
    static bool steerShots(const Player& p, int dir)
    {
        bool any = false;
        for (Shot& s : shots) if(s.active && s.kind == SHOT_LIGHTNING && s.byPlayer == p.id) {
            s.dx = DIRS[dir][0];
            s.dy = DIRS[dir][1];
            any = true;
        }
        return any;
    }

    // One of your shots, from your square the way you're facing, if your power-ups give it to you
    static bool fireIf(Player& p, bool fires, int kind) { return fires && fireShot(p.cell, p.x, p.y, p.faceX, p.faceY, kind, -1, p.id); }

    // Letting go of B lowers your shield and fires one volley: every shot your power-ups
    // give you, all together. BLAST gives a shot; LIGHTNING gives a shot if B was held long
    // enough for the shield (with AEGIS, always). They fly side by side at the same speed, so
    // a LIGHTNING you don't steer looks like one shot doing both their damage. Steer it away,
    // and the BLAST keeps going straight.
    static void releaseB(Player& p)
    {
        bool lightning = p.upgrades.lightning && shieldCharged(p);
        p.shieldHold = p.shielded = false;
        bool fired = fireIf(p, p.upgrades.blast, SHOT_BLAST);
        fired = fireIf(p, lightning, SHOT_LIGHTNING) || fired;
        if(!fired) return;
        play(p, SND_SHOOT);
        alertGuards(p.cell);
    }

    // Holding A: you swing that way instead of moving. With B held too, the shield goes to that
    // side once the sword's done with it (see updateWaitingShield).
    static void swingThatWay(Player& p, int dir)
    {
        face(p, dir);
        startSwing(p);
        if(!p.shielded) return;
        p.shieldShown = false;
        p.shieldWaiting = true;
    }

    // Holding B: you turn instead of moving, and the shield goes to the square you're facing
    static void turnThatWay(Player& p, int dir)
    {
        face(p, dir);
        if(p.shielded) pointShield(p);
    }

    static void walkThatWay(Player& p, int dir)
    {
        if((p.upgrades.run || p.ghost) && p.in.heldDir != dir) startRunning(p, dir);
        step(p, dir);
    }

    // A direction. LIGHTNING: it steers your lightning shots, if any are out, instead. aSwings:
    // holding A turns it into a swing that way. (LUNGE presses the held direction for you as A
    // goes down, and that one is a real step.) A ghost always just moves.
    static void pressDirection(Player& p, int dir, bool aSwings = true)
    {
        if(p.upgrades.lightning && steerShots(p, dir)) return;
        if(!p.ghost && aSwings && p.in.held[BTN_A]) swingThatWay(p, dir);
        else if(!p.ghost && p.shieldHold) turnThatWay(p, dir);
        else walkThatWay(p, dir);
    }

    // Your ghost is out: A or B jumps you to it, and you swing
    static void jumpAndSwing(Player& p)
    {
        endGhost(p, true);
        if(canBeHit(p)) startSwing(p);
    }

    // LUNGE: holding a direction presses it again first. (That step might have picked up a
    // '9' or killed you, so only then the swing.)
    static void pressA(Player& p)
    {
        int dir = heldDirection(p);
        if(p.upgrades.lunge && dir >= 0) pressDirection(p, dir, false);
        if(canBeHit(p)) startSwing(p);
    }

    // B starts raising your shield (with AEGIS, it's up at once)
    static void pressB(Player& p)
    {
        p.shieldHold = true;
        if(shieldCharged(p)) raiseShield(p);
        else if(!p.upgrades.blast) play(p, SND_CHARGE);
    }

    // A or B: a new hold (see ghostReady for C's ghost)
    static void pressAction(Player& p, int button)
    {
        p.in.ghostHold = false;
        if(p.ghost) jumpAndSwing(p);
        else if(button == BTN_A) pressA(p);
        else pressB(p);
    }

    static void onPress(Player& p, int button)
    {
        int dir = buttonDir(button);
        if(p.screen.mode != SCR_PLAY) pressOnScreen(p, button);
        else if(dir >= 0) pressDirection(p, dir);
        else pressAction(p, button);
    }

    // C: this hold made a ghost. No volley, and the shield stays up while the ghost is out.
    static void releaseGhostHold(Player& p)
    {
        p.shieldHold = false;
        if(!p.ghost) p.shielded = false;
    }

    // Letting go of B fires (see releaseB). Letting go of the direction you're running stops it.
    static void releaseInPlay(Player& p, int button)
    {
        if(button == BTN_B && p.shieldHold && p.in.ghostHold) releaseGhostHold(p);
        else if(button == BTN_B && p.shieldHold) releaseB(p);
        else if(p.in.heldDir >= 0 && buttonDir(button) == p.in.heldDir) stopRunning(p);
    }

    static void onRelease(Player& p, int button)
    {
        if(p.in.swallowRelease[button]) p.in.swallowRelease[button] = false;
        else if(p.screen.mode == SCR_PLAY) releaseInPlay(p, button);
    }

    void buttonEvent(Player& p, int button, bool down)
    {
        if(p.in.held[button] == down) return;
        p.in.held[button] = down;
        if(down) p.in.pressedAt[button] = millis();
        if(down) onPress(p, button);
        else onRelease(p, button);
    }

    // =====================================================================
    // Holding buttons down
    // =====================================================================
    
    // Has the swing finished with the square in front of you (the middle of its sweep)?
    static bool swingPassedFront(const Player& p) { return !p.swing.active || p.swing.square() > (p.swing.length - 1) / 2; }

    // A shield waiting for the sword (see swingThatWay): out the moment the sword's past it
    static void updateWaitingShield(Player& p)
    {
        if(p.shielded)
        {
            if(!swingPassedFront(p)) return;
            pointShield(p);
        }
        p.shieldWaiting = false;
    }

    static unsigned long bothHeldFor(const Player& p)
    {
        unsigned long a = since(p.in.pressedAt[BTN_A]), b = since(p.in.pressedAt[BTN_B]);
        return a < b ? a : b;
    }

    // C: holding A and B together makes a ghost, once both have been held HOLD_MS and the
    // shield has been up a sword-swing tick (with AEGIS it rose at once). One ghost per hold.
    static bool ghostReady(const Player& p)
    {
        return p.upgrades.ghost && !p.ghost && !p.in.ghostHold && p.in.held[BTN_A] && p.shieldHold && p.shielded
            && bothHeldFor(p) >= HOLD_MS && since(p.shieldUpAt) >= MELEE_FLASH_MS;
    }

    static void sendGhost(Player& p)
    {
        p.in.ghostHold = true;
        startGhost(p);
    }

    // RUN: after holding a direction for RUN_HOLD_MS, a step that way every RUN_STEP_MS until you
    // let go. (Set before the step: into a new room, placePlayer makes the wait longer.)
    static void updateRunning(Player& p)
    {
        p.in.nextRunStep = millis() + RUN_STEP_MS;
        step(p, p.in.heldDir);
    }

    // Holding B long enough raises the shield until you let go (or it breaks)
    static void updateInPlay(Player& p)
    {
        if(p.shieldWaiting) updateWaitingShield(p);
        if(shieldCharged(p) && !p.shielded) raiseShield(p);
        if(ghostReady(p)) sendGhost(p);
        if(canBeHit(p))
        {
            if(p.in.heldDir >= 0 && due(p.in.nextRunStep)) updateRunning(p);
            updateSwing(p);
        }
    }

    // Everything about a player that runs on a timer
    void updatePlayer(Player& p)
    {
        if(p.screen.mode != SCR_PLAY) updateScreen(&p, p.screen);
        else if(inWorld(p)) updateInPlay(p);
    }

}  // namespace game
