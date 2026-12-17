// Text screens (the title, power-up names, the health counter, pictures), the letters they
// use, and sound: every player has their own virtual buzzer.
#include "world.h"
#include "font.h"

namespace game {

// =====================================================================
// Letters (from font.h)
// =====================================================================
const Glyph* findGlyph(char c)
{
    for (const Glyph& g : FONT) if(g.c == c) return &g;
    return nullptr;
}

int glyphWidth(const Glyph& g) { return strlen(g.rows[0]); }

// One column of a letter, as bits: bit 0 is the top row
uint8_t glyphColumn(const Glyph& g, int col)
{
    uint8_t bits = 0;
    for (int row = 0; row < 5; row++) if(g.rows[row][col] == '#') bits |= 1 << row;
    return bits;
}

// =====================================================================
// Text screens
// =====================================================================
// Text longer than TEXT_COLUMNS is cut short
static void addColumn(Screen& s, uint8_t bits) { if(s.width < TEXT_COLUMNS - 1) s.cols[s.width++] = bits; }

static void addBlanks(Screen& s, int n) { for (int k = 0; k < n; k++) addColumn(s, 0); }

// A letter, and the blank column after it. (One the font doesn't have is left out.)
static void addLetter(Screen& s, char c)
{
    const Glyph* g = findGlyph(c);
    if(!g) return;
    for (int col = 0; col < glyphWidth(*g); col++) addColumn(s, glyphColumn(*g, col));
    addBlanks(s, 1);
}

// A space is two blank columns (plus the one after the letter before it)
void setText(Screen& s, const char* text, bool thenHealth)
{
    s.width = 0;
    for (const char* c = text; *c; c++) if(*c == ' ') addBlanks(s, 2); else addLetter(s, *c);
    s.mode = SCR_TEXT;
    s.scroll = 0;
    s.thenHealth = thenHealth;
    s.lastStep = millis();
}

// Buttons held when a screen appears don't count when they're let go
void pauseInput(Player& p)
{
    for (int b = 0; b < NUM_BUTTONS; b++) if(p.in.held[b]) p.in.swallowRelease[b] = true;
    p.shieldHold = p.shielded = false;
    stopRunning(p);
}

// Pauses this player (only them) on a scrolling text screen until they press a button.
// thenHealth: that press shows their health counting up, and the next press returns.
void showText(Player& p, const char* text, bool thenHealth)
{
    setText(p.screen, text, thenHealth);
    pauseInput(p);
}

// The title screen, or (dead) the death screen: the title, or the scoreboard if others play on
void showTitle(Player& p, bool dead)
{
    const char* text;
    switch(p.id)
    {
        case 0: text = "GAMBESON"; break;
        case 1: text = "MANGLEVOID"; break;
        case 2: text = "SUNROT"; break;
        case 3: text = "CEREN"; break;
        case 4: text = "DAMSEL"; break;
        case 5: text = "CRANE"; break;
    }
    showText(p, text, false);
    if(dead) p.screen.mode = SCR_DEAD;
}

// Pauses this player on a still picture until they press a button
void showPicture(Player& p, const char* const* picture)
{
    p.screen.mode = SCR_PICTURE;
    p.screen.picture = picture;
    pauseInput(p);
}

// IMMACULACY: on to the health counter
static void startHealthCount(Player& p)
{
    p.screen.mode = SCR_HEALTH;
    p.screen.shownHp = p.hp;
    p.screen.lastStep = millis();
}

static bool healthCounting(const Player& p) { return p.screen.mode == SCR_HEALTH && p.screen.shownHp < p.maxHp; }

// Back to the game (from the title or death screen, into the world). Leaving the title screen
// while everyone decides about a gate, you're asked too.
static void leaveScreen(Player& p)
{
    if(!p.spawned && vote.open) {
        askAboutGate(p, false);
        return;
    }
    p.screen.mode = SCR_PLAY;
    if(!p.spawned) spawnPlayer(p);
}

// Deciding about a gate, any button changes your mind. While the health counter is still
// counting up, buttons do nothing.
void pressOnScreen(Player& p, int button)
{
    p.in.swallowRelease[button] = true;
    if(p.screen.mode == SCR_GATE) changeMind(p);
    else if(p.screen.mode == SCR_TEXT && p.screen.thenHealth) startHealthCount(p);
    else if(!healthCounting(p)) leaveScreen(p);
}

static void scrollText(Screen& s)
{
    s.lastStep = millis();
    s.scroll++;
}

static void countHealthUp(Player& p, Screen& s)
{
    s.lastStep = millis();
    p.hp = ++s.shownHp;
    play(p, SND_TICK);
}

// Scrolls the text, or counts the health up one at a time (p is null for the idle screen)
void updateScreen(Player* p, Screen& s)
{
    if((s.mode == SCR_TEXT || s.mode == SCR_DEAD) && since(s.lastStep) >= TEXT_SCROLL_MS) scrollText(s);
    if(s.mode == SCR_HEALTH && p && s.shownHp < p->maxHp && since(s.lastStep) >= HEALTH_TICK_MS) countHealthUp(*p, s);
}

// =====================================================================
// Sound
// =====================================================================
// A new effect cuts off whatever effect that player was hearing
void playSound(SoundPlayer& s, const Note* notes, int len)
{
    s.effect = notes;
    s.effectLen = len;
    s.effectIndex = 0;
    s.noteStart = millis();
    s.output = notes[0].freq;
}

// Everyone playing in the room hears it
void playInRoom(int cell, const Note* notes, int len) { for (Player& p : players) if(hittableIn(p, cell)) playSound(p.sound, notes, len); }

static void nextNote(SoundPlayer& s)
{
    s.noteStart = millis();
    if(++s.effectIndex >= s.effectLen) s.effect = nullptr;
}

// What the buzzer should be doing right now: the effect's next note once this one's time is
// up, and silence after its last
void updateSound(SoundPlayer& s)
{
    if(s.effect && since(s.noteStart) >= (unsigned long)s.effect[s.effectIndex].ms) nextNote(s);
    s.output = s.effect ? s.effect[s.effectIndex].freq : 0;
}

}  // namespace game
