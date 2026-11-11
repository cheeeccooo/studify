// L'allarme di un timer scaduto (DESIGN.md §4.5): il suono in loop, il controllo del volume, e dopo un minuto i serpenti
// che coprono lo schermo, con «cliccami» da prendere, la frase da scrivere e «sei ancora qui?» nascosta nel disegno.
// Le regole (quando suona, quando la run è persa) sono nel core: qui c'è ciò che si vede e si sente.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>
#include <vector>

#include "core/rng.hpp"
#include "ui/app_state.hpp"
#include "ui/volume.hpp"

#include <rlgl.h> // dopo raylib.h

namespace sapp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr int kSnakesAtStart = 12, kSnakesMax = 44;
constexpr float kSnakeEvery = 0.25f;                  // un serpente in più ogni tanto, finché sono tutti
constexpr float kPatternFrom = 3, kPatternFull = 10;  // secondi dai primi serpenti: il disegno sotto copre tutto
constexpr float kTrailStep = 7;                       // distanza tra due punti del corpo
constexpr double kTypingIdle = 5;                     // la frase senza un tasto per tanto: sparisce e torna «cliccami»
// «sei ancora qui?» compare piano, resta nitida, scompare piano e ricompare subito in un altro punto: tre volte in 30 secondi
constexpr double kPromptCycle = 10, kPromptFade = 3;

struct Snake {
    Vector2 pos{};      // dove sarebbe senza ondeggiare
    float angle = 0, target = 0; // direzione: una diagonale, a cui gira piano
    float speed = 0, width = 0, length = 0;
    float sway = 0, sway_rate = 0, phase = 0; // l'ondeggiare di lato
    float hue = 0;
    float turn_in = 0;  // secondi alla prossima diagonale a caso
    bool inside = false; // è entrato nello schermo: da qui rimbalza sui bordi
    std::vector<Vector2> trail; // il corpo, dalla coda alla testa
};

struct State {
    bool on = false;       // i serpenti sono sullo schermo
    Texture2D frozen{};    // la schermata com'era, ferma sotto i serpenti
    bool frozen_ready = false;
    std::vector<Snake> snakes;
    std::mt19937 rng{std::random_device{}()};
    float spawn_in = 0;
    Shader shader{};
    bool shader_loaded = false, shader_ok = false;
    int u_time = -1, u_res = -1, u_alpha = -1;
    double wrong_until = 0; // la frase sbagliata: lampeggia fino a qui
    double shake_until = 0; // «sei ancora qui?»: tasto sbagliato, la scritta vibra
    double mute_left = -1;  // volume tolto: i secondi che restano per rimetterlo (<0: si sente)
    bool loud = false;      // il volume dell'app è al massimo per l'allarme
};

State& st() {
    static State s;
    return s;
}

float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(st().rng); }

// Onde diagonali che si intrecciano, una spirale e squame a scacchi nei colori opposti: tutto satura e si muove
const char* kPattern = R"(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
out vec4 finalColor;
uniform float time;
uniform vec2 res;
uniform float alpha;
vec3 hsv(float h, float s, float v) {
    vec3 k = clamp(abs(mod(h * 6.0 + vec3(0.0, 4.0, 2.0), 6.0) - 3.0) - 1.0, 0.0, 1.0);
    return v * mix(vec3(1.0), k, s);
}
void main() {
    vec2 p = (gl_FragCoord.xy - 0.5 * res) / res.y;
    float a = sin((p.x + p.y) * 17.0 + time * 5.0 + 3.0 * sin(p.y * 7.0 - time * 2.0));
    float b = sin((p.x - p.y) * 17.0 - time * 4.0 + 3.0 * sin(p.x * 7.0 + time * 1.7));
    float spiral = sin(atan(p.y, p.x) * 6.0 + length(p) * 30.0 - time * 8.0);
    float h = fract(0.5 + 0.25 * (a + b) + 0.15 * spiral + time * 0.6);
    vec3 c = hsv(h, 1.0, 1.0);
    c = mix(c, vec3(1.0) - c, 0.85 * step(0.0, a * b));
    finalColor = vec4(c, alpha);
}
)";

void load_shader() {
    State& s = st();
    if (s.shader_loaded) return;
    s.shader_loaded = true;
    s.shader = LoadShaderFromMemory(nullptr, kPattern);
    s.shader_ok = s.shader.id != 0 && s.shader.id != rlGetShaderIdDefault();
    if (!s.shader_ok) return;
    s.u_time = GetShaderLocation(s.shader, "time");
    s.u_res = GetShaderLocation(s.shader, "res");
    s.u_alpha = GetShaderLocation(s.shader, "alpha");
}

// Una delle quattro diagonali, un po' storta
float diagonal(int quadrant) { return kPi / 4 + float(quadrant) * kPi / 2 + rnd(-0.22f, 0.22f); }

Snake spawn(float W, float H, bool carrier) {
    Snake k;
    int edge = int(rnd(0, 4)) % 4; // 0 sopra, 1 destra, 2 sotto, 3 sinistra
    float m = 90;
    k.pos = edge == 0 ? Vector2{rnd(0, W), -m} : edge == 1 ? Vector2{W + m, rnd(0, H)} : edge == 2 ? Vector2{rnd(0, W), H + m} : Vector2{-m, rnd(0, H)};
    // Verso dentro: dall'alto si scende (seno positivo), da destra si va a sinistra, e così via
    bool down = edge == 0 || (edge != 2 && rnd(0, 1) < 0.5f), right = edge == 3 || (edge != 1 && rnd(0, 1) < 0.5f);
    k.angle = k.target = diagonal(down ? (right ? 0 : 1) : (right ? 3 : 2));
    k.speed = carrier ? 190 : rnd(170, 360);
    k.width = carrier ? 58 : rnd(40, 92);
    k.length = carrier ? 620 : rnd(480, 1300);
    k.sway = rnd(26, 90);
    k.sway_rate = rnd(2.2f, 5.5f);
    k.phase = rnd(0, 2 * kPi);
    k.hue = rnd(0, 360);
    k.turn_in = rnd(2, 5);
    return k;
}

void move(Snake& k, float dt, float W, float H) {
    // Gira verso la diagonale scelta
    float diff = std::remainder(k.target - k.angle, 2 * kPi);
    k.angle += std::clamp(diff, -3.5f * dt, 3.5f * dt);
    Vector2 dir{std::cos(k.angle), std::sin(k.angle)};
    k.pos.x += dir.x * k.speed * dt;
    k.pos.y += dir.y * k.speed * dt;
    k.phase += k.sway_rate * dt;
    if (!k.inside && k.pos.x > 0 && k.pos.x < W && k.pos.y > 0 && k.pos.y < H) k.inside = true;
    Vector2 want{std::cos(k.target), std::sin(k.target)};
    if (k.inside) { // rimbalza: la diagonale si ribalta
        if (k.pos.x < 0) want.x = std::fabs(want.x);
        if (k.pos.x > W) want.x = -std::fabs(want.x);
        if (k.pos.y < 0) want.y = std::fabs(want.y);
        if (k.pos.y > H) want.y = -std::fabs(want.y);
        if ((k.turn_in -= dt) <= 0) { // ogni tanto un'altra diagonale, a caso
            k.turn_in = rnd(1.5f, 5);
            if (rnd(0, 1) < 0.5f) want.x = -want.x;
            else want.y = -want.y;
        }
    }
    k.target = std::atan2(want.y, want.x);
    Vector2 head{k.pos.x - dir.y * k.sway * std::sin(k.phase), k.pos.y + dir.x * k.sway * std::sin(k.phase)};
    if (k.trail.empty() || std::hypot(head.x - k.trail.back().x, head.y - k.trail.back().y) >= kTrailStep) k.trail.push_back(head);
    size_t keep = size_t(k.length / kTrailStep);
    if (k.trail.size() > keep) k.trail.erase(k.trail.begin(), k.trail.begin() + long(k.trail.size() - keep));
}

void draw_snake(const Snake& k, float t) {
    size_t n = k.trail.size();
    if (n < 2) return;
    auto radius = [&](size_t i) { return k.width / 2 * (0.3f + 0.7f * std::min(1.f, float(i) / 18)); }; // la coda si assottiglia
    for (size_t i = 0; i < n; ++i) DrawCircleV(k.trail[i], radius(i) + 4, BLACK);
    for (size_t i = 0; i < n; ++i) {
        // Anelli di colore che scorrono lungo il corpo, con una banda bianca e una nera ogni tanto
        size_t band = (i + size_t(t * 14)) % 9;
        Color c = band == 0 ? WHITE : band == 1 ? BLACK : ColorFromHSV(std::fmod(k.hue + float(i) * 9 + t * 260, 360.f), 1, 1);
        DrawCircleV(k.trail[i], radius(i), c);
    }
    // La testa: occhi sbarrati e la lingua che guizza
    Vector2 h = k.trail[n - 1], b = k.trail[n - 2];
    float a = std::atan2(h.y - b.y, h.x - b.x);
    Vector2 f{std::cos(a), std::sin(a)}, s{-f.y, f.x};
    float r = k.width / 2;
    DrawCircleV(h, r + 6, BLACK);
    DrawCircleV(h, r + 2, ColorFromHSV(std::fmod(k.hue + t * 400, 360.f), 1, 1));
    if (std::fmod(t * 3 + k.hue, 1.f) < 0.5f) {
        Vector2 tip{h.x + f.x * (r + 26), h.y + f.y * (r + 26)};
        DrawLineEx({h.x + f.x * r, h.y + f.y * r}, tip, 5, RED);
        DrawLineEx(tip, {tip.x + f.x * 12 + s.x * 9, tip.y + f.y * 12 + s.y * 9}, 4, RED);
        DrawLineEx(tip, {tip.x + f.x * 12 - s.x * 9, tip.y + f.y * 12 - s.y * 9}, 4, RED);
    }
    for (float side : {-1.f, 1.f}) {
        Vector2 e{h.x + f.x * r * 0.25f + s.x * side * r * 0.5f, h.y + f.y * r * 0.25f + s.y * side * r * 0.5f};
        DrawCircleV(e, r * 0.34f, WHITE);
        DrawCircleV({e.x + f.x * r * 0.1f, e.y + f.y * r * 0.1f}, r * 0.16f, BLACK);
    }
}

// Testo con il bordo nero, leggibile sopra qualsiasi colore
void outlined(const std::string& s, float cx, float y, float size, Color c, float alpha = 1) {
    for (float dx : {-2.f, 0.f, 2.f})
        for (float dy : {-2.f, 0.f, 2.f})
            if (dx != 0 || dy != 0) ui::text_center(s, cx + dx, y + dy, size, Fade(BLACK, alpha), true);
    ui::text_center(s, cx, y, size, Fade(c, alpha), true);
}

void stop_cover() {
    State& s = st();
    s.on = false;
    s.snakes.clear();
    if (s.frozen_ready) UnloadTexture(s.frozen);
    s.frozen_ready = false;
}

// Il disegno che copre tutto: lo shader, o senza di lui fasce di colore che scorrono in diagonale
void draw_pattern(float W, float H, float t, float alpha) {
    State& s = st();
    load_shader();
    if (s.shader_ok) {
        float res[2] = {float(GetRenderWidth()), float(GetRenderHeight())};
        SetShaderValue(s.shader, s.u_time, &t, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s.shader, s.u_res, res, SHADER_UNIFORM_VEC2);
        SetShaderValue(s.shader, s.u_alpha, &alpha, SHADER_UNIFORM_FLOAT);
        BeginShaderMode(s.shader);
        DrawRectangle(0, 0, int(W), int(H), WHITE);
        EndShaderMode();
        return;
    }
    float band = 46, shift = std::fmod(t * 220, band * 2);
    for (float x = -H - band * 2 + shift; x < W; x += band) {
        Color c = Fade(ColorFromHSV(std::fmod(x * 1.3f + t * 300, 360.f) + (x < 0 ? 360.f : 0.f), 1, 1), alpha);
        Vector2 a{x, 0}, b{x + band, 0}, c2{x + band + H, H}, d{x + H, H};
        ui::triangle(a, b, c2, c);
        ui::triangle(a, c2, d, c);
    }
}

// La frase: le lettere scritte si accendono; un errore e lampeggiano tutte di rosso, poi si ricomincia
void draw_typing(float W, float H, float t) {
    State& s = st();
    const std::string phrase = kAlarmPhrase;
    const float size = 58;
    float pw = ui::measure(phrase, size, true).x;
    Rectangle box{W / 2 - pw / 2 - 60, H / 2 - 130, pw + 120, 260};
    DrawRectangleRounded({box.x - 6, box.y - 6, box.width + 12, box.height + 12}, 0.12f, 8, ColorFromHSV(std::fmod(t * 300, 360.f), 1, 1));
    DrawRectangleRounded(box, 0.12f, 8, Fade(BLACK, 0.93f));
    ui::text_center("scrivi:", W / 2, box.y + 34, 28, WHITE);
    bool wrong = GetTime() < s.wrong_until;
    float x = W / 2 - pw / 2, y = box.y + 92;
    for (size_t i = 0; i < phrase.size(); ++i) {
        // La posizione dalla larghezza di ciò che precede, così la spaziatura è quella della frase intera
        float cx = x + ui::measure(phrase.substr(0, i), size, true).x;
        Color c = wrong ? (std::fmod(GetTime() * 10, 1.0) < 0.5 ? ui::col::red : Color{90, 20, 20, 255})
                : int(i) < app->game.run.alarm_typed ? ColorFromHSV(std::fmod(float(i) * 14 + t * 200, 360.f), 0.55f, 1)
                              : Color{84, 84, 84, 255};
        ui::text(phrase.substr(i, 1), cx, y, size, c, true);
    }
    ui::text_center("maiuscole e minuscole contano", W / 2, box.y + 196, 18, Color{170, 170, 170, 255});
}

// Dove sta «sei ancora qui?» in questo giro: un punto a caso, lo stesso per tutto il giro
Vector2 prompt_spot(const Run& r, int cycle, float W, float H, float tw) {
    st::Rng rng(r.seed, 31000 + uint64_t(r.alarms) * 97 + uint64_t(cycle));
    return {float(rng.range(tw / 2 + 30, W - tw / 2 - 30)), float(rng.range(40, H - 70))};
}

} // namespace

bool alarm_covers() { return st().on && st().frozen_ready; }

// A fine frame, la prima volta che i serpenti ci sono: la schermata com'è adesso resta ferma sotto di loro
void alarm_grab() {
    State& s = st();
    if (!s.on || s.frozen_ready) return;
    rlDrawRenderBatchActive(); // ciò che è stato disegnato finora va sullo schermo prima di leggerlo
    Image img = LoadImageFromScreen();
    if (!img.data) return;
    s.frozen = LoadTextureFromImage(img);
    UnloadImage(img);
    s.frozen_ready = s.frozen.id != 0;
}

void alarm_tick(double now) {
    State& s = st();
    Run& r = app->game.run;
    bool ringing = app->has_run && run_active() && alarm_ringing(r) && !app->away; // fuori dall'app è fermo anche lui
    // Il suono, in loop e al massimo qualunque sia il volume scelto nei Settings
    if (ringing != s.loud) {
        s.loud = ringing;
        // (gli screenshot automatici con STUDIFY_SHOT restano muti)
        SetMasterVolume(!ringing ? app->settings.volume : std::getenv("STUDIFY_SHOT") ? 0.f : 1.f);
        sysvol::watch(ringing);
        if (!ringing) StopSound(app->snd.alarm), s.mute_left = -1;
    }
    if (ringing && !IsSoundPlaying(app->snd.alarm)) PlaySound(app->snd.alarm);
    // Volume tolto: cinque secondi per rimetterlo
    if (ringing && sysvol::muted() == 1) {
        // Conta solo il tempo passato davanti all'app: un frame lungo (lo stop, una finestra ferma) vale poco
        if (s.mute_left < 0) s.mute_left = kAlarmMuteSeconds;
        else s.mute_left = std::max(0.0, s.mute_left - std::min(GetFrameTime(), 0.25f));
        if (s.mute_left <= 0) {
            std::vector<Event> events;
            alarm_muted(app->game, now, &events);
            handle_events(events);
            ringing = false;
        }
    } else {
        s.mute_left = -1;
    }
    bool cover = ringing && alarm_snakes(r, now);
    if (cover && !s.on) {
        s.on = true;
        s.spawn_in = 0;
        s.snakes.clear();
    }
    if (!cover && s.on) {
        stop_cover();
        if (!run_active()) app->screen = Screen::Run; // persa sotto i serpenti: si vede com'è finita
    }
}

void draw_alarm_cover(double now, float dt) {
    State& s = st();
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    float t = float(GetTime());
    float since = float(now - (r.alarm_start + kAlarmSnakes));
    dt = std::min(dt, 0.1f); // dopo uno stop il primo frame è lunghissimo: i tempi veri li ha già fermati l'extra app

    DrawTexturePro(s.frozen, {0, 0, float(s.frozen.width), float(s.frozen.height)}, {0, 0, W, H}, {0, 0}, 0, WHITE);
    float cover = std::clamp((since - kPatternFrom) / (kPatternFull - kPatternFrom), 0.f, 1.f);
    if (cover > 0) draw_pattern(W, H, t, cover);

    // I serpenti: i primi subito, gli altri uno alla volta. Il primo trascina «cliccami»
    if (s.snakes.empty())
        for (int i = 0; i < kSnakesAtStart; ++i) s.snakes.push_back(spawn(W, H, i == 0));
    if ((s.spawn_in -= dt) <= 0 && int(s.snakes.size()) < kSnakesMax) s.snakes.push_back(spawn(W, H, false)), s.spawn_in = kSnakeEvery;
    for (auto& k : s.snakes) move(k, dt, W, H);
    for (size_t i = s.snakes.size(); i-- > 0;) draw_snake(s.snakes[i], t);

    std::vector<int> typed;
    for (int ch = GetCharPressed(); ch > 0; ch = GetCharPressed()) typed.push_back(ch);

    if (r.alarm_typed >= 0) {
        r.alarm_prompt += dt; // mentre si scrive «sei ancora qui?» aspetta
        const std::string phrase = kAlarmPhrase;
        for (int ch : typed) {
            r.alarm_typed_at = now;
            if (GetTime() < s.wrong_until) continue;
            if (ch == phrase[size_t(r.alarm_typed)]) {
                if (++r.alarm_typed == int(phrase.size())) {
                    alarm_dismiss(app->game, now);
                    PlaySound(app->snd.coin);
                    save_all();
                    return; // al prossimo frame si torna dov'era
                }
            } else {
                r.alarm_typed = 0;
                s.wrong_until = GetTime() + 0.7;
                PlaySound(app->snd.hurt);
            }
        }
        if (now - r.alarm_typed_at > kTypingIdle) r.alarm_typed = -1;
        else draw_typing(W, H, t);
    } else {
        // «cliccami», dietro la testa del serpente che la trascina
        const Snake& k = s.snakes[0];
        if (k.trail.size() > 12) {
            Vector2 p = k.trail[k.trail.size() - 12];
            p.x = std::clamp(p.x, 90.f, W - 90);
            p.y = std::clamp(p.y, 30.f, H - 60);
            const float size = 34;
            Vector2 m = ui::measure("cliccami", size, true);
            outlined("cliccami", p.x, p.y, size, ColorFromHSV(std::fmod(t * 500, 360.f), 0.35f, 1));
            Rectangle hit{p.x - m.x / 2 - 16, p.y - 12, m.x + 32, m.y + 24};
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), hit)) {
                r.alarm_typed = 0;
                r.alarm_typed_at = now;
                s.wrong_until = 0;
                PlaySound(app->snd.click);
            }
        }
        // «sei ancora qui?»: piccola e bianca, compare e scompare piano in punti a caso
        if (alarm_prompt_shown(r, now)) {
            for (int ch : typed) {
                std::vector<Event> events;
                int res = alarm_press(app->game, ch, now, &events);
                if (res == 0) s.shake_until = GetTime() + 0.5, PlaySound(app->snd.hurt);
                if (res == 1) PlaySound(app->snd.coin);
                if (res == 1 || res == -1) {
                    handle_events(events);
                    save_all();
                    return;
                }
            }
            double shown = now - r.alarm_prompt;
            int cycle = int(shown / kPromptCycle);
            double u = std::fmod(shown, kPromptCycle);
            float alpha = float(std::clamp(std::min(u, kPromptCycle - u) / kPromptFade, 0.0, 1.0));
            std::string text = std::string("sei ancora qui? premi il tasto ") + char(r.alarm_key);
            const float size = 18;
            Vector2 p = prompt_spot(r, cycle, W, H, ui::measure(text, size, true).x);
            if (GetTime() < s.shake_until) p.x += 7 * std::sin(float(GetTime()) * 70), alpha = 1;
            ui::text_center(text, p.x, p.y, size, Fade(WHITE, alpha), true);
        }
    }
}

// Sopra ogni schermata: il conto alla rovescia del volume tolto, l'allarme che suona prima dei serpenti, l'ultimo minuto
void draw_alarm_banner(double now) {
    if (!app->has_run || !run_active()) return;
    State& s = st();
    const Run& r = app->game.run;
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    auto pill = [&](const std::string& text, Color c) {
        float w = ui::measure(text, 22, true).x + 48;
        DrawRectangleRounded({W / 2 - w / 2, 8, w, 44}, 0.5f, 8, c);
        ui::text_center(text, W / 2, 19, 22, WHITE, true);
    };
    const char* go = r.phase == Phase::Intermezzo ? "entrare in una stanza" : r.phase == Phase::Break ? "tornare allo studio" : "riprendere";
    if (alarm_ringing(r) && !alarm_covers()) {
        bool blink = std::fmod(GetTime(), 0.6) < 0.3;
        pill("TEMPO SCADUTO  ·  " + ui::fmt_left(r.alarm_start + kAlarmSnakes - now) + " per " + go + ", poi i serpenti",
             blink ? ui::col::red : ui::col::dark_red);
    } else if (double left = last_chance_left(r, now); left >= 0) {
        pill("ULTIMO MINUTO  ·  " + ui::fmt_left(left) + " per " + go + (app->screen == Screen::Run ? "" : " (torna alla run)") +
                 ", o la run è persa",
             ui::col::red);
    }
    if (s.mute_left >= 0) {
        double left = s.mute_left;
        DrawRectangle(0, int(H / 2 - 150), int(W), 300, Fade(BLACK, 0.9f));
        outlined("RIMETTI IL VOLUME", W / 2, H / 2 - 120, 54, ui::col::red);
        outlined(std::to_string(std::max(0, int(std::ceil(left)))), W / 2, H / 2 - 50, 150, WHITE);
        outlined("o la run è persa", W / 2, H / 2 + 100, 24, WHITE);
    }
}

// Per le prove (STUDIFY_ALARM_TYPED): la frase aperta, con le prime lettere già scritte
void alarm_demo_typing(int letters, double now) {
    app->game.run.alarm_typed = std::clamp(letters, 0, int(sizeof kAlarmPhrase) - 2);
    app->game.run.alarm_typed_at = now;
}

void alarm_shutdown() {
    State& s = st();
    sysvol::watch(false);
    stop_cover();
    if (s.shader_ok) UnloadShader(s.shader);
    s.shader_ok = false;
}

} // namespace sapp
