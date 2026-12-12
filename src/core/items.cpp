#include "core/items.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

#include <nlohmann/json.hpp>

#include "core/rng.hpp"

namespace st {

namespace {

std::vector<ItemDef> defs;

bool owned_has(const std::vector<std::string>& owned, const std::string& id) {
    return std::find(owned.begin(), owned.end(), id) != owned.end();
}

// Item a caso da un pool, pesati per rarità, senza quelli già posseduti o già scelti. Quelli già usciti nella run (seen)
// tornano solo quando nel pool non ne resta nessuno mai uscito
std::string random_item(Rng& rng, bool shop, int max_rarity, const std::vector<std::string>& exclude,
                        const std::vector<std::string>& seen) {
    std::vector<std::pair<const ItemDef*, double>> pool;
    double total = 0;
    for (bool fresh_only : {true, false}) {
        for (const auto& d : defs) {
            if (d.in_devil || d.in_angel || d.in_secret || (shop ? !d.in_shop : !d.in_treasure) || d.rarity > max_rarity ||
                owned_has(exclude, d.id))
                continue;
            if (fresh_only && owned_has(seen, d.id)) continue;
            double w = d.rarity == 1 ? 3 : d.rarity == 2 ? 1.5 : 0.5;
            pool.emplace_back(&d, w);
            total += w;
        }
        if (!pool.empty()) break;
    }
    if (pool.empty()) return "";
    double x = rng.uniform() * total;
    for (const auto& [d, w] : pool) {
        if (x < w) return d->id;
        x -= w;
    }
    return pool.back().first->id;
}

Offer pickup(Rng& rng) {
    double x = rng.uniform();
    if (x < 0.30) return {Goods::Coins, "", rng.irange(2, 5)};
    if (x < 0.50) return {Goods::Heart, "", 1};
    if (x < 0.65) return {Goods::Key, "", 1};
    if (x < 0.80) return {Goods::Bomb, "", 1};
    return {Goods::Battery, "", 1};
}

} // namespace

bool load_item_defs(const std::string& path) {
    defs.clear();
    std::ifstream in(path);
    if (!in) return false;
    try {
        for (const auto& j : nlohmann::json::parse(in)) {
            ItemDef d;
            d.id = j.at("id").get<std::string>();
            d.name = j.value("name", d.id);
            d.desc = j.value("desc", "");
            d.active = j.value("active", false);
            d.charge = j.value("charge", 0);
            d.price = j.value("price", 20);
            d.rarity = j.value("rarity", 1);
            d.in_shop = j.value("shop", true);
            d.in_devil = j.value("devil", false);
            d.in_angel = j.value("angel", false);
            d.in_secret = j.value("secret", false);
            bool elsewhere = d.in_devil || d.in_angel || d.in_secret; // i pool del diavolo, dell'angelo e della secret sono solo loro
            d.in_shop = elsewhere ? false : d.in_shop;
            d.in_treasure = elsewhere ? false : j.value("treasure", true);
            defs.push_back(d);
        }
    } catch (const nlohmann::json::exception&) {
        defs.clear();
        return false;
    }
    return true;
}


const ItemDef* item_def(const std::string& id) {
    for (const auto& d : defs)
        if (d.id == id) return &d;
    return nullptr;
}

std::string goods_name(const Offer& o) {
    auto n = [&](const char* one, const char* many) {
        return o.amount == 1 ? std::string(one) : std::to_string(o.amount) + " " + many;
    };
    switch (o.kind) {
    case Goods::Item: {
        const ItemDef* d = item_def(o.item);
        return d ? d->name : o.item;
    }
    case Goods::Heart: return n("Cuore", "cuori");
    case Goods::Key: return n("Chiave", "chiavi");
    case Goods::Bomb: return n("Bomba", "bombe");
    case Goods::Battery: return n("Batteria", "batterie");
    case Goods::Token: return n("Token", "token");
    case Goods::Score: return std::to_string(o.amount) + " score";
    case Goods::Sack: return "Sacchetto";
    case Goods::Chest: return "Cassa";
    case Goods::Vault: return "Forziere";
    case Goods::Coins: return std::to_string(o.amount) + " coins";
    case Goods::Megatoken: return n("MEGATOKEN", "MEGATOKEN");
    }
    return "";
}

std::vector<Offer> open_container(Goods kind, uint64_t seed, bool lucky, const std::vector<std::string>& owned,
                                  const std::vector<std::string>& seen) {
    Rng rng(seed, 77);
    std::vector<Offer> out;
    std::vector<std::string> taken = owned;
    auto add_item = [&](int max_rarity) {
        std::string id = random_item(rng, false, max_rarity, taken, seen);
        if (id.empty()) out.push_back({Goods::Coins, "", rng.irange(10, 20)});
        else out.push_back({Goods::Item, id, 1}), taken.push_back(id);
    };
    switch (kind) {
    case Goods::Sack: { // comune: un po' di pool base
        int n = rng.irange(2, 3);
        for (int i = 0; i < n; ++i) out.push_back(pickup(rng));
        break;
    }
    case Goods::Chest: { // rara: più roba, token, score, a volte un item
        int n = rng.irange(3, 4);
        for (int i = 0; i < n; ++i) out.push_back(pickup(rng));
        if (rng.chance(0.15)) out.push_back({Goods::Token, "", 1});
        if (rng.chance(0.5)) out.push_back({Goods::Score, "", rng.irange(5, 10)});
        if (rng.chance(lucky ? 0.45 : 0.3)) add_item(2);
        break;
    }
    case Goods::Vault: // leggendario: megatoken, item rari, tanta roba
        out.push_back({Goods::Megatoken, "", 1});
        add_item(3);
        out.push_back({Goods::Coins, "", rng.irange(15, 30)});
        out.push_back({Goods::Token, "", 1});
        if (rng.chance(0.5)) out.push_back({Goods::Score, "", rng.irange(10, 20)});
        break;
    default: break;
    }
    return out;
}

std::vector<Offer> shop_stock(uint64_t seed, const std::vector<std::string>& owned, bool has_active, bool discount,
                              const std::vector<std::string>& seen, int items) {
    Rng rng(seed, 91);
    std::vector<Offer> out;
    std::vector<std::string> taken = owned;
    for (int i = 0; i < 2; ++i) {
        std::string id = random_item(rng, true, 2, taken, seen);
        if (id.empty()) continue;
        taken.push_back(id);
        out.push_back({Goods::Item, id, 1, item_def(id)->price});
    }
    out.push_back({Goods::Heart, "", 1, 10});
    out.push_back(rng.chance(0.5) ? Offer{Goods::Key, "", 1, 9} : Offer{Goods::Bomb, "", 1, 9});
    if (has_active) out.push_back({Goods::Battery, "", 1, 14});
    out.push_back({Goods::Token, "", 1, 20});
    size_t token_at = out.size();
    out.push_back({Goods::Score, "", 10, 30});
    out.push_back({Goods::Sack, "", 1, 16});
    if (rng.chance(0.45)) out.push_back({Goods::Chest, "", 1, 40});
    if (rng.chance(0.06)) out.push_back({Goods::Vault, "", 1, 110});
    // In un terzo scarso degli shop un secondo token, accanto al primo (tirato per ultimo: non sposta il resto)
    if (rng.chance(0.3)) out.insert(out.begin() + long(token_at), Offer{Goods::Token, "", 1, 20});
    // Gli item in più (More options): tirati per ultimi, accanto agli altri
    size_t at = 0;
    while (at < out.size() && out[at].kind == Goods::Item) at++;
    for (int i = 2; i < items; ++i) {
        std::string id = random_item(rng, true, 2, taken, seen);
        if (id.empty()) break;
        taken.push_back(id);
        out.insert(out.begin() + long(at++), Offer{Goods::Item, id, 1, item_def(id)->price});
    }
    if (discount)
        for (auto& o : out) o.price = std::max(1, int(std::lround(o.price * 0.85)));
    return out;
}

std::vector<std::string> devil_choice(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen,
                                      int count) {
    Rng rng(seed, 66);
    std::vector<std::string> fresh, again, out, taken = owned;
    // Prima quelli mai usciti; quelli già visti solo quando gli altri del pool sono usciti tutti
    for (const auto& d : defs)
        if (d.in_devil && !owned_has(owned, d.id)) (owned_has(seen, d.id) ? again : fresh).push_back(d.id);
    for (auto* pool : {&fresh, &again})
        while (int(out.size()) < count && !pool->empty()) {
            size_t k = size_t(rng.irange(0, int(pool->size()) - 1));
            out.push_back((*pool)[k]);
            taken.push_back((*pool)[k]);
            pool->erase(pool->begin() + long(k));
        }
    while (int(out.size()) < count) { // pool esaurito: item rari
        std::string id = random_item(rng, false, 3, taken, seen);
        if (id.empty()) break;
        out.push_back(id);
        taken.push_back(id);
    }
    return out;
}

std::vector<Offer> angel_offers(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen,
                                const std::vector<std::string>& offered, int count) {
    Rng rng(seed, 44);
    std::vector<Offer> out;
    std::vector<std::string> taken = owned;
    // Un item obbliga se non lo si ha ed è un passivo, o un attivo mai proposto in un'angel room
    auto obliges = [&](const ItemDef& d) { return !d.active || !owned_has(offered, d.id); };
    auto in_pool = [&](const ItemDef& d) { return d.in_angel && d.id != kPeaceItem && !owned_has(taken, d.id); };
    // Un item del pool, prima quelli mai usciti nella run; Redenzione pesa un decimo
    auto pick = [&](bool only_obliging) -> std::string {
        for (bool fresh_only : {true, false}) {
            std::vector<std::pair<const ItemDef*, double>> pool;
            double total = 0;
            for (const auto& d : defs) {
                if (!in_pool(d) || (only_obliging && !obliges(d)) || (fresh_only && owned_has(seen, d.id))) continue;
                double w = d.id == "redenzione" ? 0.1 : 1.0;
                pool.emplace_back(&d, w);
                total += w;
            }
            if (pool.empty()) continue;
            double x = rng.uniform() * total;
            std::string id = pool.back().first->id;
            for (const auto& [d, w] : pool) {
                if (x < w) {
                    id = d->id;
                    break;
                }
                x -= w;
            }
            taken.push_back(id);
            return id;
        }
        return "";
    };
    // Le ricompense, tutte diverse: 100 score e 3 token al 45%, un megatoken al 10%
    std::vector<std::pair<Offer, double>> rewards = {{{Goods::Score, "", 100}, 45}, {{Goods::Token, "", 3}, 45}, {{Goods::Megatoken, "", 1}, 10}};
    auto reward = [&]() -> bool {
        double total = 0;
        for (const auto& [o, w] : rewards) total += w;
        if (rewards.empty()) return false;
        double x = rng.uniform() * total;
        size_t k = rewards.size() - 1;
        for (size_t i = 0; i < rewards.size(); ++i) {
            if (x < rewards[i].second) {
                k = i;
                break;
            }
            x -= rewards[i].second;
        }
        out.push_back(rewards[k].first);
        rewards.erase(rewards.begin() + long(k));
        return true;
    };
    auto item = [&](const std::string& id) {
        if (id.empty()) return false;
        out.push_back({Goods::Item, id, 1});
        return true;
    };
    bool any_obliging = false;
    for (const auto& d : defs) any_obliging = any_obliging || (in_pool(d) && obliges(d));
    // Pace eterna: un tiro a parte, che la regola dei già usciti non forza mai
    bool peace = rng.chance(kPeaceChance) && item_def(kPeaceItem) && !owned_has(owned, kPeaceItem);
    if (peace) item(kPeaceItem);
    bool items_only = rng.chance(0.5);
    if (any_obliging) {
        // Almeno un item; nel 50% dei casi solo item, se ce ne sono abbastanza
        if (out.empty()) item(pick(true));
        while (int(out.size()) < count) {
            bool placed = items_only && (item(pick(true)) || item(pick(false)));
            if (!placed && !reward() && !item(pick(false))) break;
        }
    } else {
        // Nel 50% dei casi solo ricompense, se no un item rimasto e le ricompense
        if (!items_only && out.empty()) item(pick(false));
        while (int(out.size()) < count)
            if (!reward() && !item(pick(false))) break;
    }
    return out;
}

std::vector<std::string> treasure_choice(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen,
                                         int count) {
    Rng rng(seed, 53);
    std::vector<std::string> out, taken = owned;
    for (int i = 0; i < count; ++i) {
        std::string id = random_item(rng, false, 3, taken, seen);
        if (id.empty()) break;
        out.push_back(id);
        taken.push_back(id);
    }
    return out;
}

namespace {
bool in_pool(const ItemDef& d, Pool pool) {
    switch (pool) {
    case Pool::Shop: return d.in_shop && d.rarity <= 2;
    case Pool::Treasure: return d.in_treasure;
    case Pool::Devil: return d.in_devil;
    case Pool::Angel: return d.in_angel && d.id != kPeaceItem;
    case Pool::Secret: return d.in_secret && d.id != kEscItem;
    }
    return false;
}

double pool_weight(const ItemDef& d, Pool pool) {
    if (pool == Pool::Angel) return d.id == "redenzione" ? 0.1 : 1.0;
    if (pool == Pool::Shop || pool == Pool::Treasure) return d.rarity == 1 ? 3 : d.rarity == 2 ? 1.5 : 0.5;
    return 1.0;
}

std::string draw_from(Pool pool, uint64_t seed, const std::vector<std::string>& exclude, const std::vector<std::string>& seen,
                      bool fresh_only_ever) {
    Rng rng(seed, 131);
    for (bool fresh_only : {true, false}) {
        if (!fresh_only && fresh_only_ever) break;
        std::vector<std::pair<const ItemDef*, double>> pool_items;
        double total = 0;
        for (const auto& d : defs) {
            if (!in_pool(d, pool) || owned_has(exclude, d.id) || (fresh_only && owned_has(seen, d.id))) continue;
            pool_items.emplace_back(&d, pool_weight(d, pool));
            total += pool_items.back().second;
        }
        if (pool_items.empty()) continue;
        double x = rng.uniform() * total;
        for (const auto& [d, w] : pool_items) {
            if (x < w) return d->id;
            x -= w;
        }
        return pool_items.back().first->id;
    }
    return "";
}
} // namespace

std::string pool_item(Pool pool, uint64_t seed, const std::vector<std::string>& exclude, const std::vector<std::string>& seen) {
    return draw_from(pool, seed, exclude, seen, false);
}

std::string fresh_item(Pool pool, uint64_t seed, const std::vector<std::string>& exclude, const std::vector<std::string>& seen) {
    std::string id = draw_from(pool, seed, exclude, seen, true);
    // Dall'angelo: se resta solo Pace eterna, è lei
    if (id.empty() && pool == Pool::Angel && item_def(kPeaceItem) && !owned_has(exclude, kPeaceItem) && !owned_has(seen, kPeaceItem))
        return kPeaceItem;
    return id;
}

int pick_outcome(double x, std::vector<double> p, const std::vector<bool>& good, bool lucky) {
    double total = 0;
    for (double w : p) total += w;
    if (p.empty() || total <= 0) return 0;
    for (double& w : p) w /= total;
    if (lucky) {
        double g = 0;
        for (size_t i = 0; i < p.size(); ++i) g += i < good.size() && good[i] ? p[i] : 0;
        double b = 1 - g, g2 = std::min(1.0, g * kLuck);
        if (g > 0)
            for (size_t i = 0; i < p.size(); ++i) p[i] *= i < good.size() && good[i] ? g2 / g : (b > 0 ? (1 - g2) / b : 0);
    }
    for (size_t i = 0; i < p.size(); ++i) {
        if (x < p[i]) return int(i);
        x -= p[i];
    }
    for (size_t i = p.size(); i-- > 0;)
        if (p[i] > 0) return int(i);
    return 0;
}

std::string secret_item(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen) {
    Rng rng(seed, 151);
    if (rng.chance(kEscChance) && item_def(kEscItem) && !owned_has(owned, kEscItem)) return kEscItem;
    return pool_item(Pool::Secret, rng.next(), owned, seen);
}

std::vector<Offer> secret_offers(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen,
                                 bool more_options) {
    Rng rng(seed, 141);
    std::vector<Offer> out;
    double x = rng.uniform();
    if (x < 0.25) { // un item; con More options la scelta tra due, se ce ne sono due
        std::vector<std::string> taken = owned;
        for (int i = 0; i < (more_options ? 2 : 1); ++i) {
            std::string id = secret_item(rng.next(), taken, seen);
            if (id.empty()) break;
            taken.push_back(id);
            out.push_back({Goods::Item, id, 1});
        }
        if (out.empty()) out.push_back({Goods::Chest, "", 1}); // pool esaurito
    } else if (x < 0.50) out.push_back({Goods::Chest, "", 1});
    else if (x < 0.70) {} // niente: la stanza è vuota
    else if (x < 0.80) out.push_back({Goods::Key, "", 1});
    else if (x < 0.90) out.push_back({Goods::Bomb, "", 1});
    else out.push_back({Goods::Coins, "", 5});
    return out;
}

int void_points(const Offer& o) {
    switch (o.kind) {
    case Goods::Item: {
        const ItemDef* d = item_def(o.item);
        int r = d ? d->rarity : 1;
        return r <= 1 ? 2 : r == 2 ? 3 : r == 3 ? 4 : 6;
    }
    case Goods::Score: return o.amount >= 100 ? 3 : 1;   // le 100 score dell'angelo, o le 10 dello shop
    case Goods::Token: return o.amount >= 3 ? 3 : 1;     // i 3 token dell'angelo, o un token
    case Goods::Megatoken: return 3;
    case Goods::Chest: return 2;
    case Goods::Vault: return 4;
    default: return 1; // chiave, bomba, batteria, cuore, sacchetto, coins
    }
}

Offer void_prize(uint64_t seed, int points, const std::vector<std::string>& owned, const std::vector<std::string>& seen, bool lucky) {
    Rng rng(seed, 161);
    int band = points <= 4 ? 0 : points <= 8 ? 1 : points <= 13 ? 2 : points <= 15 ? 3 : 4;
    // coins, cassa, token, forziere, item del tesoro mai uscito, megatoken, item dell'angelo mai uscito
    static const double w[5][7] = {{50, 30, 15, 0, 5, 0, 0},
                                   {30, 25, 20, 10, 10, 5, 0},
                                   {20, 10, 20, 15, 20, 10, 5},
                                   {15, 5, 20, 15, 15, 10, 20},
                                   {5, 0, 5, 5, 5, 5, 75}};
    static const int coins[5][2] = {{5, 15}, {10, 30}, {20, 40}, {25, 45}, {30, 50}};
    static const int tokens[5] = {1, 1, 2, 2, 3};
    std::vector<double> p(w[band], w[band] + 7);
    int k = pick_outcome(rng.uniform(), p, {false, true, true, true, true, true, true}, lucky); // le coins sono l'esito neutro
    switch (k) {
    case 0: return {Goods::Coins, "", rng.irange(coins[band][0], coins[band][1])};
    case 1: return {Goods::Chest, "", 1};
    case 2: return {Goods::Token, "", tokens[band]};
    case 3: return {Goods::Vault, "", 1};
    case 4: {
        std::string id = fresh_item(Pool::Treasure, rng.next(), owned, seen);
        return id.empty() ? Offer{Goods::Chest, "", 1} : Offer{Goods::Item, id, 1};
    }
    case 5: return {Goods::Megatoken, "", 1};
    default: {
        std::string id = fresh_item(Pool::Angel, rng.next(), owned, seen);
        return id.empty() ? Offer{Goods::Vault, "", 1} : Offer{Goods::Item, id, 1};
    }
    }
}

} // namespace st
