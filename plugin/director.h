// The dialogue director: what Vice Versa tells the language model about a street encounter, and how it
// reads the answer. The model can't make anyone say free text: the NPC answers with one of its recorded voice
// lines, and your two next choices are text labels the game already has, each with a line of your
// character's voice. A grammar holds the model's answer to those lists. Nothing here calls the game.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dlg {

// Labels a choice may carry: text labels in the game's always-loaded global block.
struct Label {
    const char* name;
    uint32_t hash;
};
extern const Label kLabels[];
extern const int kLabelCount;
const Label* labelNamed(const std::string& name);

// Your character's lines as the model sees them, and the line asked for (a context name, or #hex for a
// line heard on the game's own menu whose name is unknown). The plugin tries the listener-sex variant
// (_male / _female) of a name first.
struct YouLine {
    const char* name;
    const char* line;
};
extern const YouLine kYouLines[];
extern const int kYouLineCount;
const YouLine* youLineNamed(const std::string& name);

// NPC lines that suit a conversation; each NPC is offered the ones its voice has.
extern const char* const kNpcLines[];
extern const int kNpcLineCount;

extern const char* const kMoods[];
extern const int kMoodCount;
extern const char* const kActs[];
extern const int kActCount;

struct Choice {
    std::string label, say;  // a kLabels name, a kYouLines name
};
struct Answer {
    std::string line, mood, act;  // a line of the NPC's, a kMoods entry, a kActs entry
    Choice a, x;                   // a: the friendlier or calmer choice (pad A), x: the rougher one (pad X)
    std::string say;               // else words of its own (the voice server speaks them): line is then empty
    std::string face;              // with say: the one of their lines whose face and gestures play, silent, under the words ("" none)
};

struct Message {
    std::string role, content;  // "user" or "assistant"
};

// One NPC as the model knows it.
struct Mind {
    std::string persona;             // "Maria, a woman in her twenties, a bartender ...; chatty, sarcastic."
    bool male = false;
    std::string mood = "neutral";
    std::string scene;               // the moment: clock, what the ped is, where, what it said before (scene.cpp)
    std::vector<std::string> lines;  // its kNpcLines (those its voice has, and that suit your sex)
    std::vector<std::string> notes;  // what it remembers of you: earlier scenes, the game's own memories
    std::string job;                 // what the game says they do (a uniform, a gang): certain, where the persona is a guess
    std::string relation;            // a story character's tie to you ("your partner ..."), instead of "has never met you"
    std::vector<Message> messages;   // the scene so far, after the system prompt
    std::string pending;             // events to tell the model with the next message (a turn it missed)
    bool free = false;               // the next answer may be free words ("say:...") instead of a recorded line
};

// You: the character's name and sex, and the kYouLines names your voice has.
struct You {
    std::string name = "Jason";
    bool male = true;
    std::vector<std::string> lines;
};

struct Sampling {
    double temperature = 0.7, topP = 0.8, presencePenalty = 0.0;
    int topK = 20, maxTokens = 160;
};

// A character for an NPC, the same for the same seed. `role`: what the game says it is ("a police officer on duty"),
// which replaces the invented trade when known (scene.cpp); null or "" keeps the invented one.
// `ageBand` ("young", "middle-aged", "older": what the model name says) narrows the age; null keeps the draw as it was.
std::string persona(uint64_t seed, bool male, const char* role = nullptr, const char* ageBand = nullptr);

// How a passer-by talks and what is on their mind ("Manner: dry and deadpan... On their mind lately: a bet on tonight's game."),
// the same for the same seed. Drawn from the ped itself, not its voice: peds that share a voice would otherwise sound alike.
std::string manner(uint64_t seed, bool male);
// What a recorded line of theirs said, in words, for the model: "insult_response_dismissive" -> "an insult or a retort",
// "bartender_welcome_club" -> "a welcome". "" for a wordless sound (vocal_fx_*, breaths): not worth telling.
std::string sayingWords(const std::string& context);
// The job a line of the game's own says its speaker has: "bartender_welcome" -> "a bartender here, serving drinks"; "" when the
// line says none. A ped heard saying it, or whose voice has kJobProbes' line for it, has that job: certain, like a uniform.
std::string jobOfContext(const std::string& context);
extern const char* const kJobProbes[];
extern const int kJobProbeCount;

// The shape the model is asked to answer in. Bars: the eight fields on one line, "say:Words.|amused|stay|...", which a
// llama-server grammar can hold a small model to. Json: one JSON object with the same fields as keys, which a hosted model
// (DeepSeek, OpenAI...) can be held to by its API's JSON mode. parseAnswer reads both, whichever was asked.
enum class Format { Bars, Json };
inline Format g_answerFormat = Format::Bars;

std::string systemPrompt(const You& you);
// The grammar the answer is held to: one line, "line|mood|act|a_label|a_line|x_label|x_line|face", each field one
// of its list (the NPC's lines, kMoods, kActs, the labels, your lines, the NPC's lines or none). Eight fields are ~28
// tokens where the same answer in JSON took ~76, and writing is what takes the model longest beside the game.
std::string grammar(const You& you, const Mind& m);
// How well a recorded line of theirs suits a mood, for the mouth (actor.cpp): while free words play, one of its own lines plays
// silent under them, and the game moves its face and arms as that line goes. An insult's gestures under a kind word look like
// anger. 0: the line's tone is the mood's, 1: it will do, 2: it does not fit (never played under words of that mood).
int toneFit(const std::string& line, const std::string& mood);
// A mood on the kind side: friendly, warm, flirty, amused, excited (one may follow you; the roster keeps it as friendly).
bool kindMood(const std::string& mood);
// The manners a mood is spoken in, best first, null-terminated: the voice's clip of the first one it has
// (ViceVersa.refs\moods\<voice>.<manner>.wav, tools/build-data/make_refs.py --moods) is the line's reference.
const char* const* moodClips(const std::string& mood);
// The first message of a scene, on its own: who the passer-by is, their lines, what they remember.
std::string sceneMessage(const Mind& m, const You& you);
// "Jason said aloud: \"...\"": the player spoke into the microphone, and this is what the server understood.
std::string spokenMessage(const You& you, const std::string& words);
// "Jason chose Mock and said vocal_fx_mock." (line empty: he said nothing)
std::string choiceMessage(const You& you, const std::string& label, const std::string& line);
// What a turn's message ends with when the NPC cannot speak free words (its voice cannot be cloned): a recorded line only.
std::string noFreeWordsNote();
// The scene's last two exchanges in a few words, for the passer-by's memory of it: `Jason said "got a light?" and the passer-by
// answered "Sorry, I don't smoke."`. "" when the scene had none.
std::string gist(const Mind& m, const You& you);
// Reads the model's answer, the eight fields on one line: which line the NPC says, its mood and act, your two next
// choices, and the line whose face goes with its free words. False, with err, when a field is not one of its list. An
// answer of seven fields (no face: the format before it) is read too. Whatever a model server sends it in
// (provider.h), this is the dialogue half; a name is matched ignoring case and spaces.
bool parseAnswer(const std::string& text, const You& you, const Mind& m, Answer& out, std::string& err);
// The answer as the model would have written it.
std::string answerText(const Answer& a);

// Free words as an English voice can read them: a word in another script than the Latin alphabet (a "Старик" echoed
// back, a Japanese thank-you) is taken out, with the separator it leaves behind; text with none comes back as it is. Text
// still being written comes back as a prefix of what the whole of it gives, so the pieces already spoken still match;
// `whole`: the text is complete (a separator left at its end is trimmed too).
std::string sayable(const std::string& say, bool whole);
// An answer still being written: the free words it has so far (what follows "say:", up to the first |, without
// leading spaces, through sayable), and whether the | has come (the words are then complete). False while the answer
// does not begin with "say:" (or is too short to tell).
bool partialSay(const std::string& content, std::string& say, bool& done);
// The next piece of `say` worth speaking, from offset `from`: up to a comma, semicolon, colon or sentence end
// (followed by a space, so it is known to be one) once it holds `minWords` words, or what is left when `done`.
// Returns the offset after the piece, with the piece in `piece` (trimmed); `from` and an empty piece when there
// is none yet.
size_t sayPiece(const std::string& say, size_t from, bool done, int minWords, std::string& piece);

}  // namespace dlg
