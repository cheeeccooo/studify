// Le regole della run: vedi run.hpp. In testa le funzioni interne (premi, morte, passaggio al nodo dopo), poi la
// generazione della mappa, le stanze e l'autocorrezione, i nodi che non sono stanze (break, shop, tesoro, eventi,
// sala giochi, diavolo), gli oggetti e le pause.
#include "core/run.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <functional>
#include <set>
#include <tuple>

#include "core/inflation.hpp"
#include "core/rng.hpp"

namespace st {

namespace {

// La run su argomento: più sotto
bool material_over(const Game& g);
void fill_node(Game& g);
int next_topic_page(const World& w, const WorldProgress& p, const std::string& topic);
std::vector<int> topic_pool(const Game& g, bool with_reserve);
void plan_topic_map(Game& g);


// Salt dei vari stream casuali, così aggiungere un uso del seed non sposta gli altri.
constexpr uint64_t kSaltFloors = 1;
constexpr uint64_t kSaltAngel = 2500000;
constexpr uint64_t kSaltRoll = 2600000;
constexpr uint64_t kSaltBoom = 2700000;
constexpr uint64_t kSaltRoom = 1000;
constexpr uint64_t kSaltTopicMap = 5000;
constexpr uint64_t kSaltRapidMap = 6000;
constexpr uint64_t kSaltDrop = 500000;
constexpr uint64_t kSaltShop = 700000;
constexpr uint64_t kSaltLoot = 900000;
constexpr uint64_t kSaltEvent = 1300000;

// I numeri delle regole (DESIGN.md §5, §9): il tempo nascosto, i premi, i drop
constexpr double kRandomFactorLo = 0.95, kRandomFactorHi = 1.40; // il tempo nascosto rispetto alla stima (§5.8)
constexpr double kCalibrationFactor = 1.4;  // le prime stanze: tempo generoso
constexpr double kHardcoreTime = 0.7;       // hardcore: il 30% di tempo in meno
constexpr double kDevilEyeTime = 1.15;      // Occhio del diavolo: il 15% in più
constexpr double kLapObjectiveGrowth = 0.15; // victory lap: obiettivi più grandi del 15% a lap...
constexpr double kLapTimeSqueeze = 0.05, kLapTimeFloor = 0.8; // ...e tempo più stretto del 5% a lap, fino al 20%
constexpr double kHardcoreRoomBase = 0.07, kHardcoreRoomPerFloor = 0.03, kHardcoreRoomMax = 0.18; // stanze hardcore per piano
constexpr double kHardcoreBossBase = 0.12, kHardcoreBossPerFloor = 0.06, kHardcoreBossMax = 0.30;
constexpr double kHardcoreScoreBonus = 0.5, kBloodPactBonus = 0.3; // +50% e +30% dello score della stanza
constexpr double kLivesTimeCap = 1.5;   // a vite: oltre 1,5 volte la stima i minuti non contano
constexpr double kFlawlessBonus = 0.5;  // a vite senza errori: metà dello score in più
constexpr double kPartsBonus = 0.5;     // a tempo: metà dei minuti, in proporzione alle parti azzeccate
constexpr double kBossBonus = 0.25;     // il boss di fine piano: un quarto in più
constexpr double kCoinMinutes = 8, kBossCoins = 6; // una coin ogni 8 minuti, 6 in più per il boss
constexpr double kMagnetCoins = 1.5;    // Calamita
constexpr double kPickupChance = 0.18;
constexpr double kSackChance = 0.06, kSackChanceBoss = 0.35;
constexpr double kChestChance = 0.03, kChestChanceBoss = 0.25;
constexpr double kVaultChance = 0.004, kVaultChanceBoss = 0.04;
constexpr double kMegatokenChance = 0.01, kMegatokenChanceBig = 0.03, kMegatokenChanceBoss = 0.06;
constexpr double kLuckyMegatoken = 0.02, kLuckyContainers = 1.5; // Quadrifoglio

constexpr uint64_t kSaltAlarm = 2100000;
// Lettere e cifre che non si confondono tra loro in una scritta piccola
constexpr char kAlarmKeys[] = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";

void reset_between(Run& r) {
    r.between.reset();
    r.between_limit = 0;
}

void start_alarm(Run& r, double now, std::vector<Event>& events) {
    Rng rng(r.seed, kSaltAlarm + uint64_t(r.alarms++));
    r.alarm_start = now;
    r.alarm_phase = r.phase;
    r.alarm_prompt = now + kAlarmSnakes + rng.range(kAlarmPromptMin, kAlarmPromptMax);
    r.alarm_key = kAlarmKeys[rng.irange(0, int(sizeof kAlarmKeys) - 2)];
    r.alarm_misses = 0;
    r.alarm_typed = -1;
    events.push_back({EventType::Alarm});
}

// L'allarme tace e resta l'ultimo minuto: tra le stanze sul cronometro between (che megatoken, pasto ed emergenza
// fermano), nel break e nell'emergenza a un orario
void stop_alarm(Run& r, double now) {
    if (r.alarm_start <= 0) return;
    r.alarm_start = r.alarm_prompt = 0;
    r.alarm_typed = -1;
    if (r.alarm_phase == Phase::Intermezzo) r.between_limit = r.between.elapsed(now) + kLastChance;
    else if (r.phase == r.alarm_phase) r.last_chance = now + kLastChance;
}

// Il tempo del sangue (Blood thirst): ferma gli altri tempi fino a `now` (al più fino alla sua fine), spostandoli in avanti
// come un'assenza. In stanza il cronometro corre, perché è studio, e si tiene il conto per il tempo nascosto. Si chiama a
// ogni update e prima di ogni cambio di fase
void blood_settle(Run& r, double now) {
    if (r.blood_end <= 0) return;
    double t = std::min(now, r.blood_end);
    double d = t - r.blood_mark;
    if (d > 0) {
        switch (r.phase) {
        case Phase::Room: r.room.blood_seconds += d; break;
        case Phase::Correction:
            if (r.room.correction_paused <= 0) r.room.correction_start += d, r.room.blood_correction += d;
            break;
        case Phase::Intermezzo:
            if (r.between.since >= 0) r.between.since += d;
            break;
        case Phase::Break: r.break_start += d; break;
        case Phase::Emergency: r.emergency_start += d; break;
        default: break;
        }
        if (r.alarm_start > 0) r.alarm_start += d, r.alarm_prompt += d, r.alarm_typed_at += d;
        if (r.last_chance > 0) r.last_chance += d;
        r.blood_mark = t;
    }
    if (now >= r.blood_end) r.blood_end = r.blood_mark = 0;
}

// Il tempo della stanza che conta per il tempo nascosto: senza il tempo del sangue
double hidden_elapsed(const Run& r, double now) {
    double live = r.blood_end > 0 && r.phase == Phase::Room ? std::max(0.0, std::min(now, r.blood_end) - r.blood_mark) : 0;
    return r.room.clock.elapsed(now) - r.room.blood_seconds - live;
}

void pause_current(Run& r, double now) {
    blood_settle(r, now);
    if (r.phase == Phase::Room) {
        r.room.clock.stop(now);
    } else if (r.phase == Phase::Correction) {
        r.room.correction_paused = now; // alla ripresa l'autocorrezione si sposta in avanti di tutta la pausa
    } else if (r.phase == Phase::Intermezzo) {
        r.between.stop(now);
        stop_alarm(r, now);
    }
}

void resume(Run& r, Phase to, double now) {
    blood_settle(r, now);
    r.phase = to;
    if (to == Phase::Room) r.room.clock.start(now);
    else if (to == Phase::Intermezzo) r.between.start(now);
    else if (to == Phase::Correction && r.room.correction_paused > 0) {
        r.room.correction_start += now - r.room.correction_paused;
        r.room.correction_paused = 0;
    }
}

void lose(Game& g, const std::string& reason, double now, std::vector<Event>* events = nullptr, bool count_open_room = true) {
    Run& r = g.run;
    if (r.in_room) {
        // Lo studio fatto resta studio: il cronometro totale lo conta comunque (anche l'autocorrezione fatta).
        // Chi abbandona no: contano solo le stanze completate
        double cs = correction_study_elapsed(r, now);
        if (count_open_room) {
            g.profile->total_study_seconds += r.room.clock.elapsed(now) + cs;
            r.study_seconds += r.room.clock.elapsed(now) + cs;
            g.log("room_interrupted", {{"world", r.world_dir}, {"seconds", r.room.clock.elapsed(now) + cs}});
        }
        r.room.clock.stop(now);
        r.in_room = false;
    }
    if (r.quick) {
        // Partita rapida: si perde solo il piano in corso e si riparte dal suo inizio.
        g.log("floor_lost", {{"reason", reason}, {"score_lost", r.score()}, {"tokens_lost", r.tokens_earned}, {"floor", r.floor}});
        r.score_unlocked = r.score_locked = 0;
        r.tokens_earned = r.megatokens_earned = 0;
        r.max_hearts -= r.borrowed; // il piano riparte: il prestito e gli attivi di una volta per piano con lui
        r.borrowed = 0;
        r.crimson_floor = r.false_redemption_floor = -1;
        r.hearts = r.max_hearts;
        r.floor_damage = 0;
        r.node = -1;
        r.node_done = true;
        r.phase = Phase::Checkpoint;
        reset_between(r);
        r.alarm_start = r.last_chance = 0;
        r.absence_seconds = 0; // il piano si riprova con le sue assenze
        r.end_reason = reason;
        if (events) events->push_back({EventType::FloorLost});
        return;
    }
    r.phase = Phase::Lost;
    r.alarm_start = r.last_chance = 0;
    r.end_reason = reason;
    g.profile->runs_lost++;
    g.log("run_lost", {{"reason", reason}, {"score_lost", r.score()}, {"tokens_lost", r.tokens_earned},
                       {"megatokens_lost", r.megatokens_earned}, {"rooms", r.rooms_cleared}});
    if (events) events->push_back({EventType::RunLost});
}

void complete(Game& g, double now) {
    Run& r = g.run;
    r.phase = Phase::Completed;
    g.profile->score += r.score();
    g.profile->tokens += r.tokens_earned;
    g.profile->megatokens += r.megatokens_earned;
    g.profile->runs_completed++;
    g.log("run_completed", {{"score", r.score()}, {"tokens", r.tokens_earned}, {"megatokens", r.megatokens_earned},
                            {"rooms", r.rooms_cleared}, {"deaths", r.deaths}, {"lap", r.lap},
                            {"minutes", (now - r.started_at) / 60}});
}

void die(Game& g, std::vector<Event>& events) {
    Run& r = g.run;
    if (r.has("teschio_oro")) gain(g, {Goods::Chest, "", 1}, nullptr); // resta anche se Golden requiem annulla la morte
    double lost = r.score_unlocked / 2;
    if (r.has("sigillo") && !r.sigil_used) {
        r.sigil_used = true; // il Sigillo infernale prende il colpo una volta per run
        lost = 0;
    }
    r.score_locked += r.score_unlocked - lost;
    r.score_unlocked = 0;
    r.hearts = r.max_hearts;
    r.deaths++;
    g.log("death", {{"score_lost", lost}, {"score_locked", r.score_locked}});
    events.push_back({EventType::Death, lost});
}

// Toglie mezzo cuore, a meno che la Piuma (il primo di un boss) o lo Scudo (il primo del piano) non lo assorbano. Gestisce
// la morte. Un mezzo cuore perso davvero conta come danno del piano
void lose_half(Game& g, std::vector<Event>& events) {
    Run& r = g.run;
    if (r.has("piuma") && r.in_room && r.room.boss && !r.room.feather_used) {
        r.room.feather_used = true;
        events.push_back({EventType::ShieldUsed});
        g.log("feather_used", {{"floor", r.floor}});
        return;
    }
    if (r.has("scudo") && r.shield_floor != r.floor) {
        r.shield_floor = r.floor;
        events.push_back({EventType::ShieldUsed});
        g.log("shield_used", {{"floor", r.floor}});
        return;
    }
    r.hearts--;
    if (r.in_room) r.room.damage++;
    r.floor_damage++;
    r.node_damage++;
    events.push_back({EventType::HalfHeartLost});
    g.log("half_heart_lost", {{"hearts", r.hearts}});
    if (r.hearts <= 0 && r.final_boss) {
        // Contro il boss finale non si risorge: la sfida è persa (si può ritentare)
        lose(g, "Il Demiurgo ti ha sconfitto", 0, &events);
        return;
    }
    if (r.hearts <= 0) die(g, events);
}

} // namespace

std::vector<Node> penitence_floor(uint64_t seed, int floor, const Node& boss) {
    Rng rng(seed, 31);
    int rooms = rng.irange(5, 6), mid = rooms / 2;
    std::vector<Node> out;
    auto push = [&](NodeType type) {
        Node n;
        n.type = type;
        n.layer = int(out.size());
        n.lane = 1.5f;
        n.roll = float(rng.uniform());
        if (type == NodeType::Enemy && n.layer > 0)
            n.hardcore = rng.chance(std::min(kHardcoreRoomMax, kHardcoreRoomBase + kHardcoreRoomPerFloor * floor));
        if (!out.empty()) out.back().next = {int(out.size())};
        out.push_back(n);
    };
    for (int i = 0; i < rooms; ++i) {
        if (i == mid) push(NodeType::Break);
        push(NodeType::Enemy);
    }
    push(NodeType::Break);
    Node b = boss;
    b.layer = int(out.size());
    b.next.clear();
    out.back().next = {int(out.size())};
    out.push_back(b);
    return out;
}

bool angel_appears(const Run& r) {
    if (r.room.boss && r.room.damage > 0) return false;
    if (r.floor_damage == 0) return true;
    Rng arng(r.seed, kSaltAngel + 7 + uint64_t(r.floor) + 1000 * uint64_t(r.lap));
    return arng.chance(r.has("quadrifoglio") ? kAngelLuckyChance : kAngelChance);
}

// Un colpo da halves mezzi cuori (un errore, un BANG, il tempo scaduto). Holy mantle para il primo colpo di ogni nodo,
// intero; se no passa mezzo cuore alla volta da Piuma e Scudo. I prezzi (il mendicante del sangue) non sono colpi
void lose_hit(Game& g, std::vector<Event>& events, int halves) {
    Run& r = g.run;
    if (halves <= 0) return;
    if (r.has("holy_mantle") && r.mantle_used != r.nodes_entered) {
        r.mantle_used = r.nodes_entered;
        events.push_back({EventType::ShieldUsed});
        g.log("mantle_used", {{"floor", r.floor}, {"halves", halves}});
        return;
    }
    for (int i = 0; i < halves && r.phase != Phase::Lost; ++i) lose_half(g, events);
}

namespace {

// Le scelte dell'angel room, estratte quando compare (§10.3)
void open_angel(Run& r) {
    r.angel = true;
    r.angel_taken = -1;
    r.exploded.clear(); // la statua dell'angelo è intera
    int count = r.has("more_options") ? 3 : 2;
    r.angel_offer = angel_offers(mix64(r.seed ^ (kSaltAngel + uint64_t(r.floor))), r.all_items(), r.seen_items, r.angel_offered, count);
    for (const Offer& o : r.angel_offer) {
        if (o.kind != Goods::Item) continue;
        r.saw(o.item);
        const ItemDef* d = item_def(o.item);
        if (d && d->active && std::find(r.angel_offered.begin(), r.angel_offered.end(), o.item) == r.angel_offered.end())
            r.angel_offered.push_back(o.item);
    }
}

// Risolve il nodo corrente; dopo il boss si passa al piano successivo. Ritorna false se la run è finita.
bool advance(Run& r) {
    r.node_done = true;
    const Node* n = r.floor < int(r.floors.size()) && r.node >= 0 && r.node < int(r.floors[r.floor].size())
                        ? &r.floors[r.floor][r.node]
                        : nullptr;
    bool boss_done = n && n->type == NodeType::Boss; // n non vale più se la partita rapida aggiunge piani
    if (boss_done) {
        // L'angel room: sempre senza danni nel piano, al 50% con danni fuori dal boss, mai con danni nel boss
        bool appears = r.room.boss && angel_appears(r);
        r.floor++;
        r.floor_damage = 0;
        if (r.borrowed > 0) { // King crimson: finito il piano i cuori in prestito se ne vanno, con quello che contenevano
            r.max_hearts -= r.borrowed;
            r.hearts = std::min(r.hearts, r.max_hearts);
            r.borrowed = 0;
        }
        if (appears) open_angel(r);
        r.node = -1;
        r.shop.clear();
        r.treasure.clear();
        if (r.has("abaco")) r.coins += std::min(5, r.coins / 10); // gli interessi del piano
        // Le maledizioni prese nel piano colpiscono questo (all'ultimo piano si perdono)
        r.curses = r.curses_next;
        r.curses_next = 0;
    }
    if (r.quick && r.run_topic.empty() && r.floor >= int(r.floors.size())) {
        // La partita rapida non finisce con i piani ma con il materiale: se ne generano altri.
        for (auto& f : generate_floors(mix64(r.seed + r.floors.size()), 1, int(r.floors.size()))) r.floors.push_back(f);
    }
    // La penitenza rigenera il piano maledetto quando ci si arriva
    if (boss_done && (r.curses & kCursePenitence) && r.floor < int(r.floors.size()) && r.run_topic.empty() && !r.rapid) {
        auto& fl = r.floors[size_t(r.floor)];
        Node boss = fl.back();
        for (const auto& x : fl)
            if (x.type == NodeType::Boss) boss = x;
        fl = penitence_floor(mix64(r.seed ^ (kSaltFloors * 977 + uint64_t(r.floor))), r.floor, boss);
    }
    return r.floor < int(r.floors.size());
}

void checkpoint(Game& g, RoomResult& res);

// Premi comuni a ogni stanza e passaggio al nodo successivo.
void finish_room(Game& g, double now, RoomResult& res) {
    Run& r = g.run;
    Room& room = r.room;
    res.kind = room.kind;
    res.boss = room.boss;
    res.hidden_seconds = room.hidden_seconds;
    res.not_studied = room.not_studied;
    // Non essersi distratti vale un bonus sullo score della stanza, che si somma agli altri (bocciati niente premi)
    if (!(res.exam && res.grade < kPassGrade - 1e-9)) res.focus_bonus = res.score_gain * room_focus_bonus(r, room.distraction);
    // Hardcore e Patto di sangue: più score
    if (room.hardcore) res.bonus += res.score_gain * kHardcoreScoreBonus, res.score_gain *= 1 + kHardcoreScoreBonus;
    if (r.has("patto_sangue")) res.bonus += res.score_gain * kBloodPactBonus, res.score_gain *= 1 + kBloodPactBonus;
    res.score_gain += res.focus_bonus;
    // Token dal tempo di studio vero (non più di due volte la stima), più uno per il boss
    double studied = res.not_studied ? 0 : res.actual_seconds / 60.0;
    if (room.est_minutes > 0) studied = std::min(studied, room.est_minutes * 2);
    r.token_bank += studied;
    res.tokens = int(r.token_bank / kMinutesPerToken);
    r.token_bank -= res.tokens * kMinutesPerToken;
    if (room.boss) res.tokens += r.has("zoccolo") ? 3 : 1;
    bool elite = !res.not_studied && room.size == RoomSize::Big && !room.boss; // la stanza grande è un'élite: una cassa in più
    if (r.final_boss) res.tokens = res.final_won ? 5 : 0; // la sfida al Demiurgo: 5 token e il megatoken se si vince
    // L'Enigmista: bocciati niente premi (restano i minuti di studio); promossi, premi a salire col voto (18: metà,
    // 30: una volta e mezzo, e la cassa assicurata)
    double reward = 1;
    if (room.exam) {
        bool pass = res.grade >= kPassGrade - 1e-9;
        reward = pass ? 0.5 + (res.grade - kPassGrade) / (30 - kPassGrade) : 0;
        int boss_tokens = r.has("zoccolo") ? 3 : 1;
        res.tokens -= boss_tokens; // i token del boss li dà il voto
        if (pass) res.tokens += int(std::lround(boss_tokens * (1 + 2 * (res.grade - kPassGrade) / (30 - kPassGrade))));
        if (!pass) r.token_bank += res.tokens * kMinutesPerToken, res.tokens = 0; // i minuti restano per i prossimi token
    }
    if (res.not_studied) reward = 0, res.tokens = 0;
    Rng drop(r.seed, kSaltDrop + uint64_t(r.rooms_cleared));
    res.megatoken = drop.chance((room.boss ? kMegatokenChanceBoss : room.size == RoomSize::Big ? kMegatokenChanceBig : kMegatokenChance) * reward);

    if (r.has("quadrifoglio")) res.megatoken = res.megatoken || drop.chance((room.boss ? kMegatokenChanceBoss : kLuckyMegatoken) * reward);
    if (r.final_boss) res.megatoken = res.final_won;

    // Coins: un po' per ogni stanza, di più per i minuti, le risposte giuste e il boss (non nella sfida al Demiurgo)
    if (r.final_boss) reward = 0;
    double coins = 1 + res.actual_seconds / 60.0 / kCoinMinutes + drop.irange(0, 1) + res.correct + (room.boss ? kBossCoins : 0);
    if (r.has("calamita")) coins *= kMagnetCoins;
    if (r.has("corno")) coins *= 2;
    coins *= g.coin_multiplier * reward;
    res.coins = int(std::lround(coins));
    r.coins += res.coins;

    // Drop: pickup e contenitori
    bool lucky = r.has("quadrifoglio");
    double luck = lucky ? kLuckyContainers : 1.0;
    auto drop_one = [&](Goods kind, int amount) { gain(g, {kind, "", amount}, &res.loot); };
    if (drop.chance(kPickupChance * reward)) {
        double x = drop.uniform();
        drop_one(x < 0.3 ? Goods::Heart : x < 0.55 ? Goods::Key : x < 0.8 ? Goods::Bomb : Goods::Battery, 1);
    }
    if (drop.chance((room.boss ? kSackChanceBoss : kSackChance) * luck * reward)) drop_one(Goods::Sack, 1);
    bool lode = room.exam && res.grade >= 30 - 1e-9;
    if (elite || lode || drop.chance((room.boss ? kChestChanceBoss : kChestChance) * luck * reward)) drop_one(Goods::Chest, 1);
    if (drop.chance((room.boss ? kVaultChanceBoss : kVaultChance) * luck * reward)) drop_one(Goods::Vault, 1);

    r.score_unlocked += res.score_gain;
    r.tokens_earned += res.tokens;
    if (res.megatoken) r.megatokens_earned++;
    r.rooms_cleared++;
    if (!res.not_studied) {
        if (r.has("salvadanaio") && r.rooms_cleared % 4 == 0) r.tokens_earned++, res.tokens++;
        if (r.has("aureola") && r.hearts < r.max_hearts) r.hearts++;
        if (r.has("camomilla") && r.room.distraction == 0 && r.hearts < r.max_hearts) r.hearts++; // stanza senza distrazioni
        for (int s = 0; s < 2; ++s) // ogni stanza ricarica tutti gli slot
            if (!r.slot_item(s).empty()) r.slot_charge(s) = std::min(active_max_charge(r, s), r.slot_charge(s) + 1);
        g.profile->total_study_seconds += res.actual_seconds + res.correction_study;
        r.study_seconds += res.actual_seconds + res.correction_study;
        g.profile->rooms_cleared++;
    }
    r.emergency_streak = 0;
    r.in_room = false;

    res.card.score = res.score_gain;
    res.card.tokens = res.tokens;
    res.card.megatoken = res.megatoken;
    g.card(res.card);
    g.log("room_cleared", {{"world", r.world_dir}, {"room", res.card.id}, {"kind", int(room.kind)}, {"boss", room.boss}, {"from_page", room.from_page},
                           {"to_page", room.to_page}, {"exercises", room.exercises}, {"correct", res.correct},
                           {"actual_seconds", res.actual_seconds}, {"correction_seconds", res.correction_seconds}, {"correction_study_seconds", res.correction_study},
                           {"hidden_seconds", room.hidden_seconds},
                           {"est_minutes", room.est_minutes}, {"beaten", res.beaten}, {"halves_lost", room.halves_lost},
                           {"score", res.score_gain}, {"tokens", res.tokens}, {"megatoken", res.megatoken},
                           {"coins", res.coins}, {"loot", res.loot.size()}, {"not_studied", res.not_studied}});

    int floor_before = r.floor;
    if (!r.run_topic.empty() && !material_over(g)) plan_topic_map(g); // la mappa segue il materiale che resta
    // La partita rapida: finito il materiale, l'ultima sfida è l'Enigmista, su un piano tutto suo (se c'è da chiedergli;
    // con gli switch niente esami)
    if (r.quick && r.run_topic.empty() && !r.final_floor && !r.read_exercises && !r.theory_only && material_over(g) && !available_exercises(*g.world, *g.progress).empty()) {
        r.node_done = true;
        r.floors.push_back({Node{NodeType::Boss, RoomSize::Big, 0, 1.5f, {}, 0.f}});
        r.floor = int(r.floors.size()) - 1;
        r.node = -1;
        r.final_floor = true;
        r.shop.clear();
        r.treasure.clear();
        checkpoint(g, res);
    } else if (bool rapid_done = r.rapid && r.node + 1 >= int(r.floors[size_t(r.floor)].size()); !advance(r) || material_over(g) || r.final_floor || rapid_done) { // dopo l'Enigmista la partita rapida è finita, dopo l'ultima stanza la run rapida
        complete(g, now);
        res.run_completed = true;
    } else if (r.quick && r.floor != floor_before) {
        checkpoint(g, res);
    } else {
        r.phase = Phase::Intermezzo;
        reset_between(r);
        r.between.start(now);
    }
}

// Partita rapida: a fine piano lo score viene incassato e si può salvare e uscire.
void checkpoint(Game& g, RoomResult& res) {
    Run& r = g.run;
    res.checkpoint = true;
    res.cashed = r.score();
    r.cashed += r.score();
    g.profile->score += r.score();
    g.profile->tokens += r.tokens_earned;
    g.profile->megatokens += r.megatokens_earned;
    g.log("checkpoint", {{"score", r.score()}, {"tokens", r.tokens_earned}, {"megatokens", r.megatokens_earned}, {"floor", r.floor}});
    r.score_unlocked = r.score_locked = 0;
    r.tokens_earned = r.megatokens_earned = 0;
    r.checkpoints++;
    r.phase = Phase::Checkpoint;
    reset_between(r);
    r.end_reason.clear();
}

void start_break(Run& r, BreakKind kind, double seconds, Phase back, double now) {
    r.phase = Phase::Break;
    r.break_kind = kind;
    r.break_start = now;
    r.break_seconds = seconds;
    r.alarm_start = r.last_chance = 0;
    r.break_return = back;
}

} // namespace

bool Run::has(const std::string& item) const {
    return active == item || active2 == item || std::find(items.begin(), items.end(), item) != items.end();
}

std::vector<std::string> Run::all_items() const {
    std::vector<std::string> out = items;
    if (!active.empty()) out.push_back(active);
    if (!active2.empty()) out.push_back(active2);
    return out;
}

void Run::saw(const std::string& item) {
    if (!item.empty() && std::find(seen_items.begin(), seen_items.end(), item) == seen_items.end()) seen_items.push_back(item);
}

std::vector<std::string> Run::unavailable_items() const {
    std::vector<std::string> out = all_items();
    for (const Offer& o : shop)
        if (o.kind == Goods::Item && !o.sold) out.push_back(o.item);
    out.insert(out.end(), treasure.begin(), treasure.end());
    for (const DevilDeal& d : devil)
        if (!d.taken) out.push_back(d.item);
    for (const auto* offers : {&angel_offer, &secret_offer})
        for (const Offer& o : *offers)
            if (o.kind == Goods::Item) out.push_back(o.item);
    out.insert(out.end(), pending_active.begin(), pending_active.end());
    return out;
}

std::string room_id(const Run& r) { return std::to_string(r.seed) + "_" + std::to_string(r.rooms_generated); }

const Node* Run::current_node() const {
    if (node_done || floor >= int(floors.size()) || node < 0 || node >= int(floors[floor].size())) return nullptr;
    return &floors[floor][node];
}

std::vector<int> Run::choices() const {
    std::vector<int> out;
    if (!node_done || floor >= int(floors.size())) return out;
    const auto& fl = floors[floor];
    if (node < 0) {
        for (int i = 0; i < int(fl.size()); ++i)
            if (fl[i].layer == 0) out.push_back(i);
    } else {
        out = fl[node].next;
    }
    return out;
}

namespace {

// Quanto costa un nodo (minuti di studio, in stanze) e quanto vale (premi, riposo, occasioni): servono a
// confrontare le strade di un bivio.
double node_effort(const Node& n) { return n.type == NodeType::Enemy ? (n.size == RoomSize::Big ? 2 : 1) : 0; }
double node_value(const Node& n) {
    switch (n.type) {
    case NodeType::Enemy: return n.size == RoomSize::Big ? 3 : 0.5; // la grande è un'élite: una cassa in più
    case NodeType::Treasure: return 2;
    case NodeType::Shop:
    case NodeType::Devil:
    case NodeType::Gamble: return 1.5; // la sala giochi vale più di un evento: si gioca quanto si vuole
    case NodeType::Event:
    case NodeType::Bedroom: // vale quanto un evento
    case NodeType::Break: return 1;
    case NodeType::Boss: return 0;
    }
    return 0;
}
int node_key(const Node& n) { return int(n.type) * 2 + (n.type == NodeType::Enemy && n.size == RoomSize::Big); }

constexpr int kMapLayers = 10, kMapRest = kMapLayers - 2; // 0: prima stanza; 8: break room; 9: boss

// La forma di un piano, prima dei tipi: i percorsi completi e, per ogni bivio, le coppie di strade alternative
// (dal bivio al primo nodo in cui si riuniscono, esclusi).
struct MapShape {
    std::vector<Node> nodes;
    std::vector<int> free; // nodi a cui assegnare un tipo
    std::vector<std::vector<int>> paths;
    std::vector<std::pair<std::vector<int>, std::vector<int>>> forks;
};

void analyze(MapShape& m);

// La forma di un piano (§4.3): dalla prima stanza partono 2 o 3 strade separate, che non si toccano più fino alla
// break room finale (niente scorciatoie da una strada all'altra). Dentro una strada ci può essere un rombo: un bivio
// che si richiude dopo 2-3 nodi. Il piano 0 è il più semplice (2 strade, nessun rombo); poi strade e rombi crescono.
void map_shape(Rng& rng, int floor, MapShape& m) {
    auto& nodes = m.nodes;
    nodes.clear();
    auto add = [&](int L, float lane) {
        Node n;
        n.layer = L;
        n.lane = lane;
        nodes.push_back(n);
        return int(nodes.size()) - 1;
    };
    int routes = floor == 0 ? 2 : floor == 1 ? rng.irange(2, 3) : 3;
    int diamonds = floor == 0 ? 0 : floor == 1 ? 1 : floor == 2 ? rng.irange(1, 2) : 2;
    const std::vector<float> centers = routes == 2 ? std::vector<float>{0.75f, 2.75f} : std::vector<float>{0.5f, 1.75f, 3.0f};
    // Rombi su strade diverse: dallo strato a al b le due metà, chiuse dagli strati a-1 e b+1 (dentro la strada)
    std::vector<std::pair<int, int>> diamond(size_t(routes), {-1, -1});
    std::vector<int> order(static_cast<size_t>(routes));
    for (int r = 0; r < routes; ++r) order[size_t(r)] = r;
    for (int r = routes - 1; r > 0; --r) std::swap(order[size_t(r)], order[size_t(rng.irange(0, r))]);
    for (int d = 0; d < std::min(diamonds, routes); ++d) {
        int len = rng.irange(2, 3), a = rng.irange(2, kMapRest - 2 - len);
        diamond[size_t(order[size_t(d)])] = {a, a + len - 1};
    }
    int start = add(0, 1.5f); // una sola prima stanza: due partenze uguali non sono una scelta
    std::set<std::pair<int, int>> edges;
    std::vector<std::vector<int>> last(static_cast<size_t>(routes)); // nodi dello strato precedente, per strada
    for (int r = 0; r < routes; ++r) last[size_t(r)] = {start};
    for (int L = 1; L < kMapRest; ++L)
        for (int r = 0; r < routes; ++r) {
            auto [a, b] = diamond[size_t(r)];
            bool split = L >= a && L <= b;
            std::vector<int> here;
            if (split) here = {add(L, centers[size_t(r)] - 0.45f), add(L, centers[size_t(r)] + 0.45f)};
            else here = {add(L, centers[size_t(r)])};
            const auto& prev = last[size_t(r)];
            if (prev.size() == 2 && here.size() == 2) edges.insert({prev[0], here[0]}), edges.insert({prev[1], here[1]});
            else
                for (int x : prev)
                    for (int y : here) edges.insert({x, y});
            last[size_t(r)] = here;
        }
    // Prima del boss una break room sola, in mezzo: due pause uguali non sarebbero una scelta
    int rest = add(kMapRest, 1.5f), boss = add(kMapLayers - 1, 1.5f);
    for (const auto& l : last)
        for (int x : l) edges.insert({x, rest});
    edges.insert({rest, boss});
    nodes[size_t(start)].type = NodeType::Enemy;
    nodes[size_t(rest)].type = NodeType::Break;
    nodes[size_t(boss)].type = NodeType::Boss;
    nodes[size_t(boss)].size = RoomSize::Big;
    for (const auto& [x, y] : edges) nodes[size_t(x)].next.push_back(y);
    for (auto& n : nodes) std::sort(n.next.begin(), n.next.end());
    m.free.clear();
    for (int i = 0; i < int(nodes.size()); ++i)
        if (nodes[size_t(i)].layer > 0 && nodes[size_t(i)].layer < kMapRest) m.free.push_back(i);
    analyze(m);
}

// Percorsi completi e strade alternative di ogni bivio, dalla forma dei nodi
void analyze(MapShape& m) {
    const auto& nodes = m.nodes;
    // Percorsi completi
    m.paths.clear();
    std::vector<int> cur;
    std::function<void(int)> walk = [&](int i) {
        cur.push_back(i);
        if (nodes[size_t(i)].next.empty()) m.paths.push_back(cur);
        for (int k : nodes[size_t(i)].next) walk(k);
        cur.pop_back();
    };
    for (int i = 0; i < int(nodes.size()); ++i)
        if (nodes[size_t(i)].layer == 0) walk(i);
    // Strade alternative di ogni bivio, fino al primo nodo comune
    auto reach = [&](int from) {
        std::vector<bool> r(nodes.size(), false);
        std::function<void(int)> go = [&](int i) {
            if (r[size_t(i)]) return;
            r[size_t(i)] = true;
            for (int k : nodes[size_t(i)].next) go(k);
        };
        go(from);
        return r;
    };
    auto routes = [&](int from, int to) {
        std::vector<std::vector<int>> out;
        std::vector<int> path;
        std::function<void(int)> go = [&](int i) {
            if (i == to) {
                out.push_back(path);
                return;
            }
            if (nodes[size_t(i)].layer >= nodes[size_t(to)].layer) return;
            path.push_back(i);
            for (int k : nodes[size_t(i)].next) go(k);
            path.pop_back();
        };
        go(from);
        return out;
    };
    m.forks.clear();
    for (const auto& n : nodes)
        for (size_t x = 0; x < n.next.size(); ++x)
            for (size_t y = x + 1; y < n.next.size(); ++y) {
                auto ra = reach(n.next[x]), rb = reach(n.next[y]);
                int merge = -1;
                for (int i = 0; i < int(nodes.size()); ++i)
                    if (ra[size_t(i)] && rb[size_t(i)] && (merge < 0 || nodes[size_t(i)].layer < nodes[size_t(merge)].layer)) merge = i;
                for (const auto& pa : routes(n.next[x], merge))
                    for (const auto& pb : routes(n.next[y], merge))
                        if (m.forks.size() < 600) m.forks.emplace_back(pa, pb);
            }
}

// Quanto una mappa viola le regole (0: valida). Su ogni percorso da 5 a 6 stanze (al più 8 contando doppie le
// grandi), una pausa almeno ogni 3 stanze (le grandi contano doppio), un solo
// shop e, prima della break room finale, un nodo che non è una stanza; niente due pause, shop, tesori o sale giochi
// di fila. A ogni bivio le strade alternative si equivalgono: a parità di
// studio valgono uguale (e non sono la stessa cosa), e quella che chiede più studio dà di più.
double map_penalty(const MapShape& m) {
    const auto& nodes = m.nodes;
    double p = 0;
    for (const auto& path : m.paths) {
        int rooms = 0, since = 0, shops = 0;
        double study = 0;
        const Node* prev = nullptr;
        for (int i : path) {
            const Node& n = nodes[size_t(i)];
            if (n.type == NodeType::Boss) break;
            if (n.type == NodeType::Shop && ++shops > 1) p += 6; // un solo shop per strada
            if (n.type == NodeType::Break) since = 0;
            else if (n.type == NodeType::Enemy) {
                // Una stanza grande conta doppio: è il doppio dello studio
                rooms++;
                study += node_effort(n);
                since += int(node_effort(n));
                if (since > 3) p += 10;
            }
            if (prev && prev->type == n.type && n.type != NodeType::Enemy && n.type != NodeType::Event) p += 6;
            // L'ultimo nodo di ogni strada, prima della break room comune, è un premio o un'occasione, non studio
            if (n.layer == kMapRest - 1 && (n.type == NodeType::Enemy || n.type == NodeType::Break)) p += 10;
            prev = &n;
        }
        if (rooms < 5) p += 10 * (5 - rooms);
        if (rooms > 6) p += 10 * (rooms - 6);
        if (study > 8) p += 10 * (study - 8); // al più l'equivalente di 8 stanze normali per piano
    }
    for (const auto& [a, b] : m.forks) {
        double ea = 0, eb = 0, va = 0, vb = 0;
        std::vector<int> ka, kb;
        for (int i : a) ea += node_effort(nodes[size_t(i)]), va += node_value(nodes[size_t(i)]), ka.push_back(node_key(nodes[size_t(i)]));
        for (int i : b) eb += node_effort(nodes[size_t(i)]), vb += node_value(nodes[size_t(i)]), kb.push_back(node_key(nodes[size_t(i)]));
        if (ea < eb) std::swap(ea, eb), std::swap(va, vb);
        if (ea == eb) {
            std::sort(ka.begin(), ka.end());
            std::sort(kb.begin(), kb.end());
            if (ka == kb) p += 4;                                  // la stessa cosa: scelta finta
            else if (std::fabs(va - vb) > 0.5) p += 1 + 3 * (std::fabs(va - vb) - 0.5); // una delle due è meglio e basta
        } else if (va - vb < 0.75 * (ea - eb)) {
            p += 1 + 3 * (0.75 * (ea - eb) - (va - vb)); // più studio senza più premi
        }
    }
    int shops = 0, devils = 0;
    for (const auto& n : nodes) shops += n.type == NodeType::Shop, devils += n.type == NodeType::Devil;
    if (shops == 0) p += 8;
    if (devils > 1) p += 10 * (devils - 1);
    return p;
}

// Quanto il miscuglio dei tipi si allontana da quello voluto per il piano: élite e premi crescono di piano in piano
// (il primo è il più tranquillo), le pause restano poche. Non è una regola: a parità di regole rispettate si preferisce
// la mappa più vicina.
double map_mix(const MapShape& m, int floor) {
    double xl = 0, rests = 0, treasures = 0, free = double(m.free.size());
    for (int i : m.free) {
        const Node& n = m.nodes[size_t(i)];
        xl += n.type == NodeType::Enemy && n.size == RoomSize::Big;
        rests += n.type == NodeType::Break;
        treasures += n.type == NodeType::Treasure;
    }
    double xl_max = std::min(0.22, 0.10 + 0.04 * floor);
    double mix = 10 * std::max(0.0, xl / free - xl_max) + 10 * std::max(0.0, rests / free - 0.16);
    if (floor == 0) mix += 0.5 * std::max(0.0, treasures - 1); // primo piano: al più un tesoro
    else if (treasures == 0) mix += 0.5;
    return mix;
}

// Un piano (§4.3): la forma viene da map_shape; i tipi dei nodi liberi si sistemano con una ricerca locale (ricottura
// simulata) che toglie le violazioni di map_penalty e avvicina il miscuglio a map_mix. Si provano più forme e si
// tiene la migliore.
std::vector<Node> generate_floor(Rng& rng, int floor) {
    struct Kind { NodeType type; bool big; double w; };
    double loot = std::min(1.5, 0.6 + 0.3 * floor); // premi più frequenti man mano che si sale
    const Kind kinds[] = {{NodeType::Enemy, false, 0.45},
                          {NodeType::Enemy, true, std::min(0.2, 0.08 + 0.03 * floor)},
                          {NodeType::Event, false, 0.12},
                          {NodeType::Break, false, 0.13},
                          {NodeType::Treasure, false, 0.06 * loot},
                          {NodeType::Shop, false, 0.05},
                          {NodeType::Gamble, false, 0.05 * loot},
                          {NodeType::Devil, false, 0.03 * loot},
                          {NodeType::Bedroom, false, 0.05 * loot}}; // come la sala giochi
    auto allowed = [&](const Kind& k, int L) {
        if (k.type == NodeType::Break && (L < 2 || L > kMapRest - 2)) return false; // non subito, non prima della pausa finale
        if (k.type == NodeType::Enemy && L == kMapRest - 1) return false;           // prima della pausa finale, un premio
        if (k.type == NodeType::Shop && L < 2) return false;
        if (k.type == NodeType::Devil && (floor == 0 || L < 3)) return false;      // niente diavolo al primo piano
        if (k.type == NodeType::Bedroom && L < 2) return false;                     // dal terzo strato
        return true;
    };
    auto draw = [&](Node& n) {
        double total = 0;
        for (const auto& k : kinds)
            if (allowed(k, n.layer)) total += k.w;
        double x = rng.uniform() * total;
        for (const auto& k : kinds) {
            if (!allowed(k, n.layer)) continue;
            if (x < k.w || &k == &kinds[std::size(kinds) - 1]) {
                n.type = k.type;
                n.size = k.big ? RoomSize::Big : RoomSize::Normal;
                return;
            }
            x -= k.w;
        }
    };
    std::vector<Node> best;
    double best_p = 1e18;
    for (int shape = 0; shape < 16 && best_p > 0.3; ++shape) {
        MapShape m;
        map_shape(rng, floor, m);
        for (int i : m.free) draw(m.nodes[size_t(i)]);
        auto cost = [&] { return 100 * map_penalty(m) + map_mix(m, floor); };
        double cur = cost();
        constexpr int kSteps = 2500;
        for (int step = 0; step < kSteps && cur > 0.3; ++step) {
            Node& n = m.nodes[size_t(m.free[size_t(rng.irange(0, int(m.free.size()) - 1))])];
            Node old = n;
            draw(n);
            double next = cost();
            double temp = 2.0 * (1.0 - double(step) / kSteps) + 0.05;
            if (next <= cur || rng.chance(std::exp((cur - next) / temp))) cur = next;
            else n = old;
        }
        if (cur < best_p) best_p = cur, best = m.nodes;
    }
    for (auto& n : best) {
        n.roll = float(rng.uniform());
        // Hardcore più frequente di piano in piano
        if (n.type == NodeType::Enemy && n.layer > 0) n.hardcore = rng.chance(std::min(kHardcoreRoomMax, kHardcoreRoomBase + kHardcoreRoomPerFloor * floor));
        else if (n.type == NodeType::Boss) n.hardcore = rng.chance(std::min(kHardcoreBossMax, kHardcoreBossBase + kHardcoreBossPerFloor * floor));
    }
    return best;
}

} // namespace

double map_penalty(const std::vector<Node>& floor) {
    MapShape m;
    m.nodes = floor;
    analyze(m);
    return map_penalty(m);
}

std::vector<std::vector<Node>> generate_floors(uint64_t seed, int count, int first) {
    Rng rng(seed, kSaltFloors);
    std::vector<std::vector<Node>> floors;
    for (int f = 0; f < std::max(1, count); ++f) floors.push_back(generate_floor(rng, first + f));
    return floors;
}

void start_run(Game& g, uint64_t seed, int lap, double now, bool quick, const Run* carry, int floors) {
    Run r;
    if (carry) {
        // Victory lap: si tengono oggetti, coins e pickup (§4.4)
        r.coins = carry->coins;
        r.keys = carry->keys;
        r.bombs = carry->bombs;
        r.items = carry->items;
        r.active = carry->active;
        r.charge = carry->charge;
        r.active2 = carry->active2;
        r.charge2 = carry->charge2;
        r.max_hearts = carry->max_hearts;
        r.hearts = carry->max_hearts;
        r.study_seconds = carry->study_seconds; // il cronometro della run continua nei victory lap
        r.read_exercises = carry->read_exercises;
        r.seen_items = carry->seen_items;
        r.theory_only = carry->theory_only;
    }
    if (!carry) r.keys = r.bombs = 1; // per avere subito un'occasione di usarle
    r.seed = seed;
    r.lap = lap;
    r.quick = quick;
    r.world_dir = g.world->dir;
    r.started_at = now;
    r.floors = generate_floors(seed, quick ? 1 : floors);
    // Una partita rapida con il materiale già finito ma senza platino: si va dritti dall'Enigmista
    if (quick && !carry && world_exhausted(*g.world, *g.progress) && !available_exercises(*g.world, *g.progress).empty()) {
        r.floors = {{Node{NodeType::Boss, RoomSize::Big, 0, 1.5f, {}, 0.f}}};
        r.final_floor = true;
    }
    r.phase = Phase::Intermezzo;
    r.between.start(now);
    g.run = r;
    g.log("run_started", {{"seed", seed}, {"lap", lap}, {"world", g.world->dir}, {"quick", quick}});
}

void start_rapid_run(Game& g, uint64_t seed, double now, int rooms) {
    start_run(g, seed, 0, now, false, nullptr, 1);
    Run& r = g.run;
    r.rapid = true;
    Rng rng(seed, kSaltRapidMap);
    std::vector<Node> line;
    auto add = [&](NodeType type) {
        Node n;
        n.type = type;
        n.size = RoomSize::Normal;
        n.layer = int(line.size());
        n.lane = 1.5f;
        n.roll = float(rng.uniform());
        if (!line.empty()) line.back().next = {int(line.size())};
        line.push_back(n);
    };
    for (int i = 0; i < std::clamp(rooms, 1, kRapidMaxRooms); ++i) {
        if (i > 0 && i % 3 == 0) add(NodeType::Break);
        add(NodeType::Enemy);
    }
    r.floors = {line};
    g.log("run_rapid", {{"rooms", rooms}, {"world", r.world_dir}});
}

bool topic_has_material(const World& w, const WorldProgress& p, const std::string& topic) {
    if (next_topic_page(w, p, topic) < int(w.pages.size())) return true;
    for (const auto& e : w.exercises) {
        if (!e.core || e.generated || exercise_topic(w, e) != topic) continue;
        if (!exercise_solved(p, e.id)) return true;
    }
    return false;
}

std::vector<NodeType> topic_plan(double theory, double exercises, bool after_normal, bool theory_boss) {
    std::vector<NodeType> plan;
    auto left = [&] { return theory + exercises > 1e-6; };
    // Una normale legge prima la teoria; un boss fa prima gli esercizi
    auto normal = [&] {
        plan.push_back(NodeType::Enemy);
        double t = std::min(theory, kTopicRoomMinutes);
        theory -= t, exercises = std::max(0.0, exercises - (kTopicRoomMinutes - t));
    };
    if (!left()) return plan;
    if (!after_normal) normal(); // all'inizio e dopo un boss, una normale
    while (left()) {
        if ((exercises > 1e-6 || theory_boss) && theory + exercises >= kTopicBossMinutes - 1e-6) {
            plan.push_back(NodeType::Boss);
            if (theory_boss) { // un boss di teoria legge prima la teoria
                double t = std::min(theory, kTopicBossMinutes);
                theory -= t, exercises = std::max(0.0, exercises - (kTopicBossMinutes - t));
            } else {
                double e = std::min(exercises, kTopicBossMinutes);
                exercises -= e, theory = std::max(0.0, theory - (kTopicBossMinutes - e));
            }
            if (left()) normal();
        } else { // non basta per un boss: un'ultima normale
            normal();
            break;
        }
    }
    return plan;
}

namespace {

// Il materiale che resta alla run su argomento, in minuti con le velocità di adesso: le pagine non lette dell'argomento e gli
// esercizi essenziali mai fatti giusti e non ancora usati in questa run
void topic_material(const Game& g, double& theory, double& exercises) {
    const World& w = *g.world;
    theory = exercises = 0;
    for (int i = 0; i < int(w.pages.size()); ++i)
        if (w.pages[size_t(i)].topic == g.run.run_topic && !page_read(w, *g.progress, i)) theory += adjusted_minutes(w, *g.progress, i, i + 1);
    if (g.run.theory_only) return;
    double speed = g.run.read_exercises ? kReadFraction * g.progress->read_speed : g.progress->ex_speed;
    for (int i : topic_pool(g, true)) exercises += w.exercises[size_t(i)].est_minutes * speed;
}

// Rifà la mappa da dove si è: tiene i nodi fino a quello appena fatto (o niente, a inizio piano) e mette in fila le
// stanze del piano, con una break room ogni 3 stanze (se ne vengono altre). Un boss chiude il piano: dopo, il successivo
void plan_topic_map(Game& g) {
    Run& r = g.run;
    double theory = 0, exercises = 0;
    topic_material(g, theory, exercises);
    r.floors.resize(size_t(r.floor) + 1);
    std::vector<Node>& here = r.floors[size_t(r.floor)];
    bool done = r.node >= 0 && r.node < int(here.size());
    bool at_boss = done && here[size_t(r.node)].type == NodeType::Boss;
    std::vector<NodeType> plan = topic_plan(theory, exercises, done && !at_boss, r.read_exercises || r.theory_only);
    if (r.node >= 0 && r.node < int(here.size())) here.resize(size_t(r.node) + 1), here.back().next.clear();
    else here.clear();
    size_t f = size_t(r.floor);
    if (at_boss) r.floors.emplace_back(), f++;
    // Le stanze già in mappa (fatte o in corso): la break room cade dopo la terza, la sesta...
    int rooms = 0;
    for (const auto& fl : r.floors)
        for (const auto& n : fl) rooms += n.type == NodeType::Enemy || n.type == NodeType::Boss;
    Rng rng(r.seed, kSaltTopicMap + uint64_t(r.rooms_generated));
    auto add = [&](NodeType type) {
        std::vector<Node>& fl = r.floors[f];
        Node n;
        n.type = type;
        n.size = type == NodeType::Boss ? RoomSize::Big : RoomSize::Normal;
        n.layer = int(fl.size());
        n.lane = 1.5f;
        n.roll = float(rng.uniform());
        if (!fl.empty()) fl.back().next = {int(fl.size())};
        fl.push_back(n);
        if (type == NodeType::Boss) r.floors.emplace_back(), f++;
    };
    for (NodeType type : plan) {
        if (rooms > 0 && rooms % 3 == 0) {
            const std::vector<Node>& fl = r.floors[f];
            bool rested = !fl.empty() && fl.back().type == NodeType::Break;
            if (!rested) add(NodeType::Break);
        }
        add(type);
        rooms++;
    }
    while (r.floors.size() > size_t(r.floor) + 1 && r.floors.back().empty()) r.floors.pop_back();
}

} // namespace

bool start_topic_run(Game& g, uint64_t seed, double now, const std::string& topic) {
    if (!topic_has_material(*g.world, *g.progress, topic)) return false;
    start_run(g, seed, 0, now, true);
    Run& r = g.run;
    r.run_topic = topic;
    r.final_floor = false; // la run su argomento non ha l'Enigmista
    plan_topic_map(g);
    g.log("run_topic", {{"topic", topic}, {"world", r.world_dir}});
    return true;
}

namespace {

Run session_run(Game& g, uint64_t seed, double now, const std::string& topic, bool review) {
    Run r;
    r.seed = seed;
    r.world_dir = g.world->dir;
    r.started_at = now;
    r.session = true;
    r.session_topic = topic;
    r.session_review = review;
    r.rooms_generated = 1;
    r.floors = {{Node{NodeType::Enemy, RoomSize::Normal, 0, 0.5f, {}, 0}}};
    r.node = 0;
    r.node_done = false;
    r.in_room = true;
    r.phase = Phase::Room;
    return r;
}

} // namespace

bool start_theory_session(Game& g, uint64_t seed, double now, const std::string& topic, bool review) {
    const World& w = *g.world;
    Run r = session_run(g, seed, now, topic, review);
    Room room;
    room.kind = RoomKind::Theory;
    room.rate_weight = review ? kRateNone : kRateFull;
    for (int i = 0; i < int(w.pages.size()); ++i)
        if (w.pages[size_t(i)].topic == topic && review == page_read(w, *g.progress, i)) room.pages.push_back(i); // il ripasso: le lette
    if (room.pages.empty()) return false;
    room.from_page = room.pages.front();
    room.to_page = room.pages.back() + 1;
    for (int i : room.pages) room.est_minutes += adjusted_minutes(w, *g.progress, i, i + 1);
    room.clock.start(now);
    r.room = room;
    g.run = r;
    return true;
}

std::string next_session_exercise(const World& w, const WorldProgress& p, const std::string& topic, bool review, double now) {
    // In ordine: per il ripasso prima i non essenziali, poi i generati, poi quelli già giusti; altrimenti il set essenziale
    const Exercise* best = nullptr;
    double best_key = -1e18;
    for (const auto& e : w.exercises) {
        if (exercise_topic(w, e) != topic) continue;
        if (review ? e.core : !e.core || e.generated) continue;
        auto it = p.exercises.find(e.id);
        bool right = it != p.exercises.end() && it->second;
        if (!review && exercise_solved(p, e.id)) continue; // il set essenziale: solo quelli mai fatti giusti
        double key = (right ? -1000 : 0) + (e.generated ? -100 : 0) + exercise_priority(w, p, e, now);
        if (!best || key > best_key) best = &e, best_key = key;
    }
    return best ? best->id : std::string();
}

bool start_exercise_session(Game& g, uint64_t seed, double now, const std::string& topic, const std::string& exercise, bool review) {
    const Exercise* e = g.world->exercise(exercise);
    if (!e) return false;
    Run r = session_run(g, seed, now, topic, review);
    Room room;
    room.kind = RoomKind::Exercises;
    room.rate_weight = kRateFull;
    room.exercises = {exercise};
    room.est_minutes = e->est_minutes * g.progress->ex_speed;
    room.clock.start(now);
    r.room = room;
    g.run = r;
    return true;
}

void start_master_test(Game& g, uint64_t seed, double now, const std::string& topic, const std::vector<std::string>& exercises,
                       const std::vector<int>& points, double minutes, bool challenge) {
    Run r = session_run(g, seed, now, topic, false);
    r.master = true;
    r.challenge = challenge;
    Room room;
    room.kind = RoomKind::Exercises;
    room.boss = true;
    room.size = RoomSize::Big;
    room.exam = true;
    room.revealed = true;
    room.exercises = exercises;
    room.points.assign(points.begin(), points.end());
    room.est_minutes = minutes;
    room.hidden_seconds = minutes * 60;
    room.rate_weight = kRateFull;
    room.clock.start(now);
    r.room = room;
    g.run = r;
}

bool session_page_can_toggle(const Room& room, int page) {
    auto marked = [&](int i) { return std::find(room.pages_read.begin(), room.pages_read.end(), i) != room.pages_read.end(); };
    auto it = std::find(room.pages.begin(), room.pages.end(), page);
    if (it == room.pages.end()) return false;
    if (marked(page)) return std::next(it) == room.pages.end() || !marked(*std::next(it));
    return it == room.pages.begin() || marked(*std::prev(it));
}

bool toggle_session_page(Run& r, int page) {
    if (!session_page_can_toggle(r.room, page)) return false;
    auto& read = r.room.pages_read;
    auto it = std::find(read.begin(), read.end(), page);
    if (it != read.end()) read.erase(it);
    else read.push_back(page);
    return true;
}

void finish_theory_session(Game& g, double now) {
    Run& r = g.run;
    if (!r.session || r.phase != Phase::Room) return;
    r.room.clock.stop(now);
    r.in_room = false;
    if (r.room.pages_read.empty()) { // niente di letto: come se non fosse cominciata
        r.phase = Phase::Completed;
        return;
    }
    const World& w = *g.world;
    r.room.est_minutes = 0;
    for (int i : r.room.pages_read) r.room.est_minutes += adjusted_minutes(w, *g.progress, i, i + 1);
    double end = r.room.closed_at > 0 ? r.room.closed_at : now;
    if (r.room.not_studied) {
        RoomCard c;
        c.kind = kCardNotStudied;
        c.t = now;
        c.id = "sessione_" + std::to_string(int64_t(now));
        c.seconds = r.room.clock.elapsed(end);
        apply_room_card(w, *g.progress, c);
        r.session_card = c;
        r.phase = Phase::SessionEnd;
        return;
    }
    RoomCard c = theory_card_of(w, r.room.pages_read, true);
    c.t = now;
    c.review = r.session_review;
    c.topic = r.session_topic;
    c.id = "sessione_" + std::to_string(int64_t(now));
    c.seconds = r.room.clock.elapsed(end);
    c.weight = r.room.rate_weight;
    c.distraction = r.room.distraction;
    c.est_net = r.room.est_minutes;
    c.speed_before = theory_speed(*g.progress);
    apply_room_card(w, *g.progress, c);
    clear_manual(*g.progress, c);
    c.speed_after = theory_speed(*g.progress);
    r.session_card = c;
    r.phase = Phase::SessionEnd;
}

double session_score(const Run& r) {
    const RoomCard& c = r.session_card;
    if (c.kind == kCardNotStudied) return 0;
    double focus = focus_bonus(c.distraction);
    if (r.master) {
        double m = c.seconds / 60.0, g = c.grade;
        return g < kPassGrade ? m * (1 + focus) : m * (1 + focus + 0.25 + 0.75 * (g - kPassGrade) / (30 - kPassGrade));
    }
    return std::min(c.seconds / 60.0, r.room.est_minutes * kSessionTimeCap) * (1 + focus);
}

void close_session(Game& g, double /*now*/) {
    Run& r = g.run;
    if (!r.session || r.phase != Phase::SessionEnd) return;
    RoomCard& c = r.session_card;
    c.score = session_score(r);
    g.profile->score += c.score;
    if (c.kind != kCardNotStudied) {
        g.profile->total_study_seconds += c.seconds + c.correction_study;
        g.profile->rooms_cleared++;
    }
    g.card(c);
    g.log("study_session", {{"world", r.world_dir}, {"room", c.id}, {"kind", int(r.room.kind)}, {"topic", r.session_topic}, {"review", r.session_review},
                            {"master", r.master}, {"grade", c.grade}, {"from_page", c.from_page}, {"to_page", c.to_page}, {"exercises", r.room.exercises}, {"correct", int(std::count_if(c.exercises.begin(), c.exercises.end(), [](const auto& x) { return x.second; }))},
                            {"actual_seconds", c.seconds}, {"correction_seconds", c.correction_seconds}, {"correction_study_seconds", c.correction_study},
                            {"est_minutes", r.room.est_minutes}, {"score", c.score}, {"distraction", c.distraction}, {"not_studied", c.kind == kCardNotStudied}});
    r.phase = Phase::Completed;
}

double thirtieths(double got, double all) {
    if (all <= 0) return 0;
    return all > 30 ? std::min(30.0, got) : 30.0 * got / all;
}

std::vector<double> thirty_points(const std::vector<double>& minutes) {
    double sum = 0;
    for (double m : minutes) sum += std::max(1.0, m);
    std::vector<double> points(minutes.size(), 0);
    std::vector<std::pair<double, size_t>> rest;
    int given = 0;
    for (size_t i = 0; i < minutes.size(); ++i) {
        double exact = 30 * std::max(1.0, minutes[i]) / sum;
        points[i] = std::floor(exact);
        given += int(points[i]);
        rest.push_back({exact - points[i], i});
    }
    std::sort(rest.begin(), rest.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t k = 0; k < rest.size() && given < 30; ++k, ++given) points[rest[k].second]++;
    return points;
}

FinalBoss real_exam_boss(const World& w, const RealExam& exam, double minutes) {
    FinalBoss fb;
    fb.title = exam.label;
    fb.minutes = minutes;
    fb.labels = exam.exercises;
    fb.real_exam = exam.path;
    fb.points = exam.points;
    if (!fb.points.empty()) return fb;
    std::vector<double> est;
    for (const auto& id : exam.exercises) {
        const Exercise* e = w.exercise(id);
        est.push_back(e ? e->est_minutes : 1.0);
    }
    fb.points = thirty_points(est);
    return fb;
}

void start_final_boss(Game& g, uint64_t seed, double now, const FinalBoss& fb) {
    Run r;
    r.seed = seed;
    r.world_dir = g.world->dir;
    r.started_at = now;
    r.final_boss = true;
    r.final_dir = fb.dir;
    r.real_exam = fb.real_exam;
    r.final_target = fb.target_grade;
    r.floors = {{Node{NodeType::Boss, RoomSize::Big, 0, 1.5f, {}, 0}}};
    r.node = 0;
    r.node_done = false;
    Room room;
    room.kind = RoomKind::Exercises;
    room.boss = true;
    room.size = RoomSize::Big;
    room.exercises = fb.labels;
    room.points = fb.points;
    room.est_minutes = fb.minutes;
    room.hidden_seconds = fb.minutes * 60; // il tempo da battere è la durata della prova
    room.revealed = true;                  // e si vede, come all'esame
    room.clock.start(now);
    r.room = room;
    r.in_room = true;
    r.phase = Phase::Room;
    g.run = r;
    g.log("final_boss_started", {{"world", r.world_dir}, {"title", fb.title}, {"minutes", fb.minutes}, {"real_exam", fb.real_exam}});
}

void resume_checkpoint(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Checkpoint) return;
    if (!r.run_topic.empty() && material_over(g)) { // un piano perso alla fine: non resta niente da riprovare
        complete(g, now);
        return;
    }
    if (!r.run_topic.empty()) plan_topic_map(g); // il piano si rifà con il materiale che resta
    r.phase = Phase::Intermezzo;
    reset_between(r);
    r.between.start(now);
    r.emergency_streak = 0;
}

std::vector<Event> update(Game& g, double now) {
    std::vector<Event> events;
    Run& r = g.run;
    blood_settle(r, now); // mentre scende il tempo del sangue gli altri tempi sono fermi
    if (r.alarm_start > 0) {
        if (r.phase != r.alarm_phase) { // si è andati avanti (o in pausa): tace
            stop_alarm(r, now);
        } else { // finché suona conta solo «sei ancora qui?»
            if (now >= r.alarm_prompt + kAlarmPromptSeconds) lose(g, "Non hai risposto a «Sei ancora qui?»", now, &events);
            return events;
        }
    }
    // L'ultimo minuto dopo l'allarme, o l'allarme se il timer è scaduto adesso
    auto expired = [&](const char* reason) {
        if (r.last_chance <= 0) start_alarm(r, now, events);
        else if (now >= r.last_chance) lose(g, reason, now, &events);
    };
    switch (r.phase) {
    case Phase::Room: {
        if (r.room.hidden_seconds <= 0) break; // a vite: nessun tempo da battere
        double elapsed = hidden_elapsed(r, now);
        if (r.final_boss || r.room.exam) { // come all'esame: finito il tempo si consegna (lo fa l'app, con la sveglia)
            if (elapsed >= r.room.hidden_seconds) events.push_back({EventType::ExamOver, r.room.hidden_seconds});
            break;
        }
        int intervals = int(std::floor(elapsed / r.room.hidden_seconds));
        while (r.room.halves_lost < intervals) {
            r.room.halves_lost++;
            if (r.room.halves_lost == 1) events.push_back({EventType::TimeRevealed, r.room.hidden_seconds});
            lose_hit(g, events, 1);
        }
        break;
    }
    case Phase::Intermezzo: {
        double t = r.between.elapsed(now);
        if (r.between_limit > 0) {
            if (t >= r.between_limit) lose(g, "Spento l'allarme, non sei entrato in una stanza entro un minuto", now, &events);
        } else if (t >= kChooseGrace) {
            start_alarm(r, now, events);
        }
        break;
    }
    case Phase::Break:
        if (now >= r.break_start + r.break_seconds) expired("Spento l'allarme, non sei tornato dal break entro un minuto");
        break;
    case Phase::Emergency:
        if (now - r.emergency_start >= kEmergencyMax) expired("Spento l'allarme, non sei tornato dall'uscita di emergenza entro un minuto");
        break;
    case Phase::SessionEnd:
    case Phase::Completed:
    case Phase::Lost:
    case Phase::Checkpoint:
    case Phase::Correction:
        break;
    }
    return events;
}

namespace {

// La prima pagina non letta dell'argomento della run su argomento (pages.size() se non ce ne sono)
int next_topic_page(const World& w, const WorldProgress& p, const std::string& topic) {
    for (int i = 0; i < int(w.pages.size()); ++i)
        if (w.pages[size_t(i)].topic == topic && !page_read(w, p, i)) return i;
    return int(w.pages.size());
}

bool theory_left(const Game& g) {
    if (!g.run.run_topic.empty()) return next_topic_page(*g.world, *g.progress, g.run.run_topic) < int(g.world->pages.size());
    return st::theory_left(*g.world, *g.progress);
}

// Gli esercizi della run su argomento ancora da fare: essenziali, dell'argomento, non giusti, non già usciti in questa run
std::vector<int> topic_pool(const Game& g, bool with_reserve) {
    const Run& r = g.run;
    std::vector<int> out;
    auto has = [](const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); };
    for (int i = 0; i < int(g.world->exercises.size()); ++i) {
        const Exercise& e = g.world->exercises[size_t(i)];
        if (!e.core || e.generated || exercise_topic(*g.world, e) != r.run_topic) continue;
        if (exercise_solved(*g.progress, e.id) || has(r.topic_used, e.id)) continue;
        if (!with_reserve && has(r.topic_reserve, e.id)) continue;
        out.push_back(i);
    }
    return out;
}

// Gli esercizi che si possono mettere in una stanza adesso
std::vector<int> room_exercises(const Game& g, const std::string& kind = "") {
    if (g.run.theory_only) return {};
    if (g.run.run_topic.empty()) return available_exercises(*g.world, *g.progress, kind);
    return topic_pool(g, false);
}

// Finite pagine ed esercizi: resta solo quello che è da parte. La prossima stanza è il boss finale
bool topic_final_boss(const Game& g) {
    return !g.run.run_topic.empty() && !theory_left(g) && topic_pool(g, false).empty() && !topic_pool(g, true).empty();
}

// C'è ancora qualcosa per una stanza
bool room_material(const Game& g) {
    if (g.run.theory_only) return theory_left(g);
    if (!g.run.run_topic.empty()) return theory_left(g) || !topic_pool(g, true).empty();
    return theory_left(g) || !available_exercises(*g.world, *g.progress).empty();
}

// Non resta niente da fare in questa run
bool material_over(const Game& g) {
    if (!g.run.run_topic.empty() || g.run.theory_only) return !room_material(g);
    if (g.run.read_exercises) { // finita la teoria e letto tutto ciò che resta da fare
        if (theory_left(g)) return false;
        for (int i : available_exercises(*g.world, *g.progress)) {
            const std::string& id = g.world->exercises[size_t(i)].id;
            if (!exercise_solved(*g.progress, id) && !g.progress->exercises_read.count(id)) return false;
        }
        return true;
    }
    return world_exhausted(*g.world, *g.progress);
}

// Esercizi di un tipo non ancora risolti (mai provati o sbagliati)
bool has_open_exercises(const Game& g, const std::string& kind) {
    for (int i : room_exercises(g, kind)) {
        auto it = g.progress->exercises.find(g.world->exercises[size_t(i)].id);
        if (it == g.progress->exercises.end() || !it->second) return true;
    }
    return false;
}

} // namespace

double exercise_priority(const World& w, const WorldProgress& p, const Exercise& e, double now) {
    // Ripasso a intervalli: mai provato, sbagliato (torna dopo un giorno), giusto (dopo 3, 7, 21, 60 giorni)
    constexpr double kDay = 86400;
    auto it = p.exercises.find(e.id);
    auto st = p.ex_stats.find(e.id);
    double last = st == p.ex_stats.end() ? 0 : st->second.last;
    int streak = st == p.ex_stats.end() ? (it != p.exercises.end() && it->second ? 1 : 0) : st->second.streak;
    double status;
    if (it == p.exercises.end()) status = 2.0;
    else if (!it->second) status = now - last >= kDay ? 2.2 : 0.4;
    else {
        static const double gaps[] = {3, 7, 21, 60};
        double gap = gaps[std::min(3, std::max(0, streak - 1))] * kDay;
        status = now - last >= gap ? 0.9 : 0.05;
    }
    if (p.exercises_read.count(e.id)) status *= 0.6; // già letto con la soluzione: prima gli altri
    // Capacità: quanto escono all'esame e quanto sono deboli
    double weight = 0, weak = 0;
    for (const auto& c : e.capabilities) weight += exam_weight(w, c), weak += 1 - mastery_of(p, c);
    size_t n = e.capabilities.size();
    weight = n ? weight / double(n) : 0.5;
    weak = n ? weak / double(n) : 0.5;
    double mastery = 1 - weak;
    // Difficoltà adatta: si sale man mano che la padronanza cresce
    double want = 1.5 + 3.0 * mastery; // da 1,5 (appena studiato) a 4,5
    double fit = 1 - std::min(1.0, std::abs(double(e.difficulty) - want) / 4.0) * 0.5;
    double style = e.kind == "quesito_esame" || e.generated ? 1.2 : 1.0; // lo stile dell'esame conta di più
    return status * (0.4 + 0.6 * weight) * (0.5 + weak) * fit * style;
}

std::vector<int> pick_exercises(const World& w, const WorldProgress& p, const std::vector<int>& available,
                                double target_minutes, uint64_t seed, double now) {
    // Dal più importante al meno importante, con un po' di variazione dal seed
    std::vector<std::pair<double, int>> ranked;
    for (int i : available) {
        double jitter = 0.85 + 0.3 * double(mix64(seed ^ uint64_t(i)) >> 11) / double(1ull << 53);
        ranked.emplace_back(-exercise_priority(w, p, w.exercises[size_t(i)], now) * jitter, i);
    }
    std::sort(ranked.begin(), ranked.end());
    std::vector<int> out;
    double minutes = 0;
    for (const auto& [key, i] : ranked) {
        if (minutes >= target_minutes) break;
        // Un esercizio enorme non deve riempire da solo una stanza piccola, se c'è altro
        double m = w.exercises[size_t(i)].est_minutes;
        if (!out.empty() && minutes + m > target_minutes * 1.35) continue;
        out.push_back(i);
        minutes += m;
    }
    // Nel PDF della stanza seguono l'ordine dei file
    std::sort(out.begin(), out.end(), [&](int a, int b) {
        const auto &x = w.exercises[size_t(a)], &y = w.exercises[size_t(b)];
        return std::tie(x.source, x.page, x.id) < std::tie(y.source, y.page, y.id);
    });
    return out;
}

namespace {

// Tipo della stanza di un nodo, dato il materiale disponibile adesso. boss = false se il boss non ha niente
// da proporre (allora diventa una stanza grande di teoria).
RoomKind decide_exercises_or_theory(const Game& g, const Node& n, bool& boss) {
    bool any = !room_exercises(g).empty();
    bool theory = theory_left(g);
    double roll = n.roll;
    boss = n.type == NodeType::Boss;
    if (topic_final_boss(g)) {
        boss = true;
        return roll >= 0.5 ? RoomKind::Exercises : RoomKind::Lives;
    }
    if (boss) {
        // L'Enigmista di fine run è una simulazione d'esame: sempre a tempo
        if (any) return last_floor(g.run) || roll >= 0.5 ? RoomKind::Exercises : RoomKind::Lives;
        boss = false;
        return RoomKind::Theory;
    }
    if (!any || (theory && !has_open_exercises(g, "") && roll < 0.85)) return theory ? RoomKind::Theory : RoomKind::Exercises;
    // Esercizi a tempo e a vite sono ugualmente probabili
    if (!theory) return roll < 0.5 ? RoomKind::Lives : RoomKind::Exercises;
    return roll < 0.5 ? RoomKind::Theory : roll < 0.75 ? RoomKind::Exercises : RoomKind::Lives;
}

// Con gli switch della run niente esercizi da fare: le stanze sono da leggere o di teoria, e i boss di teoria (di lettura, se
// la teoria è finita)
RoomKind decide_kind(const Game& g, const Node& n, bool& boss) {
    RoomKind kind = decide_exercises_or_theory(g, n, boss);
    if (!g.run.read_exercises && !g.run.theory_only) return kind;
    boss = n.type == NodeType::Boss;
    if (g.run.theory_only) return RoomKind::Theory;
    if (boss) return theory_left(g) ? RoomKind::Theory : RoomKind::Reading;
    return kind == RoomKind::Theory ? kind : RoomKind::Reading;
}

// Contenuto della stanza (obiettivo di teoria o esercizi), tempo nascosto compreso.
void build_room(Game& g, Room& room, Rng& rng, double now) {
    Run& r = g.run;
    double lap_scale = 1.0 + kLapObjectiveGrowth * r.lap;
    // Il margine sulla stima: in media il 17% in più, così il tempo si batte in circa 3 stanze su 4
    double random_factor = rng.range(kRandomFactorLo, kRandomFactorHi) * std::max(kLapTimeFloor, 1.0 - kLapTimeSqueeze * r.lap);
    std::vector<int> exams = room_exercises(g, "quesito_esame");
    std::vector<int> exercises = room_exercises(g, "esercizio");
    std::vector<int> any = room_exercises(g);
    bool topic_run = !r.run_topic.empty();
    room.exercises.clear();

    double est = 0;
    bool calibration = false;
    if (room.kind == RoomKind::Theory) {
        // Obiettivo page-wise: si avanza dalla prima pagina non fatta finché non si copre il target.
        double target = (room.boss ? rng.range(45, 60) : room.size == RoomSize::Big ? rng.range(30, 45) : rng.range(15, 25)) * lap_scale;
        const World& w = *g.world;
        int from = topic_run ? next_topic_page(w, *g.progress, r.run_topic) : next_theory_page(w, *g.progress), to = from, total = int(w.pages.size());
        auto page_done = [&](int i) {
            if (topic_run) return page_read(w, *g.progress, i) || w.pages[size_t(i)].topic != r.run_topic;
            return page_read(w, *g.progress, i) || page_skipped(w, *g.progress, i);
        };
        // Mai pagine già lette (per rileggerle c'è Ripassa teoria) né di un argomento già studiato: la stanza si ferma lì
        while (to < total && est < target && !page_done(to)) {
            est += adjusted_minutes(w, *g.progress, to, to + 1);
            to++;
        }
        room.from_page = from;
        room.to_page = to;
        calibration = g.progress->rooms_cleared < kCalibrationRooms;
        // Se resta poca teoria la stanza non può essere "grande": diventa normale (e paga come tale)
        if (room.size == RoomSize::Big && !room.boss && est < 22) room.size = RoomSize::Normal;
    } else if (room.kind == RoomKind::Reading) {
        // Si leggono testo e soluzione: quelli con il testo trascritto, se ce ne sono. La stanza si riempie con i minuti di lettura
        double target = (room.boss ? rng.range(45, 60) : room.size == RoomSize::Big ? rng.range(30, 45) : rng.range(15, 25)) * lap_scale;
        double per_minute = kReadFraction * g.progress->read_speed;
        std::vector<int> pool;
        for (int i : any)
            if (g.world->exercises[size_t(i)].transcribed()) pool.push_back(i);
        for (int i : pick_exercises(*g.world, *g.progress, pool.empty() ? any : pool, target / per_minute, rng.next(), now)) {
            room.exercises.push_back(g.world->exercises[size_t(i)].id);
            est += g.world->exercises[size_t(i)].est_minutes * per_minute;
        }
        if (topic_run) r.topic_used.insert(r.topic_used.end(), room.exercises.begin(), room.exercises.end());
        calibration = g.progress->read_rooms < kCalibrationRooms;
    } else {
        double target = (room.boss ? rng.range(45, 60) : room.size == RoomSize::Big ? rng.range(30, 45) : rng.range(15, 25)) * lap_scale;
        // Il boss usa i quesiti d'esame; le altre stanze gli esercizi. Se un tipo manca si usa l'altro.
        const std::vector<int>& pool = room.boss ? (exams.empty() ? any : exams) : (exercises.empty() ? any : exercises);
        // La stanza si riempie con i minuti che ci mette lo studente, come la teoria: chi è più lento fa meno esercizi
        for (int i : pick_exercises(*g.world, *g.progress, pool, target / g.progress->ex_speed, rng.next(), now)) {
            room.exercises.push_back(g.world->exercises[size_t(i)].id);
            est += g.world->exercises[size_t(i)].est_minutes;
        }
        if (topic_run) {
            if (topic_final_boss(g)) { // il boss finale: tutto quello che era da parte
                room.exercises.clear();
                est = 0;
                for (int i : topic_pool(g, true)) {
                    room.exercises.push_back(g.world->exercises[size_t(i)].id);
                    est += g.world->exercises[size_t(i)].est_minutes;
                }
            }
            r.topic_used.insert(r.topic_used.end(), room.exercises.begin(), room.exercises.end());
        }
        est *= g.progress->ex_speed;
        calibration = g.progress->ex_rooms < kCalibrationRooms;
    }
    room.est_minutes = est;
    room.calibration = calibration;
    // A vite non c'è tempo: si paga sbagliando. Hardcore: il 30% di tempo in meno; l'Occhio del diavolo ne dà di più
    room.hidden_seconds = room.kind == RoomKind::Lives ? 0 : est * 60.0 * (calibration ? kCalibrationFactor : random_factor);
    // Il tempo da battere segue la stima con la distrazione media: distrarsi non costa cuori in più. L'hardcore chiede di
    // concentrarsi: il più stretto tra la stima effettiva e quella con la distrazione, con il suo 30% in meno. Le prove
    // d'esame sono un tempo concesso
    double dilation = room.exam ? 1 : distraction_dilation(*g.progress, now);
    room.hidden_seconds *= room.hardcore ? std::min(room.exam ? kHardcoreTime : 1.0, kHardcoreTime * dilation) : dilation;
    if (r.has("occhio_diavolo")) room.hidden_seconds *= kDevilEyeTime;
    if (r.curses & kCurseRush) room.hidden_seconds *= kRushTime; // si somma all'hardcore, boss compreso
    // A secondi interi: il conto alla rovescia del prossimo mezzo cuore scatta insieme al cronometro della stanza
    room.hidden_seconds = std::round(room.hidden_seconds);
}

} // namespace

RoomKind predict_kind(const Game& g, const Node& n) {
    bool boss = false;
    return decide_kind(g, n, boss);
}

bool can_enter_room(const Game& g) {
    const Run& r = g.run;
    const Node* n = r.current_node();
    return r.phase == Phase::Intermezzo && n && (n->type == NodeType::Enemy || n->type == NodeType::Boss) && room_material(g);
}

bool enter_room(Game& g, double now) {
    if (!can_enter_room(g)) return false;
    Run& r = g.run;
    r.between.stop(now);
    stop_alarm(r, now);

    Rng rng(r.seed, kSaltRoom + uint64_t(r.rooms_generated++));
    const Node* n = r.current_node();
    Room room;
    room.size = n->size;
    room.hardcore = n->hardcore;
    room.kind = decide_kind(g, *n, room.boss);
    if (n->type == NodeType::Boss && !room.boss) room.size = RoomSize::Big;
    // L'Enigmista: il tempo si vede ed è quello della consegna; allo scadere non si risponde più
    room.exam = room.boss && enigmista_floor(r);
    room.revealed = room.revealed || room.exam;
    build_room(g, room, rng, now);
    if (room.exam) {
        room.hidden_seconds = std::max(15.0, std::ceil(room.hidden_seconds / 300) * 5) * 60; // come un esame: a 5 minuti
        std::vector<double> est;
        for (const auto& id : room.exercises) {
            const Exercise* e = g.world->exercise(id);
            est.push_back(e ? e->est_minutes : 1.0);
        }
        room.points = thirty_points(est);
    }
    double est = room.est_minutes;
    bool calibration = room.calibration;
    room.clock.start(now);
    r.room = room;
    r.in_room = true;
    r.phase = Phase::Room;
    g.log("room_entered", {{"kind", int(room.kind)}, {"boss", room.boss}, {"from_page", room.from_page},
                           {"to_page", room.to_page}, {"exercises", room.exercises}, {"est_minutes", est},
                           {"hidden_seconds", room.hidden_seconds}, {"calibration", calibration},
                           {"big", room.size == RoomSize::Big}});
    return true;
}

bool enigmista_floor(const Run& r) { return (last_floor(r) || r.final_floor) && !r.read_exercises && !r.theory_only; }

bool run_has_theory(const Game& g) { return theory_left(g); }

void run_switches_changed(Game& g) {
    if (!g.run.run_topic.empty() && g.run.phase == Phase::Intermezzo && !material_over(g)) plan_topic_map(g);
}

bool last_floor(const Run& r) {
    return !r.quick && !r.final_boss && r.floors.size() > 1 && r.floor + 1 >= int(r.floors.size());
}

bool can_clear(const Game& g, double now) {
    return g.run.phase == Phase::Room && (g.debug || g.run.room.clock.elapsed(now) >= kMinRoomSeconds);
}

void debug_skip(Game& g, double seconds) {
    Run& r = g.run;
    if (!g.debug) return;
    if (r.alarm_start > 0) { // l'allarme suona: passa il suo tempo
        r.alarm_start -= seconds;
        r.alarm_prompt -= seconds;
        return;
    }
    if (r.last_chance > 0) r.last_chance -= seconds;
    if (r.phase == Phase::Room) r.room.clock.accumulated += seconds;
    else if (r.phase == Phase::Intermezzo) r.between.accumulated += seconds;
    else if (r.phase == Phase::Break) r.break_start -= seconds;
    else if (r.phase == Phase::Emergency) r.emergency_start -= seconds;
    else if (r.phase == Phase::Correction) r.room.correction_start -= seconds;
    if (r.mini == MiniGame::Aviator) r.mini_start -= seconds;
}

double correction_budget(const Game& g, const Room& room) {
    if (g.run.final_boss) return 0;
    // Tempo largo: la correzione serve a capire le soluzioni, non a correre
    double s = 5 * 60; // per orientarsi
    for (const auto& id : room.exercises) {
        const Exercise* e = g.world->exercise(id);
        s += (e ? exercise_correction_minutes(*e) : 12) * 60;
    }
    return s;
}


RoomResult submit_final_grade(Game& g, double now, double grade, std::vector<Event>* events) {
    RoomResult res;
    Run& r = g.run;
    if (r.phase != Phase::Correction || !r.final_boss) return res;
    Room& room = r.room;
    res.kind = room.kind;
    res.boss = true;
    res.actual_seconds = room.clock.elapsed(now);
    res.hidden_seconds = room.hidden_seconds;
    res.beaten = res.actual_seconds <= room.hidden_seconds;
    res.questions = int(room.exercises.size());
    res.grade = std::clamp(grade, 0.0, 30.0);
    // Una simulazione d'esame, non una run: niente cuori né oggetti, solo score, token e megatoken
    (void)events;
    g.log("final_boss", {{"grade", res.grade}});
    res.final_won = res.grade >= r.final_target - 1e-9;
    double minutes = res.actual_seconds / 60.0;
    res.score_gain = minutes;
    if (res.final_won) {
        res.bonus = minutes; // vincere raddoppia i minuti della prova
        res.score_gain += res.bonus;
    }
    res.card.id = room_id(r);
    res.card.run = r.seed;
    res.card.t = now;
    res.card.kind = kCardFinal;
    res.card.seconds = res.actual_seconds;
    res.card.won = res.final_won;
    apply_room_card(*g.world, *g.progress, res.card);
    finish_room(g, now, res);
    return res;
}

double correction_study_elapsed(const Run& r, double now) {
    if (r.phase != Phase::Correction || r.room.correction_study <= 0) return 0;
    double end = r.room.correction_paused > 0 ? r.room.correction_paused : now;
    return std::clamp(end - r.room.correction_start, 0.0, r.room.correction_study);
}

double correction_factor(const Run& r, double now) {
    double budget = r.room.correction_seconds;
    if (budget <= 0) return 1;
    double over = now - r.room.correction_start - budget;
    if (over <= 0) return 1;
    // Cala piano: un quarto in meno al massimo, raggiunto al triplo del tempo
    return std::max(0.75, 1 - 0.25 * over / (2 * budget));
}

// «Non ho studiato davvero»: pagine ed esercizi restano com'erano, nessun premio e nessuna velocità. Resta il tempo, tutto
// distratto. Gli esercizi tornano disponibili anche nella run su argomento
static RoomResult not_studied_room(Game& g, double now, RoomResult res) {
    Run& r = g.run;
    Room& room = r.room;
    res.room = room_id(r);
    res.not_studied = true;
    res.needs_correction = false;
    res.card = RoomCard{};
    res.card.kind = kCardNotStudied;
    res.card.id = res.room;
    res.card.run = r.seed;
    res.card.t = now;
    res.card.seconds = res.actual_seconds;
    res.card.correction_study = res.correction_study;
    apply_room_card(*g.world, *g.progress, res.card);
    auto& used = r.topic_used;
    for (const auto& id : room.exercises) used.erase(std::remove(used.begin(), used.end(), id), used.end());
    if (r.session) {
        res.card.id = "sessione_" + std::to_string(int64_t(now));
        res.card.run = 0;
        r.session_card = res.card;
        r.in_room = false;
        r.phase = Phase::SessionEnd;
        return res;
    }
    res.score_gain = 0;
    finish_room(g, now, res);
    return res;
}

RoomResult clear_room(Game& g, double now) {
    RoomResult res;
    Run& r = g.run;
    if (r.phase != Phase::Room) return res;
    Room& room = r.room;
    double end = room.closed_at > 0 ? room.closed_at : now; // mentre si risponde sulla distrazione il tempo è fermo
    update(g, end); // cuori persi fino a questo istante

    room.clock.stop(end);
    res.actual_seconds = room.clock.elapsed(end);
    res.hidden_seconds = room.hidden_seconds;
    res.beaten = room.kind == RoomKind::Lives || res.actual_seconds - room.blood_seconds <= room.hidden_seconds;
    res.kind = room.kind;
    res.boss = room.boss;

    if (room.not_studied) return not_studied_room(g, now, res);

    if (room.kind == RoomKind::Reading) { // niente autocorrezione: gli esercizi restano come sono
        res.score_gain = res.actual_seconds / 60.0;
        res.room = room_id(r);
        res.rate_weight = room.rate_weight;
        res.measured = true;
        res.card.kind = kCardReading;
        res.card.id = res.room;
        res.card.run = r.seed;
        res.card.t = now;
        res.card.seconds = res.actual_seconds;
        res.card.weight = room.rate_weight;
        res.card.distraction = room.distraction;
        res.card.est_net = room.est_minutes;
        res.card.boss = room.boss;
        res.card.read = room.exercises;
        for (const auto& id : room.exercises)
            if (const Exercise* e = g.world->exercise(id)) res.card.est_raw += e->est_minutes * kReadFraction;
        apply_room_card(*g.world, *g.progress, res.card);
        finish_room(g, now, res);
        return res;
    }
    if (room.kind != RoomKind::Theory) {
        r.phase = Phase::Correction;
        room.correction_start = now;
        room.correction_seconds = correction_budget(g, room);
        // Tempo che conta come studio: quello che di solito si usa per correggere (velocità di correzione misurata)
        room.correction_study = room.correction_seconds * g.progress->correction_speed * kCorrectionStudyMargin;
        res.needs_correction = true;
        res.questions = int(room.exercises.size());
        if (!r.session) g.log("correction_started", {{"exercises", room.exercises}, {"actual_seconds", res.actual_seconds}});
        return res;
    }

    res.score_gain = res.actual_seconds / 60.0;
    res.room = room_id(r);
    res.rate_weight = room.rate_weight;
    res.measured = true;
    res.card = theory_card(*g.world, room.from_page, room.to_page);
    res.card.id = res.room;
    res.card.run = r.seed;
    res.card.t = now;
    res.card.seconds = res.actual_seconds;
    res.card.weight = room.rate_weight;
    res.card.distraction = room.distraction;
    res.card.est_net = room.est_minutes;
    res.card.boss = room.boss;
    res.card.speed_before = theory_speed(*g.progress);
    apply_room_card(*g.world, *g.progress, res.card);
    clear_manual(*g.progress, res.card);
    res.card.speed_after = theory_speed(*g.progress);
    finish_room(g, now, res);
    return res;
}

double exam_grade(const Room& room, const std::vector<double>& credit) {
    double got = 0, all = 0;
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        double p = i < room.points.size() ? room.points[i] : 1;
        all += p;
        got += p * std::clamp(i < credit.size() ? credit[i] : 0.0, 0.0, 1.0);
    }
    return thirtieths(got, all);
}

RoomResult submit_correction(Game& g, double now, const std::vector<bool>& correct, std::vector<Event>* events,
                             const std::vector<double>* credit) {
    RoomResult res;
    Run& r = g.run;
    if (r.phase != Phase::Correction) return res;
    blood_settle(r, now);
    Room& room = r.room;
    res.actual_seconds = room.clock.elapsed(now);
    res.hidden_seconds = room.hidden_seconds;
    res.beaten = room.kind == RoomKind::Lives || res.actual_seconds - room.blood_seconds <= room.hidden_seconds;
    res.questions = int(room.exercises.size());
    // Per ogni esercizio la parte azzeccata (le sue parti, o i punti dati nell'autocorrezione): senza, vale giusto/sbagliato
    std::vector<double> part;
    for (size_t i = 0; i < room.exercises.size(); ++i)
        part.push_back(credit && i < credit->size() ? std::clamp((*credit)[i], 0.0, 1.0) : i < correct.size() && correct[i] ? 1.0 : 0.0);
    if (r.final_boss) // autocorrezione (senza Claude): il voto in trentesimi, sui punti di ogni quesito e le sue parti
        return submit_final_grade(g, now, exam_grade(room, part), events);
    double end = room.closed_at > 0 ? room.closed_at : now; // mentre si risponde sulla distrazione il tempo è fermo
    if (room.correction_seconds > 0) {
        res.correction_seconds = std::clamp(end - room.correction_start, 0.0, 3 * room.correction_seconds);
        res.correction_study = correction_study_elapsed(r, end) + room.blood_correction; // il tempo del sangue è studio
    }
    if (room.not_studied) return not_studied_room(g, now, res);
    res.card.id = res.room = room_id(r);
    res.card.run = r.seed;
    res.card.t = now;
    res.card.kind = room.kind == RoomKind::Lives ? kCardLives : kCardExercises;
    res.card.boss = room.boss;
    res.card.weight = res.rate_weight = room.rate_weight;
    res.card.seconds = res.actual_seconds;
    res.card.distraction = room.distraction;
    res.card.est_net = room.est_minutes;
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        bool ok = i < correct.size() && correct[i];
        res.correct += ok;
        res.card.exercises.emplace_back(room.exercises[i], ok);
        if (const Exercise* e = g.world->exercise(room.exercises[i])) res.card.est_raw += e->est_minutes;
    }
    // Velocità di correzione: un'assenza lunga non conta
    if (room.correction_seconds > 0) {
        res.card.correction_seconds = res.correction_seconds;
        res.card.correction_study = res.correction_study;
        res.card.correction_allowed = room.correction_seconds;
    }
    res.measured = (res.card.est_raw > 0 && res.actual_seconds > 0) || room.correction_seconds > 0;
    if (r.master) { // il voto, sulle parti azzeccate
        res.exam = true;
        res.grade = exam_grade(room, part);
        res.card.master = true;
        res.card.challenge = r.challenge;
        res.card.grade = res.grade;
        res.card.won = res.final_won = res.grade >= kPassGrade - 1e-9;
        res.card.topic = r.session_topic;
    }
    if (r.session && !r.master) res.card.review = r.session_review, res.card.topic = r.session_topic;
    if (room.exam && r.final_floor) { // l'Enigmista di fine partita rapida: superato vale il platino
        res.card.grade = exam_grade(room, part);
        res.card.won = res.card.platinum = res.card.grade >= kPassGrade - 1e-9;
    }
    res.review = apply_room_card(*g.world, *g.progress, res.card);
    clear_manual(*g.progress, res.card);
    if (r.session) {
        res.card.id = "sessione_" + std::to_string(int64_t(now));
        res.card.run = 0;
        r.session_card = res.card;
        r.in_room = false;
        r.phase = Phase::SessionEnd;
        return res;
    }
    if (!res.review.empty()) g.log("topics_to_review", {{"topics", res.review}});
    double minutes = res.actual_seconds / 60.0;
    int n = std::max(1, res.questions);

    if (room.kind == RoomKind::Lives) {
        // Ogni errore costa mezzo cuore, prima di incassare la stanza
        std::vector<Event> local;
        for (int i = 0; i < res.questions - res.correct; ++i) { // hardcore: un cuore intero per errore, un colpo solo
            if (i < room.erasers) continue; // la Gomma l'ha cancellato
            room.halves_lost += room.hardcore ? 2 : 1;
            lose_hit(g, local, room.hardcore ? 2 : 1);
        }
        if (events) events->insert(events->end(), local.begin(), local.end());
        double capped = std::min(minutes, room.est_minutes * kLivesTimeCap);
        res.score_gain = capped / n * res.correct;
        res.flawless = res.questions > 0 && res.correct == res.questions;
        if (res.flawless) res.bonus = res.score_gain * kFlawlessBonus;
    } else { // il bonus conta anche le parti azzeccate degli esercizi non giusti del tutto
        double got = 0;
        for (double p : part) got += p;
        res.score_gain = minutes;
        res.bonus = minutes * kPartsBonus * got / n;
    }
    if (room.boss) res.bonus += res.score_gain * kBossBonus;
    if (room.exam) { // l'Enigmista: il voto; bocciati niente bonus, promossi a salire col voto
        res.exam = true;
        res.grade = exam_grade(room, part);
        res.bonus = res.grade < kPassGrade ? 0 : res.score_gain * (0.25 + 0.75 * (res.grade - kPassGrade) / (30 - kPassGrade));
    }
    res.score_gain += res.bonus;

    // Oltre il tempo ragionevole per correggere, lo score della stanza cala
    res.correction_factor = correction_factor(r, end);
    res.score_gain *= res.correction_factor;
    res.bonus *= res.correction_factor;
    g.log("correction_submitted", {{"correct", res.correct}, {"questions", res.questions}, {"bonus", res.bonus},
                                   {"factor", res.correction_factor}});
    finish_room(g, now, res);
    return res;
}

// A run finita i token della run sono già nel profilo (o persi): non vanno contati due volte.
static bool run_over(const Run& r) { return r.phase == Phase::Completed || r.phase == Phase::Lost; }
int available_tokens(const Game& g) { return (run_over(g.run) ? 0 : g.run.tokens_earned) + g.profile->tokens; }
int available_megatokens(const Game& g) { return (run_over(g.run) ? 0 : g.run.megatokens_earned) + g.profile->megatokens; }

namespace {
// Il contenuto del nodo in cui si è entrati: l'evento, i patti, la merce, gli item del tesoro, i mendicanti
} // namespace

int beggar_donations(Rng& rng) { return 1 + rng.irange(0, 9) + rng.irange(0, 10); }

namespace {

int treasure_count(const Run& r) { return 3 + (r.has("lente") ? 1 : 0) + (r.has("more_options") ? 1 : 0); }

void fill_node(Game& g) {
    Run& r = g.run;
    const Node& n = r.floors[size_t(r.floor)][size_t(r.node)];
    uint64_t salt = uint64_t(r.floor) * 100 + uint64_t(r.node);
    if (n.type == NodeType::Gamble) { // quante donazioni prima del regalo: non si sa
        Rng brng(r.seed, kSaltEvent + 60000 + salt);
        r.beggar_need = beggar_donations(brng);
        r.blood_need = beggar_donations(brng);
        r.key_need = beggar_donations(brng);
        r.bomb_need = beggar_donations(brng);
    }
    if (n.type == NodeType::Event && !event_defs().empty()) {
        // Un evento non ancora visto in questa run (finiti quelli nuovi, si ricomincia)
        std::vector<const EventDef*> fresh;
        for (const auto& d : event_defs())
            if (std::find(r.seen_events.begin(), r.seen_events.end(), d.id) == r.seen_events.end()) fresh.push_back(&d);
        if (fresh.empty()) {
            r.seen_events.clear();
            for (const auto& d : event_defs()) fresh.push_back(&d);
        }
        Rng erng(r.seed, kSaltEvent + salt);
        if ((r.keys > 0 || r.bombs > 0) && erng.chance(0.7)) {
            std::vector<const EventDef*> usable;
            for (const EventDef* d : fresh)
                for (const auto& c : d->choices)
                    if ((c.keys && r.keys) || (c.bombs && r.bombs)) {
                        usable.push_back(d);
                        break;
                    }
            if (!usable.empty()) fresh = usable;
        }
        r.event = fresh[size_t(erng.irange(0, int(fresh.size()) - 1))]->id;
        r.seen_events.push_back(r.event);
    }
    if (n.type == NodeType::Devil) {
        std::vector<std::string> owned = r.all_items();
        for (const auto& id : devil_choice(mix64(r.seed ^ (kSaltEvent + 7 + salt)), owned, r.seen_items, r.has("more_options") ? 4 : 3)) {
            r.saw(id);
            r.devil.push_back({id, false});
        }
    }
    if (n.type == NodeType::Shop) {
        r.shop = shop_stock(mix64(r.seed ^ (kSaltShop + salt)), r.all_items(), !r.active.empty() || !r.active2.empty(),
                            r.has("sconto"), r.seen_items, r.has("more_options") ? 3 : 2);
        for (const Offer& o : r.shop)
            if (o.kind == Goods::Item) r.saw(o.item);
    }
    if (n.type == NodeType::Treasure) {
        std::vector<std::string> owned = r.all_items();
        r.treasure = treasure_choice(mix64(r.seed ^ (kSaltShop + salt)), owned, r.seen_items, treasure_count(r));
        for (const auto& id : r.treasure) r.saw(id);
    }
}
} // namespace

NodeLock node_lock(const Run& r, const Node& n) {
    NodeLock l;
    switch (n.type) {
    case NodeType::Shop:
    case NodeType::Treasure: l.keys = r.floor >= 1 && !r.has("mazzo_chiavi") ? 1 : 0; break; // aperti al primo piano
    case NodeType::Gamble: l.keys = r.has("mazzo_chiavi") ? 1 : 2; break;
    case NodeType::Bedroom: l.bombs = 2; break;
    default: break;
    }
    return l;
}

bool node_locked(const Run& r) { return r.phase == Phase::Intermezzo && r.current_node() && !r.node_open; }

bool unlock_node(Game& g) {
    Run& r = g.run;
    if (!node_locked(r)) return false;
    NodeLock l = node_lock(r, *r.current_node());
    if (r.keys < l.keys || r.bombs < l.bombs) return false;
    r.keys -= l.keys;
    r.bombs -= l.bombs;
    r.node_open = true;
    fill_node(g);
    g.log("node_unlocked", {{"keys", l.keys}, {"bombs", l.bombs}});
    return true;
}

bool choose_node(Game& g, int index, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Intermezzo || r.angel) return false;
    auto ch = r.choices();
    if (std::find(ch.begin(), ch.end(), index) == ch.end()) return false;
    const Node& n = r.floors[size_t(r.floor)][size_t(index)];
    bool room = n.type == NodeType::Enemy || n.type == NodeType::Boss;
    if (room && !room_material(g)) return false;
    blood_settle(r, now);
    // Com'era entrando: per Golden requiem, e tutta la run (con token e megatoken del profilo) per False redemption
    r.mark_hearts = r.hearts, r.mark_deaths = r.deaths, r.mark_sigil = r.sigil_used;
    r.mark_unlocked = r.score_unlocked, r.mark_locked = r.score_locked;
    r.node_damage = 0;
    r.node_snapshot.reset();
    if (r.has("false_redemption")) {
        auto snap = std::make_shared<Run>(r);
        r.node_snapshot = snap;
        r.snap_tokens = g.profile->tokens, r.snap_megatokens = g.profile->megatokens;
    }
    r.node = index;
    r.node_done = false;
    r.nodes_entered++; // Holy mantle si riaccende
    r.shop.clear();
    r.treasure.clear();
    r.treasure_taken = -1;
    r.break_used = false;
    r.bed = 0;
    r.exploded.clear();
    r.shop_factor = 1;
    r.crowbar = false;
    r.pact_free_used = false;
    r.event.clear();
    r.event_result.clear();
    r.secret = r.secret_door = false;
    r.secret_offer.clear();
    r.secret_taken = -1;
    r.devil.clear();
    r.beggar_paid = r.blood_paid = r.key_paid = r.bomb_paid = 0;
    r.beggar_need = r.blood_need = r.key_need = r.bomb_need = 0;
    // Shop, tesoro e sala giochi possono essere chiusi (§5): il contenuto si estrae solo quando si apre
    NodeLock lock = node_lock(r, n);
    r.node_open = lock.keys == 0 && lock.bombs == 0;
    if (r.node_open) fill_node(g);
    g.log("node_chosen", {{"floor", r.floor}, {"node", index}, {"type", int(n.type)}});
    if (room) return enter_room(g, now);
    return true;
}

void leave_node(Game& g) {
    Run& r = g.run;
    const Node* n = r.current_node();
    if (r.phase != Phase::Intermezzo || !n || n->type == NodeType::Enemy || n->type == NodeType::Boss) return;
    r.mini = MiniGame::None, r.mini_bet = 0; // un minigioco lasciato a metà: la puntata è persa
    r.shop.clear();
    r.treasure.clear();
    r.treasure_taken = -1;
    r.break_used = false;
    r.bed = 0;
    r.exploded.clear();
    r.shop_factor = 1;
    r.crowbar = false;
    r.pact_free_used = false;
    r.devil.clear();
    r.secret = r.secret_door = false;
    r.secret_offer.clear();
    r.secret_taken = -1;
    advance(r);
}

double nap_minutes(const Run& r) { return kNapMinutes * pause_factor(r); }

bool bed_sleep(Game& g, double now) {
    Run& r = g.run;
    const Node* n = r.current_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Bedroom || !r.node_open || r.bed != 0) return false;
    pause_current(r, now);
    r.bed = 1; // finito il sonno si torna nella bedroom
    if (r.has("cuscino")) r.hearts = std::min(r.max_hearts, r.hearts + 1);
    start_break(r, BreakKind::Nap, nap_minutes(r) * 60, Phase::Intermezzo, now);
    g.log("break_started", {{"kind", "nap"}});
    return true;
}

bool bed_token(Game& g) {
    Run& r = g.run;
    const Node* n = r.current_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Bedroom || !r.node_open || r.bed != 0) return false;
    r.bed = 2;
    r.tokens_earned++;
    g.log("bed_token", {});
    return true;
}

int max_break_tokens(const Run& r) { return r.has("espresso") ? 2 : 1; }
double pause_factor(const Run& r, bool meal) {
    double f = r.has(kPeaceItem) ? 2.0 : 1.0;
    if (!meal && (r.curses & kCurseRestless)) f *= 0.5; // restless dimezza le pause, non i pasti; con Pace eterna si annullano
    return f;
}
double token_minutes(const Run& r) { return (r.has("amaca") ? 15.0 : kTokenMinutes) * pause_factor(r); }
double bar_minutes(const Run& r) { return kTokenMinutes * pause_factor(r); }
double megatoken_minutes(const Run& r) { return kMegatokenMinutes * pause_factor(r); }
double meal_minutes(const Run& r) { return kMealMinutes * pause_factor(r, true); }

bool take_break(Game& g, double now, int tokens) {
    Run& r = g.run;
    const Node* n = r.current_node();
    tokens = std::clamp(tokens, 1, max_break_tokens(r));
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Break || r.break_used || available_tokens(g) < tokens) return false;
    pause_current(r, now);
    // Prima i token di questa run: sono quelli che si perderebbero abbandonando.
    for (int i = 0; i < tokens; ++i) {
        if (r.tokens_earned > 0) r.tokens_earned--;
        else g.profile->tokens--;
    }
    r.break_used = true; // finito il break si torna qui, e da qui si esce
    if (r.has("cuscino")) r.hearts = std::min(r.max_hearts, r.hearts + 1);
    start_break(r, BreakKind::Token, token_minutes(r) * 60 * tokens, Phase::Intermezzo, now);
    g.log("break_started", {{"kind", "token"}, {"tokens", tokens}});
    return true;
}

bool buy_break(Game& g, double now) {
    Run& r = g.run;
    const Node* n = r.current_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Break || r.break_used || !r.has("bar") || r.coins < kBarBreakPrice)
        return false;
    pause_current(r, now);
    r.coins -= kBarBreakPrice;
    r.break_used = true;
    if (r.has("cuscino")) r.hearts = std::min(r.max_hearts, r.hearts + 1);
    start_break(r, BreakKind::Token, bar_minutes(r) * 60, Phase::Intermezzo, now);
    g.log("break_started", {{"kind", "coins"}});
    return true;
}

bool skip_break_room(Game& g) {
    const Node* n = g.run.current_node();
    if (g.run.phase != Phase::Intermezzo || !n || n->type != NodeType::Break) return false;
    leave_node(g);
    return true;
}

int active_max_charge(const Run& r, int slot) {
    const ItemDef* d = item_def(r.slot_item(slot));
    if (!d || d->charge <= 0) return 0; // 0: senza carica (Blood thirst, una volta per piano)
    if (r.has("fiamma_eterna")) return 1;                         // si ricarica sempre dopo una stanza
    return r.has("caricabatterie") ? std::max(1, d->charge - 1) : d->charge; // una stanza in meno
}

int active_slots(const Run& r) { return r.has("zaino") ? 2 : 1; }

namespace {
int free_slot(const Run& r) {
    for (int s = 0; s < active_slots(r); ++s)
        if (r.slot_item(s).empty()) return s;
    return -1;
}
void put_active(Run& r, int slot, const std::string& id) {
    const ItemDef* d = item_def(id);
    r.slot_item(slot) = id;
    r.slot_charge(slot) = d ? d->charge : 0;
}
} // namespace

bool needs_slot_choice(const Run& r, const std::string& item) {
    const ItemDef* d = item_def(item);
    return d && d->active && !r.has(item) && free_slot(r) < 0;
}

bool place_active(Game& g, int slot) {
    Run& r = g.run;
    if (r.pending_active.empty() || slot >= active_slots(r)) return false;
    std::string id = r.pending_active.front();
    r.pending_active.erase(r.pending_active.begin());
    if (slot >= 0) {
        g.log("active_replaced", {{"item", id}, {"old", r.slot_item(slot)}});
        put_active(r, slot, id);
    } else {
        g.log("active_left", {{"item", id}});
    }
    return true;
}

void gain(Game& g, const Offer& o, std::vector<Offer>* loot, int slot) {
    Run& r = g.run;
    auto note = [&](const Offer& x) {
        if (loot) loot->push_back(x);
    };
    switch (o.kind) {
    case Goods::Item: {
        const ItemDef* d = item_def(o.item);
        if (!d || r.has(o.item)) break;
        r.saw(o.item);
        if (d->active) {
            int free = free_slot(r);
            if (free >= 0) put_active(r, free, o.item);
            else if (slot >= 0 && slot < active_slots(r)) put_active(r, slot, o.item);
            else if (std::find(r.pending_active.begin(), r.pending_active.end(), o.item) == r.pending_active.end())
                r.pending_active.push_back(o.item); // si sceglierà quale sostituire
        } else {
            r.items.push_back(o.item);
            if (o.item == "pane") r.max_hearts += 2, r.hearts += 2;
        }
        note(o);
        break;
    }
    case Goods::Heart: r.hearts = std::min(r.max_hearts, r.hearts + 2 * o.amount), note(o); break;
    case Goods::Key: r.keys += o.amount, note(o); break;
    case Goods::Bomb: r.bombs += o.amount, note(o); break;
    case Goods::Battery: // il primo slot non pieno
        for (int s = 0; s < 2; ++s)
            if (!r.slot_item(s).empty() && r.slot_charge(s) < active_max_charge(r, s)) {
                r.slot_charge(s) = active_max_charge(r, s);
                break;
            }
        note(o);
        break;
    case Goods::Token: r.tokens_earned += o.amount, note(o); break;
    case Goods::Score: r.score_unlocked += o.amount, note(o); break;
    case Goods::Coins: r.coins += o.amount, note(o); break;
    case Goods::Megatoken: r.megatokens_earned += o.amount, note(o); break;
    case Goods::Sack:
    case Goods::Chest:
    case Goods::Vault: {
        note(o);
        std::vector<std::string> owned = r.unavailable_items();
        uint64_t seed = mix64(r.seed ^ (kSaltLoot + uint64_t(r.rooms_generated) * 31 + uint64_t(r.coins) + (loot ? loot->size() : 0)));
        for (const Offer& x : open_container(o.kind, seed, r.has("quadrifoglio"), owned, r.seen_items)) gain(g, x, loot);
        break;
    }
    }
    g.log("gain", {{"kind", int(o.kind)}, {"item", o.item}, {"amount", o.amount}});
}

int buy(Game& g, int offer, std::vector<Offer>* loot, int slot) {
    Run& r = g.run;
    const Node* n = r.current_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Shop || !r.node_open || offer < 0 || offer >= int(r.shop.size()))
        return 2;
    Offer& o = r.shop[size_t(offer)];
    if (o.sold || (o.kind == Goods::Item && r.has(o.item))) return 2; // un item già tuo non si paga
    int price = shop_price(r, o);
    if (r.coins < price) return 1;
    r.coins -= price;
    o.sold = true;
    Offer bought = o;
    gain(g, bought, loot, slot);
    return 0;
}

bool take_treasure(Game& g, int choice, int slot) {
    Run& r = g.run;
    const Node* n = r.current_node();
    bool ok_node = n && n->type == NodeType::Treasure;
    if (r.phase != Phase::Intermezzo || !ok_node || choice < 0 || choice >= int(r.treasure.size()) || r.treasure_taken >= 0)
        return false;
    if (r.has(r.treasure[size_t(choice)]) || !r.node_open) return false; // già tuo: si sceglie un altro
    gain(g, {Goods::Item, r.treasure[size_t(choice)], 1}, nullptr, slot);
    r.treasure_taken = choice; // le altre carte si spengono; si esce con ESCI
    return true;
}

bool enter_secret(Game& g) {
    Run& r = g.run;
    const Node* n = r.current_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Event || !r.secret_door || r.secret) return false;
    r.secret = true;
    r.secret_taken = -1;
    r.secret_offer = secret_offers(mix64(r.seed ^ (kSaltEvent + 333 + uint64_t(r.floor) * 100 + uint64_t(r.node))), r.unavailable_items(),
                                   r.seen_items, r.has("more_options"));
    for (const Offer& o : r.secret_offer)
        if (o.kind == Goods::Item) r.saw(o.item);
    g.log("secret_room", {{"cards", int(r.secret_offer.size())}});
    return true;
}

bool secret_take(Game& g, int choice, std::vector<Offer>* loot, int slot) {
    Run& r = g.run;
    if (r.phase != Phase::Intermezzo || !r.secret || r.secret_taken >= 0 || choice < 0 || choice >= int(r.secret_offer.size())) return false;
    const Offer o = r.secret_offer[size_t(choice)];
    if (o.kind == Goods::Item && r.has(o.item)) return false;
    gain(g, o, loot, slot);
    r.secret_taken = choice;
    return true;
}

namespace {
// Il costo di una scelta, tolto quello che paga il Piede di porco (una chiave, se no una bomba)
std::pair<int, int> event_cost(const Run& r, const EventChoice& c) {
    int keys = c.keys, bombs = c.bombs;
    if (r.crowbar) {
        if (keys > 0) keys--;
        else if (bombs > 0) bombs--;
    }
    return {keys, bombs};
}
} // namespace

bool can_afford(const Run& r, const EventChoice& c) {
    auto [keys, bombs] = event_cost(r, c);
    return r.keys >= keys && r.bombs >= bombs && r.coins >= c.coins;
}

bool event_choose(Game& g, int choice, std::vector<Offer>* loot, std::vector<Event>* events) {
    Run& r = g.run;
    const Node* n = r.current_node();
    const EventDef* d = event_def(r.event);
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Event || !d || !r.event_result.empty() || choice < 0 ||
        choice >= int(d->choices.size()))
        return false;
    const EventChoice& c = d->choices[size_t(choice)];
    if (!can_afford(r, c)) return false;
    auto [keys, bombs] = event_cost(r, c);
    if (keys != c.keys || bombs != c.bombs) r.crowbar = false;
    r.keys -= keys;
    r.bombs -= bombs;
    r.coins -= c.coins;
    Rng rng(r.seed, kSaltEvent + 90000 + uint64_t(r.floor) * 100 + uint64_t(r.node) + uint64_t(choice) * 7);
    // Col Quadrifoglio gli esiti che danno qualcosa senza danni sono più probabili
    std::vector<double> p;
    std::vector<bool> good;
    for (const auto& o : c.outcomes) {
        p.push_back(o.p);
        good.push_back((!o.gain.empty() || o.secret || o.reveal) && o.hearts >= 0);
    }
    const EventOutcome* out = c.outcomes.empty() ? nullptr : &c.outcomes[size_t(pick_outcome(rng.uniform(), p, good, r.has("quadrifoglio")))];
    r.event_result = out ? out->text : "...";
    if (out) {
        for (const auto& gn : out->gain) gain(g, gn, loot);
        std::vector<Event> local;
        lose_hit(g, local, -out->hearts); // un colpo solo, anche se vale un cuore intero
        if (events) events->insert(events->end(), local.begin(), local.end());
        if (out->reveal) r.revealed_floor = r.floor;
        if (out->secret) r.secret_door = true; // la porta della secret room: si entra con ENTRA
    }
    g.log("event", {{"id", r.event}, {"choice", choice}, {"result", r.event_result}});
    return true;
}

std::string gamble(Game& g, int game, std::vector<Offer>* loot, std::vector<Event>* events, int* outcome) {
    Run& r = g.run;
    const Node* n = r.current_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Gamble || !r.node_open) return "";
    // Ogni giocata ha il suo stream casuale: si gioca quante volte si vuole
    Rng rng(r.seed, kSaltEvent + 200000 + uint64_t(r.plays++) * 7919 + uint64_t(r.floor) * 101 + uint64_t(r.node));
    std::string text;
    if (game == 0) { // slot machine
        if (r.coins < kSlotPrice || is_exploded(r, Target::Slot)) return "";
        r.coins -= kSlotPrice;
        int k = pick_outcome(rng.uniform(), {0.50, 0.25, 0.13, 0.08, 0.04}, {false, true, true, true, true}, r.has("quadrifoglio"));
        int out = 0;
        if (k == 0) text = "Niente, ritenta.";
        else if (k == 1) out = 1, text = "Tre ciliegie!", gain(g, {Goods::Coins, "", 9}, loot);
        else if (k == 2) out = 2, text = "Tre campane: un sacchetto!", gain(g, {Goods::Sack, "", 1}, loot);
        else if (k == 3) {
            bool key = rng.chance(0.5);
            out = key ? 3 : 4;
            text = key ? "Tre chiavi: una chiave!" : "Tre bombe: una bomba!";
            gain(g, {key ? Goods::Key : Goods::Bomb, "", 1}, loot);
        } else out = 5, text = "JACKPOT! Una cassa!", gain(g, {Goods::Chest, "", 1}, loot);
        if (outcome) *outcome = out;
    } else if (game == 1) { // mendicante: dona coins; dopo un po' regala un item e se ne va
        if (!beggar_here(r, 1) || r.coins < kBeggarPrice) return "";
        r.coins -= kBeggarPrice;
        r.beggar_paid++;
        if (r.beggar_paid >= beggar_need(r, r.beggar_need)) {
            std::vector<std::string> owned = r.unavailable_items();
            auto pick = treasure_choice(rng.next(), owned, r.seen_items);
            if (!pick.empty()) gain(g, {Goods::Item, pick[0], 1}, loot);
            else gain(g, {Goods::Chest, "", 1}, loot);
            text = "Il mendicante ti regala qualcosa e se ne va.";
        } else if (rng.chance(0.25 * (r.has("quadrifoglio") ? kLuck : 1.0))) {
            text = "Ti ringrazia e ti dà una moneta.";
            gain(g, {Goods::Coins, "", 1}, loot);
        } else {
            text = "Ti ringrazia.";
        }
    } else if (game == 2) { // mendicante del sangue: mezzo cuore alla volta, anche l'ultimo
        if (!beggar_here(r, 2)) return "";
        std::vector<Event> local;
        lose_half(g, local);
        if (events) events->insert(events->end(), local.begin(), local.end());
        r.blood_paid++;
        double x = rng.uniform();
        if (x < 0.55) text = "Ti dà delle monete.", gain(g, {Goods::Coins, "", rng.irange(4, 9)}, loot);
        else if (x < 0.8) text = "Ti dà un sacchetto.", gain(g, {Goods::Sack, "", 1}, loot);
        else text = "Ti dà una cassa!", gain(g, {Goods::Chest, "", 1}, loot);
        if (r.blood_paid >= beggar_need(r, r.blood_need)) {
            std::vector<std::string> owned = r.unavailable_items();
            auto pick = treasure_choice(rng.next(), owned, r.seen_items);
            if (!pick.empty()) gain(g, {Goods::Item, pick[0], 1}, loot);
            text += " Poi ti lascia un regalo e sparisce.";
        }
        for (const auto& e : local)
            if (e.type == EventType::Death) text = "Il mendicante del sangue ha preso troppo: sei morto. " + text;
    } else if (game == 3 || game == 4) { // i mendicanti delle chiavi e delle bombe: una alla volta, poi un item
        bool keys = game == 3;
        if (!beggar_here(r, game) || (keys ? r.keys : r.bombs) < 1) return "";
        (keys ? r.keys : r.bombs)--;
        int& paid = keys ? r.key_paid : r.bomb_paid;
        paid++;
        bool lucky = r.has("quadrifoglio");
        if (paid >= beggar_need(r, keys ? r.key_need : r.bomb_need)) {
            std::string id = pool_item(Pool::Treasure, rng.next(), r.unavailable_items(), r.seen_items);
            gain(g, id.empty() ? Offer{Goods::Chest, "", 1} : Offer{Goods::Item, id, 1}, loot);
            text = "Ti regala qualcosa e se ne va.";
        } else if (keys) {
            int k = pick_outcome(rng.uniform(), {0.30, 0.15, 0.55}, {true, true, false}, lucky);
            if (k == 0) text = "Ti dà un sacchetto.", gain(g, {Goods::Sack, "", 1}, loot);
            else if (k == 1) text = "Ti dà una cassa!", gain(g, {Goods::Chest, "", 1}, loot);
            else text = "Si mette la chiave in tasca e ti ringrazia.";
        } else {
            int k = pick_outcome(rng.uniform(), {0.35, 0.20, 0.10, 0.35}, {true, true, true, false}, lucky);
            if (k == 0) text = "Ti dà delle monete.", gain(g, {Goods::Coins, "", rng.irange(3, 7)}, loot);
            else if (k == 1) text = "Ti dà una chiave.", gain(g, {Goods::Key, "", 1}, loot);
            else if (k == 2) text = "Ti dà un sacchetto.", gain(g, {Goods::Sack, "", 1}, loot);
            else text = "Si mette la bomba in tasca, con cura.";
        }
    } else {
        return "";
    }
    g.log("gamble", {{"game", game}, {"result", text}});
    return text;
}

bool beggar_here(const Run& r, int which) {
    static const Target who[] = {Target::Beggar, Target::Beggar, Target::BloodBeggar, Target::KeyBeggar, Target::BombBeggar};
    if (which >= 1 && which <= 4 && is_exploded(r, who[which])) return false; // al suo posto un cratere
    if (which == 1) return r.beggar_need > 0 && r.beggar_paid < beggar_need(r, r.beggar_need);
    if (which == 3) return r.key_need > 0 && r.key_paid < beggar_need(r, r.key_need);
    if (which == 4) return r.bomb_need > 0 && r.bomb_paid < beggar_need(r, r.bomb_need);
    return r.blood_need > 0 && r.blood_paid < beggar_need(r, r.blood_need);
}

// ---------------------------------------------------------------- le bombe (§9)

int beggar_need(const Run& r, int need) { return r.has("rosario") ? std::max(1, need - 2) : need; }

double room_focus_bonus(const Run& r, int distraction) { return focus_bonus(distraction) * (r.has("cuffie") ? 2 : 1); }

bool devil_free(const Run& r) { return r.has("anello_patto") && !r.pact_free_used; }

int shop_price(const Run& r, const Offer& o) { return std::max(1, int(std::lround(o.price * r.shop_factor))); }

Statue statue_here(const Run& r) {
    if (r.phase != Phase::Intermezzo) return Statue::None;
    if (r.angel) return Statue::Angel;
    const Node* n = r.current_node();
    if (!n || !r.node_open) return Statue::None;
    switch (n->type) {
    case NodeType::Shop: return Statue::Cat;
    case NodeType::Treasure: return Statue::Dragon;
    case NodeType::Event: return r.secret ? Statue::Keeper : Statue::Sphinx;
    case NodeType::Gamble: return Statue::Goddess;
    case NodeType::Devil: return Statue::Idol;
    case NodeType::Break: return Statue::Thinker;
    case NodeType::Bedroom: return Statue::Morpheus;
    default: return Statue::None;
    }
}

namespace {
int explode_key(const Run& r, Target t) { return t == Target::Statue ? 100 + int(statue_here(r)) : int(t); }
} // namespace

int bombs_for(const Run& r, Target t) { return t == Target::Statue && statue_here(r) == Statue::Idol ? 2 : 1; }

bool is_exploded(const Run& r, Target t) {
    return std::find(r.exploded.begin(), r.exploded.end(), explode_key(r, t)) != r.exploded.end();
}

bool can_explode(const Run& r, Target t) {
    if (r.phase != Phase::Intermezzo || r.bombs < bombs_for(r, t) || is_exploded(r, t)) return false;
    if (t == Target::Statue) return statue_here(r) != Statue::None;
    const Node* n = r.current_node();
    if (r.angel || !n || !r.node_open || r.node_done) return false;
    switch (t) {
    case Target::Slot: case Target::Chicken: case Target::Aviator: case Target::Roulette: case Target::Russian:
        return n->type == NodeType::Gamble;
    case Target::Beggar: return n->type == NodeType::Gamble && beggar_here(r, 1);
    case Target::BloodBeggar: return n->type == NodeType::Gamble && beggar_here(r, 2);
    case Target::KeyBeggar: return n->type == NodeType::Gamble && beggar_here(r, 3);
    case Target::BombBeggar: return n->type == NodeType::Gamble && beggar_here(r, 4);
    case Target::Bed: return n->type == NodeType::Bedroom && r.bed != 3;
    default: return false;
    }
}

namespace {
// Le statue (§9.2): una per stanza, si fa esplodere una volta. Un item da una statua è sempre mai uscito nel suo pool
std::string explode_statue(Game& g, Statue s, Rng& rng, double now, std::vector<Offer>* loot, std::vector<Event>& local) {
    Run& r = g.run;
    bool lucky = r.has("quadrifoglio");
    bool full = r.hearts >= r.max_hearts;
    auto give = [&](Offer o) { gain(g, o, loot); };
    auto coins = [&](int a, int b) { give({Goods::Coins, "", rng.irange(a, b)}); };
    auto hit = [&](int halves) { lose_hit(g, local, halves); };
    auto fresh = [&](Pool pool) {
        std::string id = fresh_item(pool, rng.next(), r.unavailable_items(), r.seen_items);
        if (!id.empty()) r.saw(id);
        give(id.empty() ? Offer{Goods::Chest, "", 1} : Offer{Goods::Item, id, 1});
    };
    auto curse = [&](int c, const char* name) {
        r.curses_next |= c;
        return std::string("La statua ti maledice: ") + name + ".";
    };
    auto pick = [&](std::vector<double> p, std::vector<bool> good) { return pick_outcome(rng.uniform(), std::move(p), good, lucky); };
    switch (s) {
    case Statue::Angel: {
        // Prima di scegliere rende di più, ma le scelte spariscono: gli esiti buoni raddoppiano, coins 25-50, danni e niente
        // si dividono il resto. A vita piena la cura passa alle coins
        bool before = r.angel_taken < 0 && !r.angel_offer.empty();
        if (before) r.angel_offer.clear();
        std::vector<double> p = before ? std::vector<double>{0.30, 0.30, 0.20, 0.10, 0.0375, 0.025, 0.0125, 0.025}
                                       : std::vector<double>{0.30, 0.15, 0.10, 0.05, 0.15, 0.10, 0.05, 0.10};
        if (full) p[0] += p[1], p[1] = 0;
        int k = pick(p, {false, true, true, true, false, false, false, false}); // le coins sono neutre
        switch (k) {
        case 0: before ? coins(25, 50) : coins(1, 50); return "Monete dalle ali di marmo.";
        case 1: r.hearts = r.max_hearts; return "Una luce ti avvolge: tutta la vita torna.";
        case 2: give({Goods::Megatoken, "", 1}); return "Nell'aureola c'era un MEGATOKEN!";
        case 3: fresh(Pool::Angel); return "Tra le macerie, un dono dell'angelo.";
        case 4: hit(2); return "Le ali crollano su di te.";
        case 5: return curse(kCurseRush, "curse of rush");
        case 6: return curse(kCursePenitence, "curse of penitence");
        default: return "Il marmo si sbriciola. Niente.";
        }
    }
    case Statue::Cat: {
        int k = pick({0.30, 0.10, 0.05, 0.15, 0.10, 0.05, 0.25}, {true, true, true, false, false, false, false});
        switch (k) {
        case 0: coins(5, 30); return "Dalla pancia del gatto piovono monete.";
        case 1:
            r.shop = shop_stock(rng.next(), r.all_items(), !r.active.empty() || !r.active2.empty(), r.has("sconto"), r.seen_items,
                                r.has("more_options") ? 3 : 2);
            for (const Offer& o : r.shop)
                if (o.kind == Goods::Item) r.saw(o.item);
            return "Il mercante corre a rifornire gli scaffali: merce nuova.";
        case 2: r.shop_factor = 0.5; return "Il mercante si spaventa: tutto a metà prezzo.";
        case 3: r.shop_factor = 1.5; return "Il mercante si offende: prezzi +50%.";
        case 4: hit(1); return "Una zampa d'oro ti colpisce.";
        case 5: return curse(kCurseFamine, "curse of famine");
        default: return "Il gatto smette di salutare. Niente.";
        }
    }
    case Statue::Dragon: {
        int k = pick({0.20, 0.15, 0.05, 0.15, 0.05, 0.40}, {true, true, true, false, false, false});
        switch (k) {
        case 0: coins(5, 20); return "Il mucchio d'oro è vero, almeno in parte.";
        case 1: give({Goods::Key, "", 1}); return "Tra le scaglie, una chiave.";
        case 2: fresh(Pool::Treasure); return "Il drago custodiva un tesoro in più!";
        case 3: hit(2); return "La coda di pietra ti travolge.";
        case 4: return curse(kCurseRush, "curse of rush");
        default: return "Pietra e polvere. Niente.";
        }
    }
    case Statue::Sphinx: {
        int k = pick({0.15, 0.10, 0.05, 0.15, 0.05, 0.05, 0.05, 0.40}, {true, true, true, false, false, false, false, false});
        switch (k) {
        case 0: give({rng.chance(0.5) ? Goods::Key : Goods::Bomb, "", 1}); return "La sfinge lascia cadere qualcosa.";
        case 1: r.revealed_floor = r.floor; return "Sotto la sabbia, la planimetria del piano.";
        case 2: r.secret_door = true; return "Dietro la sfinge si apre una porta!";
        case 3: hit(1); return "La sabbia ti graffia.";
        case 4: return curse(kCursePenitence, "curse of penitence");
        case 5: return curse(kCurseFamine, "curse of famine");
        case 6: return curse(kCurseBlindness, "curse of blindness");
        default: return "L'enigma resta un enigma. Niente.";
        }
    }
    case Statue::Goddess: {
        int k = pick({0.20, 0.05, 0.02, 0.15, 0.10, 0.05, 0.43}, {true, true, true, false, false, false, false});
        switch (k) {
        case 0: coins(10, 40); return "La ruota della fortuna gira per te!";
        case 1: give({Goods::Chest, "", 1}); return "Dalla ruota rotola una cassa.";
        case 2: give({Goods::Vault, "", 1}); return "La dea ti lascia un forziere!";
        case 3: r.coins -= r.coins / 2; return "La fortuna gira: perdi metà delle coins.";
        case 4: hit(1); return "La benda ti frusta in faccia.";
        case 5: return curse(kCurseBlindness, "curse of blindness");
        default: return "La dea resta bendata. Niente.";
        }
    }
    case Statue::Idol: { // alto rischio, alta ricompensa
        int k = pick({0.15, 0.10, 0.10, 0.05, 0.20, 0.15, 0.10, 0.10, 0.05}, {true, true, true, true, false, false, false, false, false});
        switch (k) {
        case 0: fresh(Pool::Devil); return "L'idolo ti cede un patto, gratis.";
        case 1: give({Goods::Token, "", 5}); return "Dagli occhi rossi escono 5 token.";
        case 2: r.max_hearts += 2, r.hearts += 2; return "Un cuore in più, per sempre.";
        case 3: give({Goods::Megatoken, "", 2}); return "Due MEGATOKEN nell'ossidiana!";
        case 4:
            if (r.max_hearts - r.borrowed > 2) r.max_hearts -= 2, r.hearts = std::min(r.hearts, r.max_hearts);
            return "L'idolo si prende un tuo cuore, per sempre.";
        case 5: hit(4); return "L'ossidiana esplode: due cuori.";
        case 6: return curse(kCursePenitence, "curse of penitence");
        case 7: return curse(kCurseRush, "curse of rush");
        default: return "L'idolo tace. Niente.";
        }
    }
    case Statue::Thinker: {
        int k = pick({0.15, 0.03, 0.15, 0.10, 0.10, 0.47}, {true, true, true, false, false, false});
        switch (k) {
        case 0: give({Goods::Token, "", 1}); return "Il Pensatore aveva in mano un token.";
        case 1: give({Goods::Megatoken, "", 1}); return "Un MEGATOKEN, pensato a lungo.";
        case 2: coins(3, 10); return "Monete di bronzo.";
        case 3: hit(1); return "Una scheggia di bronzo ti colpisce.";
        case 4: return curse(kCurseRestless, "curse of restless");
        default: return "Il Pensatore continua a pensare. Niente.";
        }
    }
    case Statue::Morpheus: {
        int k = pick({0.10, 0.10, 0.10, 0.10, 0.10, 0.50}, {true, true, true, false, false, false});
        switch (k) {
        case 0: give({Goods::Token, "", 1}); return "Il papavero nascondeva un token.";
        case 1:
            pause_current(r, now);
            start_break(r, BreakKind::Nap, nap_minutes(r) * 60, Phase::Intermezzo, now);
            return "Morfeo ti addormenta: un sonno gratis.";
        case 2:
            if (full) {
                coins(3, 8);
                return "Sogni d'oro: monete.";
            }
            r.hearts = std::min(r.max_hearts, r.hearts + 2);
            return "Un sogno ti rimette in forze.";
        case 3: hit(1); return "Un incubo ti morde.";
        case 4: return curse(kCurseRestless, "curse of restless");
        default: return "Morfeo dorme ancora. Niente.";
        }
    }
    case Statue::Keeper: {
        int k = pick({0.25, 0.10, 0.05, 0.10, 0.05, 0.10, 0.35}, {true, true, true, false, false, false, false});
        switch (k) {
        case 0: coins(5, 20); return "Il Custode lascia cadere delle monete.";
        case 1: give({Goods::Bomb, "", 2}); return "Sotto il cappuccio, 2 bombe.";
        case 2: fresh(Pool::Secret); return "Il Custode custodiva un segreto.";
        case 3: hit(1); return "Il dito sulle labbra ti colpisce.";
        case 4: hit(2); return "Il Custode crolla su di te.";
        case 5: return curse(kCurseBlindness, "curse of blindness");
        default: return "Il Custode non dice niente.";
        }
    }
    case Statue::None: break;
    }
    return "";
}
} // namespace

std::string explode(Game& g, Target t, double now, std::vector<Offer>* loot, std::vector<Event>* events) {
    Run& r = g.run;
    if (!can_explode(r, t)) return "";
    Statue statue = t == Target::Statue ? statue_here(r) : Statue::None;
    r.bombs -= bombs_for(r, t);
    int key = explode_key(r, t);
    r.exploded.push_back(key);
    Rng rng(r.seed, kSaltBoom + uint64_t(r.lap) * 1000003 + uint64_t(r.floor) * 10007 + uint64_t(std::max(0, r.node)) * 101 +
                        uint64_t(key) * 7 + (r.angel ? 50000 : 0));
    bool lucky = r.has("quadrifoglio");
    std::vector<Event> local;
    auto give = [&](Offer o) { gain(g, o, loot); };
    auto coins = [&](int a, int b) { give({Goods::Coins, "", rng.irange(a, b)}); };
    auto hit = [&](int halves) { lose_hit(g, local, halves); };
    bool full = r.hearts >= r.max_hearts;
    auto heal = [&](int halves) { r.hearts = std::min(r.max_hearts, r.hearts + halves); };
    auto curse = [&](int c) { r.curses_next |= c; };
    // Il minigioco in corso su quel gioco è perso
    MiniGame mini = t == Target::Chicken ? MiniGame::Chicken : t == Target::Aviator ? MiniGame::Aviator
                  : t == Target::Russian ? MiniGame::Roulette : MiniGame::None;
    if (mini != MiniGame::None && r.mini == mini) r.mini = MiniGame::None, r.mini_bet = 0, r.mini_lane = 0;
    bool bed_used = r.bed != 0; // il letto già usato può maledire il riposo
    if (t == Target::Bed) r.bed = 3;
    auto pick = [&](std::vector<double> p, std::vector<bool> good) { return pick_outcome(rng.uniform(), std::move(p), good, lucky); };
    std::string text = "Il fumo si dirada: niente.";
    switch (t) {
    case Target::Slot: {
        int k = pick({0.12, 0.03, 0.15, 0.70}, {true, true, false, false});
        if (k == 0) text = "Il cassetto delle monete salta fuori!", coins(10, 25);
        else if (k == 1) text = "Tra i rottami c'è una cassa!", give({Goods::Chest, "", 1});
        else if (k == 2) text = "Una scheggia di vetro ti colpisce.", hit(1);
        break;
    }
    case Target::Chicken: {
        int k = pick({0.15, 0.10, 0.75}, {true, false, false});
        if (k == 0 && full) text = "Pollo arrosto, ma sei sazio: lo rivendi.", coins(3, 8);
        else if (k == 0) text = "Pollo arrosto: ti rimetti in forze.", heal(2);
        else if (k == 1) text = "Ti becca un'ultima volta.", hit(1);
        break;
    }
    case Target::Aviator: {
        int k = pick({0.10, 0.04, 0.15, 0.71}, {true, true, false, false});
        if (k == 0) text = "Il carico si sparge: monete ovunque!", coins(8, 20);
        else if (k == 1) text = "Dalla stiva cade una cassa!", give({Goods::Chest, "", 1});
        else if (k == 2) text = "Un pezzo di fusoliera ti colpisce.", hit(1);
        break;
    }
    case Target::Roulette: {
        int k = pick({0.12, 0.12, 0.76}, {true, false, false});
        if (k == 0) text = "Le fiches del banco sono tue!", coins(8, 20);
        else if (k == 1) text = "La ruota si spacca e una scheggia ti colpisce.", hit(1);
        break;
    }
    case Target::Russian: {
        int k = pick({0.10, 0.25, 0.65}, {true, false, false});
        if (k == 0) text = "Recuperi i proiettili: 2 bombe!", give({Goods::Bomb, "", 2});
        else if (k == 1) text = "BANG! Parte un colpo.", hit(2);
        break;
    }
    case Target::Beggar: case Target::BloodBeggar: case Target::KeyBeggar: case Target::BombBeggar: {
        double good2 = t == Target::Beggar || t == Target::KeyBeggar ? 0.14 : t == Target::BloodBeggar ? 0.10 : 0.20;
        double hurt = t == Target::Beggar || t == Target::KeyBeggar ? 0.15 : t == Target::BloodBeggar ? 0.20 : 0.30;
        int k = pick({0.06, good2, hurt, 1 - 0.06 - good2 - hurt}, {true, true, false, false});
        if (k == 0) {
            text = "Il mendicante sparisce, ma il suo regalo resta.";
            std::string id = pool_item(Pool::Treasure, rng.next(), r.unavailable_items(), r.seen_items);
            give(id.empty() ? Offer{Goods::Chest, "", 1} : Offer{Goods::Item, id, 1});
        } else if (k == 1) {
            if (t == Target::Beggar) text = "Le sue monete rotolano da te.", coins(4, 10);
            else if (t == Target::KeyBeggar) text = "Due chiavi cadono dal mantello.", give({Goods::Key, "", 2});
            else if (t == Target::BombBeggar) text = "Le sue bombe sono intatte: 3 bombe!", give({Goods::Bomb, "", 3});
            else if (full) text = "Il sangue si cristallizza in monete.", coins(3, 8);
            else text = "Il sangue torna a te: un cuore.", heal(2);
        } else if (k == 2) {
            if (t == Target::BombBeggar) text = "Reazione a catena!", hit(2);
            else text = "L'esplosione ti travolge.", hit(1);
        } else text = "Al suo posto resta un cratere fumante.";
        break;
    }
    case Target::Bed: {
        int k = bed_used ? pick({0.05, 0.10, 0.15, 0.10, 0.60}, {true, true, false, false, false})
                         : pick({0.05, 0.10, 0.15, 0.70}, {true, true, false, false});
        if (k == 0) text = "Sotto il materasso c'era un MEGATOKEN!", give({Goods::Megatoken, "", 1});
        else if (k == 1) text = "Monete tra i cuscini.", coins(3, 8);
        else if (k == 2) text = "Una molla impazzita ti colpisce.", hit(1);
        else if (k == 3 && bed_used) text = "Non riuscirai più a riposare: curse of restless.", curse(kCurseRestless);
        else text = "Il letto brucia. Niente.";
        break;
    }
    case Target::Statue: text = explode_statue(g, statue, rng, now, loot, local); break;
    }
    if (events) events->insert(events->end(), local.begin(), local.end());
    g.log("explode", {{"target", int(t)}, {"statue", int(statue)}, {"result", text}});
    return text;
}

double roulette_multiplier(int pulls) {
    if (pulls <= 0) return 1;
    return 0.95 * kRouletteChambers / double(kRouletteChambers - pulls); // il banco tiene il 5%
}

double chicken_risk(int lane) { return 0.10 + 0.025 * lane; }

double chicken_multiplier(int lanes) {
    double p = 1;
    for (int i = 0; i < lanes; ++i) p *= 1 - chicken_risk(i);
    return lanes == 0 ? 1 : 0.95 / p; // il banco si tiene il 5%
}

namespace {
bool in_gamble_room(const Run& r) {
    const Node* n = r.current_node();
    return r.phase == Phase::Intermezzo && n && n->type == NodeType::Gamble && r.node_open;
}
} // namespace

bool chicken_start(Game& g, int bet) {
    Run& r = g.run;
    if (is_exploded(r, Target::Chicken)) return false;
    if (!in_gamble_room(r) || r.mini != MiniGame::None || bet <= 0 || r.coins < bet) return false;
    r.coins -= bet;
    r.mini = MiniGame::Chicken, r.mini_bet = bet, r.mini_lane = 0;
    r.plays++;
    g.log("chicken_start", {{"bet", bet}});
    return true;
}

int chicken_step(Game& g) {
    Run& r = g.run;
    if (r.mini != MiniGame::Chicken || r.mini_lane >= kChickenLanes) return -1;
    Rng rng(r.seed, kSaltEvent + 300000 + uint64_t(r.plays) * 7919 + uint64_t(r.mini_lane));
    if (rng.chance(chicken_risk(r.mini_lane))) {
        g.log("chicken_lost", {{"bet", r.mini_bet}, {"lane", r.mini_lane}});
        r.mini = MiniGame::None, r.mini_bet = 0;
        return 0;
    }
    r.mini_lane++;
    return 1;
}

int chicken_cashout(Game& g, std::vector<Offer>* loot) {
    Run& r = g.run;
    if (r.mini != MiniGame::Chicken || r.mini_lane == 0) return 0;
    int won = int(std::floor(r.mini_bet * chicken_multiplier(r.mini_lane)));
    gain(g, {Goods::Coins, "", won}, loot);
    g.log("chicken_won", {{"bet", r.mini_bet}, {"lane", r.mini_lane}, {"won", won}});
    r.mini = MiniGame::None, r.mini_bet = 0, r.mini_lane = 0;
    return won;
}

bool wheel_red(int n) {
    static const int reds[] = {1, 3, 5, 7, 9, 12, 14, 16, 18, 19, 21, 23, 25, 27, 30, 32, 34, 36};
    return std::find(std::begin(reds), std::end(reds), n) != std::end(reds);
}

int wheel_payout(const WheelBet& b, int n) {
    bool hit = false;
    int mult = 2; // le chance semplici pagano 1 a 1
    switch (b.kind) {
    case WheelBetKind::Number: hit = n == b.number, mult = 36; break; // 35 a 1
    case WheelBetKind::Red: hit = n > 0 && wheel_red(n); break;
    case WheelBetKind::Black: hit = n > 0 && !wheel_red(n); break;
    case WheelBetKind::Even: hit = n > 0 && n % 2 == 0; break;
    case WheelBetKind::Odd: hit = n % 2 == 1; break;
    case WheelBetKind::Low: hit = n >= 1 && n <= 18; break;
    case WheelBetKind::High: hit = n >= 19; break;
    case WheelBetKind::Dozen1: hit = n >= 1 && n <= 12, mult = 3; break; // 2 a 1
    case WheelBetKind::Dozen2: hit = n >= 13 && n <= 24, mult = 3; break;
    case WheelBetKind::Dozen3: hit = n >= 25, mult = 3; break;
    }
    return hit ? b.amount * mult : 0;
}

int wheel_spin(Game& g, const std::vector<WheelBet>& bets, int* number, std::vector<Offer>* loot) {
    Run& r = g.run;
    int total = 0;
    for (const auto& b : bets) total += std::max(0, b.amount);
    if (is_exploded(r, Target::Roulette)) return -1;
    if (!in_gamble_room(r) || r.mini != MiniGame::None || total <= 0 || r.coins < total) return -1;
    r.coins -= total;
    r.plays++;
    Rng rng(r.seed, kSaltEvent + 600000 + uint64_t(r.plays) * 7919);
    int n = rng.irange(0, 36);
    int won = 0;
    for (const auto& b : bets) won += wheel_payout(b, n);
    if (won > 0) gain(g, {Goods::Coins, "", won}, loot);
    if (number) *number = n;
    g.log("wheel", {{"bet", total}, {"number", n}, {"won", won}});
    return won;
}

bool roulette_start(Game& g, int bet) {
    Run& r = g.run;
    if (is_exploded(r, Target::Russian)) return false;
    if (!in_gamble_room(r) || r.mini != MiniGame::None || bet <= 0 || r.coins < bet) return false;
    r.coins -= bet;
    r.plays++;
    Rng rng(r.seed, kSaltEvent + 500000 + uint64_t(r.plays) * 7919);
    r.mini = MiniGame::Roulette, r.mini_bet = bet, r.mini_lane = 0;
    r.mini_crash = rng.irange(1, kRouletteChambers);
    g.log("roulette_start", {{"bet", bet}});
    return true;
}

int roulette_pull(Game& g, std::vector<Event>* events) {
    Run& r = g.run;
    if (r.mini != MiniGame::Roulette || r.mini_lane >= kRouletteChambers - 1) return -1;
    if (r.mini_lane + 1 == int(r.mini_crash)) {
        g.log("roulette_bang", {{"bet", r.mini_bet}, {"pulls", r.mini_lane}});
        r.mini = MiniGame::None, r.mini_bet = 0, r.mini_lane = 0;
        std::vector<Event> local;
        lose_hit(g, local, 2); // un cuore intero: con l'ultimo cuore si muore
        if (events) events->insert(events->end(), local.begin(), local.end());
        return 0;
    }
    r.mini_lane++;
    return 1;
}

int roulette_cashout(Game& g, std::vector<Offer>* loot) {
    Run& r = g.run;
    if (r.mini != MiniGame::Roulette || r.mini_lane == 0) return 0;
    int won = int(std::floor(r.mini_bet * roulette_multiplier(r.mini_lane)));
    gain(g, {Goods::Coins, "", won}, loot);
    g.log("roulette_won", {{"bet", r.mini_bet}, {"pulls", r.mini_lane}, {"won", won}});
    r.mini = MiniGame::None, r.mini_bet = 0, r.mini_lane = 0;
    return won;
}

double aviator_multiplier(double seconds) { return std::exp(0.09 * std::max(0.0, seconds)); }

bool aviator_start(Game& g, int bet, double now) {
    Run& r = g.run;
    if (is_exploded(r, Target::Aviator)) return false;
    if (!in_gamble_room(r) || r.mini != MiniGame::None || bet <= 0 || r.coins < bet) return false;
    r.coins -= bet;
    r.plays++;
    Rng rng(r.seed, kSaltEvent + 400000 + uint64_t(r.plays) * 7919);
    // Punto di crash con il 4% al banco: P(crash > m) = 0,96 / m
    double u = rng.uniform();
    r.mini_crash = std::clamp(0.96 / std::max(1e-9, 1 - u), 1.0, 100.0);
    r.mini = MiniGame::Aviator, r.mini_bet = bet, r.mini_start = now;
    g.log("aviator_start", {{"bet", bet}});
    return true;
}

double aviator_now(const Run& r, double now) {
    if (r.mini != MiniGame::Aviator) return 1;
    return std::min(aviator_multiplier(now - r.mini_start), r.mini_crash);
}

bool aviator_flown(const Run& r, double now) {
    return r.mini == MiniGame::Aviator && aviator_multiplier(now - r.mini_start) >= r.mini_crash;
}

int aviator_cashout(Game& g, double now, std::vector<Offer>* loot) {
    Run& r = g.run;
    if (r.mini != MiniGame::Aviator || aviator_flown(r, now)) return 0;
    double m = aviator_multiplier(now - r.mini_start);
    int won = int(std::floor(r.mini_bet * m));
    gain(g, {Goods::Coins, "", won}, loot);
    g.log("aviator_won", {{"bet", r.mini_bet}, {"x", m}, {"won", won}});
    r.mini = MiniGame::None, r.mini_bet = 0;
    return won;
}

void aviator_settle(Game& g, double now) {
    Run& r = g.run;
    if (!aviator_flown(r, now)) return;
    g.log("aviator_lost", {{"bet", r.mini_bet}, {"crash", r.mini_crash}});
    r.mini = MiniGame::None, r.mini_bet = 0;
}

bool devil_can_pay(const Game& g, bool tokens) {
    const Run& r = g.run;
    if (devil_free(r)) return true;
    if (tokens) return available_tokens(g) >= kDevilTokens;
    return r.max_hearts - r.borrowed - kDevilHalves >= 2; // almeno un cuore massimo deve restare (quelli in prestito non contano)
}

bool devil_take(Game& g, int deal, std::vector<Event>* events, int slot, bool tokens) {
    (void)events;
    Run& r = g.run;
    const Node* n = r.current_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Devil || deal < 0 || deal >= int(r.devil.size())) return false;
    DevilDeal& d = r.devil[size_t(deal)];
    if (d.taken || r.has(d.item) || !devil_can_pay(g, tokens)) return false; // un item già tuo non si paga
    if (devil_free(r)) r.pact_free_used = true; // il primo patto della stanza: gratis
    else if (tokens) {
        for (int i = 0; i < kDevilTokens; ++i) {
            if (r.tokens_earned > 0) r.tokens_earned--;
            else g.profile->tokens--;
        }
    } else { // un cuore massimo per sempre, con il cuore che conteneva
        r.max_hearts -= kDevilHalves;
        r.hearts = std::min(r.hearts, r.max_hearts);
    }
    gain(g, {Goods::Item, d.item, 1}, nullptr, slot);
    d.taken = true;
    g.log("devil_deal", {{"item", d.item}, {"tokens", tokens}});
    return true;
}

void open_angel_room(Run& r) { open_angel(r); }

bool angel_take(Game& g, int choice, std::vector<Offer>* loot, int slot) {
    Run& r = g.run;
    if (!r.angel || r.angel_taken >= 0 || choice < 0 || choice >= int(r.angel_offer.size())) return false;
    const Offer& o = r.angel_offer[size_t(choice)];
    if (o.kind == Goods::Item && r.has(o.item)) return false;
    gain(g, o, loot, slot);
    r.angel_taken = choice; // l'altra si spegne; si esce con ESCI
    g.log("angel_taken", {{"kind", int(o.kind)}, {"item", o.item}, {"amount", o.amount}});
    return true;
}

void angel_leave(Game& g) {
    g.run.angel = false;
    g.run.exploded.clear();
    g.run.angel_offer.clear();
    g.run.angel_taken = -1;
}

double blood_left(const Run& r, double now) { return r.blood_end > 0 ? std::max(0.0, r.blood_end - now) : 0; }

namespace {
// Dentro un nodo, prima di uscirne: in stanza, in autocorrezione, o in un nodo che non è una stanza
bool inside_node(const Run& r) {
    return r.phase == Phase::Room || r.phase == Phase::Correction || (r.phase == Phase::Intermezzo && !r.node_done && r.current_node());
}

// Le carte ancora da prendere nella stanza in cui si è (shop, tesoro, diavolo, angel room, secret room), per D6 e Void.
// items_only: solo gli item (D6)
struct Card {
    Offer* offer = nullptr;      // shop, angelo, secret
    std::string* item = nullptr; // tesoro, diavolo
};
std::vector<Card> open_cards(Run& r, bool items_only) {
    std::vector<Card> out;
    if (r.phase != Phase::Intermezzo) return out;
    auto offers = [&](std::vector<Offer>& v, int taken) {
        if (taken >= 0) return;
        for (auto& o : v)
            if (!o.sold && (!items_only || o.kind == Goods::Item) && !(o.kind == Goods::Item && r.has(o.item))) out.push_back({&o, nullptr});
    };
    if (r.angel) {
        offers(r.angel_offer, r.angel_taken);
        return out;
    }
    const Node* n = r.current_node();
    if (!n || !r.node_open) return out;
    if (n->type == NodeType::Shop) offers(r.shop, -1);
    else if (n->type == NodeType::Event && r.secret) offers(r.secret_offer, r.secret_taken);
    else if (n->type == NodeType::Treasure && r.treasure_taken < 0) {
        for (auto& id : r.treasure)
            if (!r.has(id)) out.push_back({nullptr, &id});
    } else if (n->type == NodeType::Devil) {
        for (auto& d : r.devil)
            if (!d.taken && !r.has(d.item)) out.push_back({nullptr, &d.item});
    }
    return out;
}

// D6: ogni item in offerta e non preso diventa un altro dello stesso pool (prima quelli mai usciti); nello shop il prezzo
// segue l'item nuovo. Pace eterna resta com'è
void reroll(Game& g) {
    Run& r = g.run;
    const Node* n = r.current_node();
    Pool pool = r.angel ? Pool::Angel
              : n->type == NodeType::Shop ? Pool::Shop
              : n->type == NodeType::Treasure ? Pool::Treasure
              : n->type == NodeType::Devil ? Pool::Devil : Pool::Secret;
    for (Card c : open_cards(r, true)) {
        std::string& id = c.offer ? c.offer->item : *c.item;
        if (id == kPeaceItem) continue;
        uint64_t seed = mix64(r.seed ^ (kSaltRoll + uint64_t(r.rolls++)));
        std::string fresh = pool == Pool::Secret ? secret_item(seed, r.unavailable_items(), r.seen_items)
                                                 : pool_item(pool, seed, r.unavailable_items(), r.seen_items);
        if (fresh.empty()) continue;
        id = fresh;
        r.saw(fresh);
        if (c.offer && pool == Pool::Shop)
            c.offer->price = std::max(1, int(std::lround(item_def(fresh)->price * (r.has("sconto") ? 0.85 : 1.0))));
    }
}

// Void: assorbe tutte le carte ancora da prendere, senza pagarle (gli item contano come usciti e non si hanno), e le
// trasforma nel premio della fascia dei loro punti
void absorb(Game& g, std::vector<Offer>* loot) {
    Run& r = g.run;
    int points = 0;
    for (Card c : open_cards(r, false)) {
        if (c.offer) points += void_points(*c.offer), c.offer->sold = true;
        else points += void_points(Offer{Goods::Item, *c.item, 1});
    }
    // Le carte spariscono
    if (r.angel) r.angel_offer.clear();
    else if (r.secret) r.secret_offer.clear();
    else if (const Node* n = r.current_node(); n && n->type == NodeType::Treasure) r.treasure.clear();
    else if (n && n->type == NodeType::Devil) r.devil.clear();
    Offer prize = void_prize(mix64(r.seed ^ (kSaltRoll + 7777 + uint64_t(r.rolls++))), points, r.unavailable_items(), r.seen_items,
                             r.has("quadrifoglio"));
    g.log("void", {{"points", points}, {"kind", int(prize.kind)}, {"item", prize.item}, {"amount", prize.amount}});
    gain(g, prize, loot);
}
} // namespace

bool can_use_active(const Game& g, double now, int slot) {
    const Run& r = g.run;
    if (slot < 0 || slot >= active_slots(r)) return false;
    const std::string& id = r.slot_item(slot);
    if (id.empty() || r.slot_charge(slot) < active_max_charge(r, slot)) return false;
    // Ovunque nella run: in stanza, in autocorrezione, tra le stanze, in break
    bool anywhere = r.phase == Phase::Room || r.phase == Phase::Correction || r.phase == Phase::Intermezzo || r.phase == Phase::Break;
    if (id == "eucarestia") return anywhere && r.hearts < r.max_hearts;
    if (id == "blood_thirst") return anywhere && r.hearts > 1; // l'ultimo mezzo cuore non si paga
    if (id == "king_crimson") return anywhere && r.crimson_floor != r.floor;
    if (id == "golden_requiem") return inside_node(r) && (r.node_damage > 0 || r.deaths > r.mark_deaths);
    if (id == "false_redemption") // non sull'Enigmista: rifare un esame dopo averne visto i quesiti non vale
        return inside_node(r) && r.node_snapshot && r.false_redemption_floor != r.floor && !(r.in_room && r.room.exam);
    if (id == "redenzione") return (r.phase == Phase::Room && !r.room.exam && !r.final_boss) || (r.phase == Phase::Break && r.break_seconds > 0);
    if (id == "d6" || id == "void") return !open_cards(const_cast<Run&>(r), id == "d6").empty();
    if (id == "bussola") { // sulla mappa, se i prossimi due strati non sono già rivelati
        if (r.phase != Phase::Intermezzo || !r.node_done || r.angel || r.has("mappa") || r.revealed_floor == r.floor) return false;
        int layer = r.node >= 0 && r.floor < int(r.floors.size()) ? r.floors[size_t(r.floor)][size_t(r.node)].layer : -1;
        return !(r.compass_floor == r.floor && r.compass_layer >= layer + 2);
    }
    if (id == "gomma") return r.phase == Phase::Correction && r.room.kind == RoomKind::Lives && r.room.erasers < int(r.room.exercises.size());
    if (id == "piede_porco") { // un nodo chiuso a chiave, o un evento ancora da scegliere che chiede chiavi o bombe
        if (node_locked(r)) return node_lock(r, *r.current_node()).keys > 0;
        const Node* n = r.current_node();
        const EventDef* d = n && n->type == NodeType::Event && r.event_result.empty() ? event_def(r.event) : nullptr;
        if (!d || r.crowbar || r.phase != Phase::Intermezzo) return false;
        for (const auto& c : d->choices)
            if (c.keys || c.bombs) return true;
        return false;
    }
    if (id == "campanello") {
        const Node* n = r.current_node();
        bool unsold = false;
        for (const auto& o : r.shop) unsold = unsold || !o.sold;
        return r.phase == Phase::Intermezzo && n && n->type == NodeType::Shop && r.node_open && unsold;
    }
    if (id == kEscItem) return (r.phase == Phase::Intermezzo || r.phase == Phase::Break) && !r.session && !r.final_boss;
    if (r.phase != Phase::Room) return false;
    const Room& room = r.room;
    if (id == "clessidra") return room.hidden_seconds > 0 && !time_revealed(r);
    if (id == "dado") return room.clock.elapsed(now) < 180;
    if (id == "orologio") return room.hidden_seconds > 0;
    return false;
}

namespace {

// Redenzione: in stanza incassa il tempo già studiato (score dei minuti, minuti verso il token, studio nei cronometri e nel
// ritmo) e la fa ripartire come appena entrati, con lo stesso contenuto; un break riparte dalla durata intera
void redeem(Game& g, double now) {
    Run& r = g.run;
    if (r.phase == Phase::Break) {
        r.break_start = now;
        r.alarm_start = r.alarm_prompt = r.last_chance = 0;
        r.blood_mark = std::max(r.blood_mark, now);
        return;
    }
    Room& room = r.room;
    blood_settle(r, now);
    double secs = room.clock.elapsed(now);
    double minutes = room.not_studied ? 0 : secs / 60.0;
    if (room.est_minutes > 0) minutes = std::min(minutes, room.est_minutes * 2);
    r.score_unlocked += minutes;
    r.token_bank += minutes;
    int tokens = int(r.token_bank / kMinutesPerToken);
    r.token_bank -= tokens * kMinutesPerToken;
    r.tokens_earned += tokens;
    g.profile->total_study_seconds += secs;
    r.study_seconds += secs;
    g.log("room_interrupted", {{"world", r.world_dir}, {"seconds", secs}, {"redemption", true}, {"score", minutes}, {"tokens", tokens}});
    room.clock.reset();
    room.clock.start(now);
    room.halves_lost = 0;
    room.blood_seconds = 0;
    room.revealed = false;
    room.rate_weight = 0; // una stanza fatta in due pezzi non misura le velocità
    if (r.blood_end > 0) r.blood_mark = now;
}

// Golden requiem: i mezzi cuori persi nel nodo tornano e lasciano il conto del piano (il boss torna senza danni); una morte
// nel nodo si annulla, con lo score, le morti e il Sigillo di prima. Lo score guadagnato dopo l'ultima morte resta
void requiem(Game& g) {
    Run& r = g.run;
    if (r.deaths > r.mark_deaths) {
        r.score_unlocked = r.mark_unlocked + r.score_unlocked;
        r.score_locked = r.mark_locked;
        r.deaths = r.mark_deaths;
        r.sigil_used = r.mark_sigil;
        r.hearts = std::min(r.max_hearts, std::max(r.hearts, r.mark_hearts));
    } else {
        r.hearts = std::min(r.max_hearts, r.hearts + r.node_damage);
    }
    r.floor_damage = std::max(0, r.floor_damage - r.node_damage);
    if (r.in_room && r.room.boss) r.room.damage = 0;
    r.node_damage = 0;
    r.mark_hearts = r.hearts, r.mark_deaths = r.deaths, r.mark_sigil = r.sigil_used;
    r.mark_unlocked = r.score_unlocked, r.mark_locked = r.score_locked;
}

// False redemption: si torna al bivio di prima del nodo, e tutto quello che si è fatto nel nodo si cancella. Restano il
// segno di questo piano, gli item già usciti, il tempo che corre e lo studio vero (come stanza interrotta, senza premi)
void false_redeem(Game& g, double now) {
    Run& r = g.run;
    blood_settle(r, now);
    double studied = r.in_room ? r.room.clock.elapsed(now) + correction_study_elapsed(r, now) + r.room.blood_correction : 0;
    Run back = *r.node_snapshot;
    back.node_snapshot.reset();
    back.false_redemption_floor = r.floor;
    back.seen_items = r.seen_items;
    back.angel_offered = r.angel_offered;
    back.between = r.between;
    back.between_limit = r.between_limit;
    back.alarm_start = r.alarm_start, back.alarm_prompt = r.alarm_prompt, back.alarm_typed_at = r.alarm_typed_at;
    back.alarm_phase = r.alarm_phase, back.last_chance = r.last_chance, back.alarms = r.alarms;
    back.absence_seconds = r.absence_seconds;
    back.blood_end = r.blood_end, back.blood_mark = r.blood_end > 0 ? now : 0;
    back.study_seconds = r.study_seconds + studied;
    back.phase = Phase::Intermezzo;
    back.between.start(now);
    g.profile->tokens = r.snap_tokens;
    g.profile->megatokens = r.snap_megatokens;
    if (studied > 0) {
        g.profile->total_study_seconds += studied;
        g.log("room_interrupted", {{"world", r.world_dir}, {"seconds", studied}, {"false_redemption", true}});
    }
    r = back;
}
} // namespace

bool use_active(Game& g, double now, int slot, std::vector<Offer>* loot) {
    if (!can_use_active(g, now, slot)) return false;
    Run& r = g.run;
    Room& room = r.room;
    const std::string id = r.slot_item(slot);
    g.log("active_used", {{"item", id}, {"slot", slot}});
    if (id == "false_redemption") { // la run torna com'era: la carica e il segno del piano sono già a posto
        false_redeem(g, now);
        return true;
    }
    if (id == kEscItem) { // una volta sola: sparisce, e la run finisce come vinta (lo score bloccato si sblocca)
        r.slot_item(slot).clear();
        r.slot_charge(slot) = 0;
        if (r.in_room) r.room.clock.stop(now), r.in_room = false;
        complete(g, now);
        return true;
    }
    if (id == "eucarestia") {
        r.hearts = std::min(r.max_hearts, r.hearts + 1);
    } else if (id == "blood_thirst") { // mezzo cuore, come prezzo: niente Scudo, non è un danno
        blood_settle(r, now);
        r.hearts--;
        if (r.blood_end > 0) r.blood_end += kBloodSeconds;
        else r.blood_mark = now, r.blood_end = now + kBloodSeconds;
    } else if (id == "king_crimson") {
        r.max_hearts += kCrimsonHalves;
        r.hearts += kCrimsonHalves;
        r.borrowed += kCrimsonHalves;
        r.crimson_floor = r.floor;
    } else if (id == "golden_requiem") {
        requiem(g);
    } else if (id == "redenzione") {
        redeem(g, now);
    } else if (id == "d6") {
        reroll(g);
    } else if (id == "bussola") {
        int layer = r.node >= 0 ? r.floors[size_t(r.floor)][size_t(r.node)].layer : -1;
        r.compass_floor = r.floor, r.compass_layer = layer + 2;
    } else if (id == "gomma") {
        r.room.erasers++;
    } else if (id == "piede_porco") {
        if (node_locked(r)) { // apre senza chiavi
            r.node_open = true;
            fill_node(g);
        } else {
            r.crowbar = true;
        }
    } else if (id == "campanello") { // la merce non venduta si rinnova
        std::vector<Offer> fresh = shop_stock(mix64(r.seed ^ (kSaltRoll + 999 + uint64_t(r.rolls++))), r.all_items(),
                                              !r.active.empty() || !r.active2.empty(), r.has("sconto"), r.seen_items, r.has("more_options") ? 3 : 2);
        size_t k = 0;
        std::vector<Offer> shop;
        for (const auto& o : r.shop) {
            if (o.sold) shop.push_back(o);
            else if (k < fresh.size()) shop.push_back(fresh[k++]);
        }
        r.shop = shop;
        for (const Offer& o : r.shop)
            if (o.kind == Goods::Item) r.saw(o.item);
    } else if (id == "void") {
        absorb(g, loot);
    } else if (id == "clessidra") {
        room.revealed = true;
    } else if (id == "orologio") {
        room.hidden_seconds += 180;
    } else if (id == "dado") {
        // Stessa stanza, contenuto nuovo; il tempo riparte
        Rng rng(r.seed, kSaltRoom + 50000 + uint64_t(r.rooms_generated++));
        build_room(g, room, rng, now);
        room.clock.reset();
        room.clock.start(now);
        room.halves_lost = 0;
    }
    r.slot_charge(slot) = 0;
    return true;
}

bool use_megatoken(Game& g, double now) {
    Run& r = g.run;
    if ((r.phase != Phase::Room && r.phase != Phase::Intermezzo && r.phase != Phase::Correction) || available_megatokens(g) <= 0) return false;
    Phase back = r.phase;
    pause_current(r, now);
    if (r.megatokens_earned > 0) r.megatokens_earned--;
    else g.profile->megatokens--;
    start_break(r, BreakKind::Megatoken, megatoken_minutes(r) * 60, back, now);
    g.log("break_started", {{"kind", "megatoken"}, {"from_room", back == Phase::Room}});
    return true;
}

namespace {
std::string local_day(double now) {
    std::time_t t = std::time_t(now);
    char buf[16];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", std::localtime(&t));
    return buf;
}
int local_minute(double now) {
    std::time_t t = std::time_t(now);
    std::tm tm = *std::localtime(&t);
    return tm.tm_hour * 60 + tm.tm_min;
}
} // namespace

bool meal_taken(const Profile& p, Meal m, double now) {
    if (m == Meal::None || p.meals_day != local_day(now)) return false;
    return p.meals_taken & (m == Meal::Lunch ? 1 : 2);
}

MealStatus meal_status(const Game& g, double now) {
    MealWindows w = valid_meal_windows(g.meals);
    int m = local_minute(now);
    bool lunch = meal_taken(*g.profile, Meal::Lunch, now), dinner = meal_taken(*g.profile, Meal::Dinner, now);
    MealStatus s;
    if (!lunch && m >= w.lunch_from && m < w.lunch_to) s.now = Meal::Lunch;
    else if (!dinner && m >= w.dinner_from && m < w.dinner_to) s.now = Meal::Dinner;
    if (g.run.curses & kCurseFamine) s.famine = true, s.now = Meal::None; // la finestra non si sposta: un pasto può andare perso
    // Il prossimo che si apre oggi; finiti quelli di oggi, il pranzo di domani
    if (!lunch && m < w.lunch_from) s.next = Meal::Lunch, s.next_from = w.lunch_from;
    else if (!dinner && m < w.dinner_from) s.next = Meal::Dinner, s.next_from = w.dinner_from;
    else s.next = Meal::Lunch, s.next_from = w.lunch_from, s.tomorrow = true;
    return s;
}

bool use_meal(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Room && r.phase != Phase::Intermezzo && r.phase != Phase::Correction) return false;
    Meal meal = meal_status(g, now).now; // con la curse of famine niente
    if (meal == Meal::None) return false;
    Phase back = r.phase;
    pause_current(r, now);
    std::string day = local_day(now);
    if (g.profile->meals_day != day) g.profile->meals_day = day, g.profile->meals_taken = 0;
    g.profile->meals_taken |= meal == Meal::Lunch ? 1 : 2;
    start_break(r, meal == Meal::Lunch ? BreakKind::Lunch : BreakKind::Dinner, meal_minutes(r) * 60, back, now);
    g.log("break_started", {{"kind", meal == Meal::Lunch ? "lunch" : "dinner"}, {"from_room", back == Phase::Room}});
    return true;
}

void end_break(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Break) return;
    update(g, now);
    if (r.phase != Phase::Break) return;
    g.log("break_ended", {{"overrun_seconds", overrun_elapsed(r, now)}});
    r.alarm_start = r.last_chance = 0;
    resume(r, r.break_return, now);
}

bool emergency(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Room && r.phase != Phase::Intermezzo && r.phase != Phase::Correction) return false;
    if (r.emergency_streak >= kEmergencyStreakLimit) return false; // finite: il tasto è spento
    r.emergency_streak++;
    g.log("emergency", {{"streak", r.emergency_streak}});
    r.emergency_return = r.phase;
    pause_current(r, now);
    r.emergency_start = now;
    r.last_chance = 0;
    r.phase = Phase::Emergency;
    return true;
}

bool absence(Game& g, double since, double now, std::vector<Event>* events) {
    Run& r = g.run;
    if (r.phase != Phase::Room && r.phase != Phase::Intermezzo && r.phase != Phase::Correction && r.phase != Phase::Break &&
        r.phase != Phase::Emergency)
        return false;
    if (now - since <= kAbsenceGrace) return false;
    double away = now - since;
    // I tempi tornano a com'erano a `since`
    auto freeze = [&](PausableTimer& t) {
        if (t.since < 0) return;
        t.stop(std::max(since, t.since));
        t.start(now);
    };
    if (r.phase == Phase::Room) freeze(r.room.clock);
    else if (r.phase == Phase::Intermezzo) freeze(r.between);
    else if (r.phase == Phase::Correction && r.room.correction_paused <= 0) r.room.correction_start += away;
    else if (r.phase == Phase::Emergency) r.emergency_start += away;
    else if (r.phase == Phase::Break) r.break_start += away;
    if (r.session) return false; // fuori dalle run non si rischia niente: i tempi erano fermi
    if (r.alarm_start > 0) r.alarm_start += away, r.alarm_prompt += away, r.alarm_typed_at += away;
    if (r.last_chance > 0) r.last_chance += away;
    r.absence_seconds += away;
    g.log("absence", {{"since", since}, {"seconds", away}, {"total", r.absence_seconds}});
    if (r.absence_seconds >= kAbsenceMax) lose(g, "Più di 5 minuti fuori dall'app", now, events);
    return true;
}

void resume_from_emergency(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Emergency) return;
    update(g, now);
    if (r.phase != Phase::Emergency) return;
    r.alarm_start = r.last_chance = 0;
    resume(r, r.emergency_return, now);
}

void alarm_dismiss(Game& g, double now) {
    Run& r = g.run;
    if (r.alarm_start <= 0) return;
    g.log("alarm_dismissed", {{"seconds", now - r.alarm_start}, {"phase", int(r.alarm_phase)}});
    stop_alarm(r, now);
}

int alarm_press(Game& g, int key, double now, std::vector<Event>* events) {
    Run& r = g.run;
    if (!alarm_prompt_shown(r, now)) return 2;
    if (key >= 'a' && key <= 'z') key += 'A' - 'a';
    if (!((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))) return 2;
    if (key == r.alarm_key) {
        alarm_dismiss(g, now);
        return 1;
    }
    if (++r.alarm_misses < kAlarmMisses) return 0;
    lose(g, "Tre tasti sbagliati a «Sei ancora qui?»", now, events);
    return -1;
}

void alarm_muted(Game& g, double now, std::vector<Event>* events) {
    if (g.run.alarm_start > 0) lose(g, "Hai tolto il volume all'allarme", now, events);
}

double last_chance_left(const Run& r, double now) {
    if (r.alarm_start > 0) return -1;
    if (r.phase == Phase::Intermezzo && r.between_limit > 0) return std::max(0.0, r.between_limit - r.between.elapsed(now));
    if ((r.phase == Phase::Break || r.phase == Phase::Emergency) && r.last_chance > 0) return std::max(0.0, r.last_chance - now);
    return -1;
}

void abandon(Game& g, double now) {
    Phase p = g.run.phase;
    if (p == Phase::Completed || p == Phase::Lost || p == Phase::Checkpoint) return;
    lose(g, g.run.quick ? "Piano abbandonato" : "Run abbandonata", now, nullptr, false);
}

bool can_leave_unstarted(const Run& r) {
    return r.phase == Phase::Intermezzo && r.floor == 0 && r.node < 0 && r.rooms_generated == 0 && r.rooms_cleared == 0 && r.lap == 0 &&
           !r.final_boss;
}

bool leave_unstarted(Game& g) {
    if (!can_leave_unstarted(g.run)) return false;
    g.log("run_left_unstarted", {{"seed", g.run.seed}, {"quick", g.run.quick}});
    g.run.phase = Phase::Completed;
    g.run.end_reason = "Uscito prima della prima stanza";
    return true;
}

double room_elapsed(const Run& r, double now) { return r.room.clock.elapsed(now); }
double between_elapsed(const Run& r, double now) { return r.between.elapsed(now); }
double break_remaining(const Run& r, double now) { return std::max(0.0, r.break_start + r.break_seconds - now); }
double overrun_elapsed(const Run& r, double now) { return std::max(0.0, now - (r.break_start + r.break_seconds)); }
double absence_left(const Run& r) { return std::max(0.0, kAbsenceMax - r.absence_seconds); }
bool time_revealed(const Run& r) {
    return r.room.halves_lost > 0 || r.room.revealed || (r.has("occhio_diavolo") && r.room.hidden_seconds > 0);
}

} // namespace st
