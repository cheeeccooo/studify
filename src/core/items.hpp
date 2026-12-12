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
    bool in_secret = false; // quelli della secret room, idem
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
// Merce di uno shop. has_active: c'è un item attivo da ricaricare (allora si vendono batterie). items: quanti item (3 con
// More options)
std::vector<Offer> shop_stock(uint64_t seed, const std::vector<std::string>& owned, bool has_active, bool discount,
                              const std::vector<std::string>& seen = {}, int items = 2);
// Gli item tra cui scegliere in una stanza del tesoro: tre, di più con Lente e More options.
std::vector<std::string> treasure_choice(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen = {},
                                         int count = 3);
// Le scelte dell'angel room (DESIGN.md §10.3), count di solito 2: item del pool dell'angelo e ricompense (100 score, 3
// token, un megatoken). Finché un item "obbliga" (un passivo che non si ha, o un attivo mai proposto in un'angel room:
// offered) almeno una scelta è un item, e nel 50% dei casi lo sono tutte; se nessuno obbliga, nel 50% dei casi sono tutte
// ricompense, se no un item rimasto e le ricompense. Gli item seguono la regola dei già usciti (seen); Redenzione pesa un
// decimo. Pace eterna è una delle scelte nel kPeaceChance delle stanze, se non la si ha: un tiro a parte
constexpr double kPeaceChance = 0.03;
inline constexpr char kPeaceItem[] = "pace_eterna";
std::vector<Offer> angel_offers(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen,
                                const std::vector<std::string>& offered, int count = 2);
// Tre item del diavolo (solo dal suo pool; se finisce, item rari); quattro con More options.
std::vector<std::string> devil_choice(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen = {},
                                      int count = 3);

// I pool degli item. pool_item: un item del pool, prima quelli mai usciti (come shop, tesoro, diavolo, angelo); "" se non
// ne resta nessuno. fresh_item: solo un item mai uscito nella run (le statue, Void); "" se sono usciti tutti. Pace eterna
// non esce mai da qui (dall'angelo, fresh_item la dà solo se è l'unica rimasta); Esc key nemmeno (vedi secret_offers)
enum class Pool { Shop, Treasure, Devil, Angel, Secret };
std::string pool_item(Pool pool, uint64_t seed, const std::vector<std::string>& exclude, const std::vector<std::string>& seen);
std::string fresh_item(Pool pool, uint64_t seed, const std::vector<std::string>& exclude, const std::vector<std::string>& seen);

// Il Quadrifoglio (DESIGN.md §10.5): estrae un esito dai pesi p (x in [0,1)); con lucky gli esiti buoni sono kLuck volte più
// probabili, e il di più si toglie agli altri (danni e niente) nelle stesse proporzioni
constexpr double kLuck = 1.25;
int pick_outcome(double x, std::vector<double> p, const std::vector<bool>& good, bool lucky);

// La secret room (§7): il contenuto, estratto entrando. Un item del suo pool (25%; la scelta tra due con More options), una
// cassa (25%), niente (20%), una chiave, una bomba o 5 coins (10% ciascuno). Pool esaurito: una cassa. Ogni item estratto
// dal pool della secret è Esc key nel kEscChance dei casi, se non la si ha: un tiro a parte, mai forzato
constexpr double kEscChance = 0.02;
inline constexpr char kEscItem[] = "esc_key";
std::vector<Offer> secret_offers(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen,
                                 bool more_options);
std::string secret_item(uint64_t seed, const std::vector<std::string>& owned, const std::vector<std::string>& seen);

// Void: quanto vale una carta assorbita, e il premio della fascia dei punti (piccolo 1-4, medio 5-8, grande 9-13, molto
// grande 14-15, massimo 16 e più)
int void_points(const Offer& o);
Offer void_prize(uint64_t seed, int points, const std::vector<std::string>& owned, const std::vector<std::string>& seen, bool lucky);

} // namespace st
