#pragma once
#include <string>
#include <vector>

#include "core/items.hpp"

// Eventi tra le stanze (DESIGN.md §11): una scena e alcune scelte, ognuna con un costo e degli esiti
// casuali. Le definizioni stanno in data/events.json.
namespace st {

struct EventOutcome {
    double p = 1;
    std::string text;
    std::vector<Offer> gain;
    int hearts = 0; // mezzi cuori: negativo = danno
    bool secret = false;
    bool reveal = false; // mostra tipo e hardcore delle stanze del piano
};

struct EventChoice {
    std::string label;
    int keys = 0, bombs = 0, coins = 0; // costo
    std::vector<EventOutcome> outcomes;
};

struct EventDef {
    std::string id, title, text;
    std::vector<EventChoice> choices;
};

bool load_event_defs(const std::string& path);
const std::vector<EventDef>& event_defs();
const EventDef* event_def(const std::string& id);

} // namespace st
