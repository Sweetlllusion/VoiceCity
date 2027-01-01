// Which of the people around are kept quiet while you talk to one of them (quiet_radius): the game goes on with its own
// show otherwise, and a whole group turns to you in the middle of a conversation. No game: actor.cpp silences them,
// llmtest checks the choice (testBystanders).
#pragma once

namespace bystanders {

constexpr float kLetGoM = 4.f;  // one taken in is let go only this far past the radius: no flicker at its edge

struct Ped {
    float metres = 0;       // from you
    bool partner = false;   // in a conversation with you (or following you): the mod's to handle
    bool mission = false;   // the game's scripts own it: a story line is not cut
    bool dead = false;
    bool busy = false;      // fighting or fleeing: danger plays out as the game has it
    bool held = false;      // kept quiet now
};

// Whether it is kept quiet now. `radius` 0: nobody is.
inline bool keepQuiet(const Ped& p, float radius) {
    if (radius <= 0 || p.partner || p.mission || p.dead || p.busy) return false;
    return p.metres <= (p.held ? radius + kLetGoM : radius);
}

}  // namespace bystanders
