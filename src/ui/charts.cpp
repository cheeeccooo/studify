// I grafici dell'app (rates, riepilogo): punti nel tempo con le linee di riferimento, e barre anche a pezzi impilati.
// Pochi segni: una griglia leggera con i valori a sinistra, le etichette sotto, il dettaglio passando con il mouse.
#include <algorithm>
#include <cmath>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

// Un passo "tondo" (1, 2, 5 per una potenza di dieci) che divide top in circa `lines` parti
double nice_step(double top, int lines) {
    double raw = top / std::max(1, lines), mag = std::pow(10.0, std::floor(std::log10(std::max(raw, 1e-9))));
    double f = raw / mag;
    return (f <= 1 ? 1 : f <= 2 ? 2 : f <= 5 ? 5 : 10) * mag;
}

// La griglia orizzontale con i valori; ritorna l'area dei dati
Rectangle grid(Rectangle r, double top, const std::function<std::string(double)>& fmt, float label_w, float bottom) {
    Rectangle plot{r.x + label_w, r.y + 8, r.width - label_w - 8, r.height - 8 - bottom};
    double step = nice_step(top, 4);
    for (double v = 0; v <= top + 1e-9; v += step) {
        float y = plot.y + plot.height - float(v / top) * plot.height;
        DrawLineEx({plot.x, y}, {plot.x + plot.width, y}, 1, v == 0 ? col::line : Fade(col::line, 0.45f));
        ui::text_right(fmt(v), plot.x - 8, y - 7, 13, col::dim);
    }
    return plot;
}

} // namespace

void draw_points_chart(Rectangle r, const std::vector<ChartPoint>& pts, const std::vector<ChartRef>& refs, Color color,
                       const std::function<std::string(double)>& fmt) {
    if (pts.empty()) {
        ui::text_center("Ancora niente da disegnare", r.x + r.width / 2, r.y + r.height / 2 - 8, 15, col::dim);
        return;
    }
    double top = 0;
    for (const auto& p : pts) top = std::max(top, p.y);
    for (const auto& f : refs) top = std::max(top, f.value);
    top = std::max(top * 1.15, 1e-6);
    top = std::ceil(top / nice_step(top, 4)) * nice_step(top, 4);
    Rectangle plot = grid(r, top, fmt, 46, 22);
    auto py = [&](double v) { return plot.y + plot.height - float(std::clamp(v / top, 0.0, 1.0)) * plot.height; };
    auto px = [&](size_t i) { return pts.size() == 1 ? plot.x + plot.width / 2 : plot.x + 8 + (plot.width - 16) * float(i) / float(pts.size() - 1); };
    // I riferimenti: una linea tratteggiata con la sua etichetta. Il primo la porta a sinistra sotto la linea, gli altri a
    // destra sopra: due valori vicini non si scrivono uno sull'altro
    for (size_t i = 0; i < refs.size(); ++i) {
        const ChartRef& f = refs[i];
        float y = py(f.value);
        for (float x = plot.x; x < plot.x + plot.width; x += 10) DrawLineEx({x, y}, {std::min(x + 5, plot.x + plot.width), y}, 1.5f, f.color);
        if (i == 0) ui::text(f.label, plot.x + 4, y + 3, 13, f.color, true);
        else ui::text_right(f.label, plot.x + plot.width - 2, y - 17, 13, f.color, true);
    }
    for (size_t i = 1; i < pts.size(); ++i) DrawLineEx({px(i - 1), py(pts[i - 1].y)}, {px(i), py(pts[i].y)}, 2, Fade(color, 0.45f));
    Vector2 m = GetMousePosition();
    int hover = -1;
    float best = 14;
    for (size_t i = 0; i < pts.size(); ++i) {
        Vector2 p{px(i), py(pts[i].y)};
        DrawCircleV(p, 5, col::panel);
        DrawCircleV(p, 4, pts[i].faint ? Fade(color, 0.3f) : color);
        float d = std::hypot(m.x - p.x, m.y - p.y);
        if (ui::input_enabled() && ui::mouse_in_clip() && d < best) best = d, hover = int(i);
    }
    ui::text(pts.front().label, plot.x, plot.y + plot.height + 6, 13, col::dim);
    if (pts.size() > 1) ui::text_right(pts.back().label, plot.x + plot.width, plot.y + plot.height + 6, 13, col::dim);
    if (hover >= 0) {
        Vector2 p{px(size_t(hover)), py(pts[size_t(hover)].y)};
        DrawCircleLinesV(p, 7, col::text);
        ui::tooltip(pts[size_t(hover)].tip, std::min(p.x + 12, r.x + r.width - 260), p.y - 30);
    }
}

void draw_bars_chart(Rectangle r, const std::vector<ChartBar>& bars, const std::function<std::string(double)>& fmt) {
    double top = 0;
    for (const auto& b : bars) {
        double sum = 0;
        for (const auto& part : b.parts) sum += part.value;
        top = std::max(top, sum);
    }
    if (bars.empty() || top <= 0) {
        ui::text_center("Ancora niente da disegnare", r.x + r.width / 2, r.y + r.height / 2 - 8, 15, col::dim);
        return;
    }
    top = std::ceil(top * 1.08 / nice_step(top, 4)) * nice_step(top, 4);
    Rectangle plot = grid(r, top, fmt, 52, 24);
    float slot = plot.width / float(bars.size()), bw = std::clamp(slot * 0.62f, 3.f, 56.f);
    // Le etichette sotto: tutte se ci stanno, se no una ogni tante
    float widest = 0;
    for (const auto& b : bars) widest = std::max(widest, ui::measure(b.label, 13).x);
    int every = std::max(1, int(std::ceil((widest + 10) / slot)));
    Vector2 m = GetMousePosition();
    int hover = -1;
    for (size_t i = 0; i < bars.size(); ++i) {
        float cx = plot.x + slot * (float(i) + 0.5f), y = plot.y + plot.height;
        for (const auto& part : bars[i].parts) {
            float h = float(part.value / top) * plot.height;
            if (h <= 0) continue;
            DrawRectangleRec({cx - bw / 2, y - h, bw, std::max(1.f, h - 1)}, part.color); // un filo di sfondo tra un pezzo e l'altro
            y -= h;
        }
        if (int(i) % every == 0 || i + 1 == bars.size()) ui::text_center(bars[i].label, cx, plot.y + plot.height + 7, 13, col::dim);
        if (ui::input_enabled() && ui::mouse_in_clip() && m.x >= cx - slot / 2 && m.x < cx + slot / 2 && m.y >= plot.y && m.y <= plot.y + plot.height + 22) hover = int(i);
    }
    if (hover >= 0 && !bars[size_t(hover)].tip.empty()) {
        float cx = plot.x + slot * (float(hover) + 0.5f);
        DrawRectangleRec({cx - slot / 2, plot.y, slot, plot.height}, Fade(col::text, 0.06f));
        ui::tooltip(bars[size_t(hover)].tip, std::min(cx + 10, r.x + r.width - 280), std::max(plot.y, m.y - 30));
    }
}

// La legenda di un grafico a pezzi: quadratino e nome, in fila. Ritorna l'altezza
float draw_chart_legend(float x, float y, float w, const std::vector<std::pair<std::string, Color>>& items) {
    float cx = x, cy = y;
    for (const auto& [name, color] : items) {
        float tw = ui::measure(name, 14).x + 30;
        if (cx + tw > x + w && cx > x) cx = x, cy += 22;
        DrawRectangleRounded({cx, cy + 3, 12, 12}, 0.3f, 4, color);
        ui::text(name, cx + 18, cy, 14, col::dim);
        cx += tw;
    }
    return cy - y + 22;
}

} // namespace sapp
