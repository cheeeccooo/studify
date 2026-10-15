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
    int rarity = 1; // 1 comune, 2 raro, 3 leggendario
    bool in_shop = true;
    bool in_treasure = true;
    bool in_devil = false; // gli item del diavolo non si trovano altrove
};

// Carica data/items.json. Ritorna false (e lascia le definizioni vuote) se manca o non è valido.
bool load_item_defs(const std::string& path);
const std::vector<ItemDef>& item_defs();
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

// Contenuto di un contenitore, estratto dal seed. owned: item già posseduti (non si ripetono).
std::vector<Offer> open_container(Goods kind, uint64_t seed, bool lucky, const std::vector<std::string>& owned);
// Merce di uno shop. has_active: c'è un item attivo da ricaricare (allora si vendono batterie).
std::vector<Offer> shop_stock(uint64_t seed, const std::vector<std::string>& owned, bool has_active, bool discount);
// Tre item tra cui scegliere in una stanza del tesoro.
std::vector<std::string> treasure_choice(uint64_t seed, const std::vector<std::string>& owned);
// Tre item del diavolo (solo dal suo pool; se finisce, item rari).
std::vector<std::string> devil_choice(uint64_t seed, const std::vector<std::string>& owned);

} // namespace st
