#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Oggetti della run (DESIGN.md §9-§10): item, pickup e contenitori. Le definizioni degli item stanno in
// data/items.json; gli effetti sono nel codice, riconosciuti dall'id.
namespace st {

struct ItemDef {
    std::string id;
    std::string name;
    std::string desc;
    bool active = false;
    int charge = 0; // stanze per ricaricare un attivo
    int price = 20; // in coins
    int rarity = 1; // 1 comune, 2 raro, 3 leggendario, 4 unico (Pace eterna)
    bool in_shop = true;
    bool in_treasure = true;
    bool in_devil = false; // gli item del diavolo non si trovano altrove
    bool in_angel = false; // quelli dell'angel room, idem
};

// Carica data/items.json. Ritorna false (e lascia le definizioni vuote) se manca o non è valido.
bool load_item_defs(const std::string& path);
const ItemDef* item_def(const std::string& id);

// I valori sono salvati su disco: aggiungere solo in fondo.
enum class Goods { Item, Heart, Key, Bomb, Battery, Token, Score, Sack, Chest, Vault, Coins, Megatoken };

// Una cosa da comprare, da raccogliere o trovata in un contenitore.
struct Offer {
    Goods kind = Goods::Coins;
    std::string item; // per Goods::Item
    int amount = 1;
    int price = 0;
    bool sold = false;
};

std::string goods_name(const Offer& o); // "3 coins", "Cuore", "Cassa", "Clessidra", ...

// owned: item che non possono uscire (posseduti o già in offerta). seen: item già usciti nella run, presi o no: tornano
// solo quando nel pool non resta nessun item mai uscito.
// Contenuto di un contenitore, estratto dal seed.
std::vector<Offer> open_container(Goods kind, uint64_t seed, bool lucky, const std::vector<std::string>& owned,
                                  const std::vector<std::string>& seen = {});
// Merce di uno shop. has_active: c'è un item attivo da ricaricare (allora si vendono batterie).
std::vector<Offer> shop_stock(uint64_t seed, const std::vector<std::string>& owned, bool has_active, bool discount,
                              const std::vector<std::string>& seen = {});
// Tre item tra cui scegliere in una stanza del tesoro.
std::vector<std::string> treasure_choice(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen = {});
// Le scelte dell'angel room (DESIGN.md §10.3), count di solito 2: item del pool dell'angelo e ricompense (100 score, 3
// token, un megatoken). Finché un item "obbliga" (un passivo che non si ha, o un attivo mai proposto in un'angel room:
// offered) almeno una scelta è un item, e nel 50% dei casi lo sono tutte; se nessuno obbliga, nel 50% dei casi sono tutte
// ricompense, se no un item rimasto e le ricompense. Gli item seguono la regola dei già usciti (seen); Redenzione pesa un
// decimo. Pace eterna è una delle scelte nel kPeaceChance delle stanze, se non la si ha: un tiro a parte
constexpr double kPeaceChance = 0.03;
inline constexpr char kPeaceItem[] = "pace_eterna";
std::vector<Offer> angel_offers(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen,
                                const std::vector<std::string>& offered, int count = 2);
// Tre item del diavolo (solo dal suo pool; se finisce, item rari).
std::vector<std::string> devil_choice(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen = {});

} // namespace st
