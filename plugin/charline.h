// One line of ViceVersa.characters.txt: "<voice hex>|<name>|<persona>|<relation>|<models>". The relation and the models
// may be left out; the models are the ped models the character is found by when its voice cannot be read, comma-separated
// ("cs_cal" or "ag_beu_player02_f_00,ag_tss_player02_f_00"). Pure, so that llmtest checks it.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace characters {

struct Line {
    uint32_t voice = 0;
    std::string name, persona, relation;
    std::vector<std::string> models;  // lower case
};

// ASCII lower case: model names are matched without case ("CS_Cal" is cs_cal).
inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return s;
}

// False for a comment, a blank line, or one without a voice and a name.
inline bool parseLine(std::string line, Line& out) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    if (line.empty() || line[0] == '#') return false;
    std::vector<std::string> f;
    std::istringstream ls(line);
    for (std::string part; std::getline(ls, part, '|');) f.push_back(part);
    if (f.size() < 3) return false;
    out = Line();
    out.voice = static_cast<uint32_t>(strtoul(f[0].c_str(), nullptr, 16));
    out.name = f[1], out.persona = f[2];
    if (f.size() > 3) out.relation = f[3];
    if (f.size() > 4) {
        std::istringstream ms(f[4]);
        for (std::string m; std::getline(ms, m, ',');) {
            const size_t a = m.find_first_not_of(' '), b = m.find_last_not_of(' ');
            if (a == std::string::npos) continue;
            out.models.push_back(lower(m.substr(a, b - a + 1)));
        }
    }
    return out.voice && !out.name.empty();
}

}  // namespace characters
