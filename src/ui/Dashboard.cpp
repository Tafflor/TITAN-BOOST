#include "titan/core/Language.h"
#include "titan/core/Async.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/ui/Page.h"

namespace titan::ui {
namespace {
class Dashboard : public Page {
public:
    explicit Dashboard(Application& a) : Page(a, "Dashboard", tx("Live-Werte deines PCs")) {
        auto* hero = new Card;
        hero->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        auto* h = new QHBoxLayout;
        h->setSpacing(28);
        auto* b = new BoostButton;
        h->addWidget(b);
        auto* t = new QVBoxLayout;
        t->addStretch();
        t->addWidget(label(tx("PC-Boost"), "big"));
        t->addWidget(label(tx("Prüft Hintergrundprozesse, Autostart, temporäre Dateien und Energieprofil. Geändert wird nur, was du im Bericht auswählst, und alles lässt sich zurücksetzen."), "muted", true));
        t->addSpacing(8);
        m_state = label("", nullptr, true);
        t->addWidget(m_state);
        t->addStretch();
        h->addLayout(t, 1);
        hero->body->addLayout(h);
        content->addWidget(hero);
        connect(b, &QAbstractButton::clicked, this, [this] { emit navigate("boost!"); });

        auto* grid = new CardGrid(300, 3);
        const auto unit = [&](const QString& title, Gauge*& g, const QColor& c, QLabel*& name, QLabel*& detail) {
            auto* card = new Card(title);
            auto* row = new QHBoxLayout;
            row->setSpacing(18);
            row->addWidget(g = new Gauge(tx("Auslastung"), c));
            auto* v = new QVBoxLayout;
            v->addStretch();
            v->addWidget(name = label(tx("Wird gelesen …"), nullptr, true));
            v->addWidget(detail = label("", "muted", true));
            v->addStretch();
            row->addLayout(v, 1);
            card->body->addLayout(row);
            grid->add(card);
        };
        unit(tx("Prozessor"), m_cpu, color::cpu, m_cpuName, m_cpuText);
        unit(tx("Grafikkarte"), m_gpu, color::gpu, m_gpuName, m_gpuText);
        unit(tx("Arbeitsspeicher"), m_ram, color::ram, m_ramName, m_ramText);
        content->addWidget(grid);

        auto* charts = new CardGrid(300, 3);
        for (auto [chart, title, c] : {std::tuple{&m_cpuChart, tx("CPU-Verlauf"), color::cpu}, std::tuple{&m_gpuChart, tx("GPU-Verlauf"), color::gpu}, std::tuple{&m_ramChart, tx("RAM-Verlauf"), color::ram}}) {
            auto* card = new Card;
            *chart = new Chart(title, "%", c);
            (*chart)->setFixedMax(100);
            (*chart)->setCapacity(120);
            card->body->addWidget(*chart);
            charts->add(card);
        }
        content->addWidget(charts);

        auto* info = new CardGrid(420, 2);
        auto* sys = new Card("System");
        m_sys = new QFormLayout;
        m_sys->setHorizontalSpacing(24);
        m_sys->setVerticalSpacing(8);
        sys->body->addLayout(m_sys);
        m_uptime = label("");
        sys->body->addStretch();
        info->add(sys);
        auto* disk = new Card(tx("Datenträger"));
        m_disks = new QVBoxLayout;
        disk->body->addLayout(m_disks);
        m_io = label("", "muted", true);
        disk->body->addWidget(m_io);
        disk->body->addStretch();
        info->add(disk);
        content->addWidget(info);
        content->addStretch();

        runAsync(this, [] { return std::make_pair(readSystemInfo(), readVolumes()); }, [this](const std::pair<SystemInfo, QList<VolumeInfo>>& r) {
            const auto& s = r.first;
            m_cpuName->setText(s.cpuName);
            const auto row = [this](const QString& k, const QString& v) { m_sys->addRow(label(k, "muted"), label(v.isEmpty() ? tx("nicht verfügbar") : v, nullptr, true)); };
            row("Windows", s.windowsName + "\n" + s.windowsBuild);
            row(tx("Mainboard"), s.mainboard);
            row("BIOS", s.bios);
            row(tx("Prozessor"), QString(tx("%1 Kerne, %2 Threads")).arg(s.cores).arg(s.threads));
            row(tx("RAM-Module"), s.ramModules.join("\n"));
            m_sys->addRow(label(tx("Laufzeit"), "muted"), m_uptime);
            for (const auto& v : r.second) {
                m_disks->addWidget(label(QString(tx("%1  %2   %3 frei von %4")).arg(v.root.left(2), v.label, formatBytes(double(v.free)), formatBytes(double(v.total)))));
                auto* bar = new QProgressBar;
                bar->setTextVisible(false);
                bar->setValue(v.total ? int(100 - 100.0 * double(v.free) / double(v.total)) : 0);
                bar->setAccessibleName(tx("Belegung ") + v.root);
                m_disks->addWidget(bar);
            }
            m_disks->addSpacing(6);
            m_disks->addWidget(label(s.disks.join("\n"), "muted", true));
        });
    }
    void activated() override {
        const auto n = app.backup.active().size();
        m_state->setText(n ? QString(tx("%1 Änderungen aktiv, rücksetzbar unter Wiederherstellung")).arg(n) : tx("Keine Systemänderungen aktiv"));
    }
    void onSample(const SystemSnapshot& s, const std::vector<float>&) override {
        const double t = double(s.timestampMs) / 1000;
        m_cpuChart->append(t, s.cpu.load);
        m_ramChart->append(t, s.ram.load);
        const auto* g = s.mainGpu();
        m_gpuChart->append(t, g ? g->load : std::nullopt);
        if (!isVisible()) return;
        m_cpu->setValue(s.cpu.load);
        m_cpuText->setText(tx("Takt: ") + value(s.cpu.mhz ? std::optional(*s.cpu.mhz / 1000) : std::nullopt, "GHz", 2) + tx("\nTemperatur: ") + value(s.cpu.tempC, "°C"));
        m_cpuText->setToolTip(s.cpu.tempC ? tx("Wert der ACPI-Thermalzone des Mainboards") : tx("Dieses Mainboard meldet Windows keine CPU-Temperatur. Genaue Kernwerte gibt es nur über einen eigenen Kernel-Treiber, den TITAN BOOST aus Sicherheitsgründen nicht installiert."));
        m_ram->setValue(s.ram.load);
        m_ramName->setText(formatBytes(double(s.ram.total)) + tx(" gesamt"));
        m_ramText->setText(tx("Genutzt: ") + formatBytes(double(s.ram.used)) + tx("\nFrei: ") + formatBytes(double(s.ram.available)));
        m_gpu->setValue(g ? g->load : std::nullopt);
        m_gpuName->setText(g ? g->name : tx("Keine Grafikkarte erkannt"));
        if (g) m_gpuText->setText("VRAM: " + (g->vramUsed ? formatBytes(double(*g->vramUsed)) + tx(" von\u00a0") + formatBytes(double(g->vramTotal)).replace(' ', QChar(0xa0)) : QString(tx("nicht verfügbar")))
                                  + tx("\nTemperatur: ") + value(g->tempC, "°C"));
        m_uptime->setText(formatDuration(uptimeSeconds()));
        m_io->setText(QString(tx("Lesen %1/s · Schreiben %2/s · Aktiv %3")).arg(formatBytes(s.disk.readBps.value_or(0)), formatBytes(s.disk.writeBps.value_or(0)), percent(s.disk.active)));
    }
private:
    Gauge *m_cpu, *m_gpu, *m_ram;
    QLabel *m_cpuName, *m_cpuText, *m_gpuName, *m_gpuText, *m_ramName, *m_ramText, *m_uptime, *m_io, *m_state;
    Chart *m_cpuChart, *m_gpuChart, *m_ramChart;
    QFormLayout* m_sys;
    QVBoxLayout* m_disks;
};

class CpuPage : public Page {
public:
    explicit CpuPage(Application& a) : Page(a, "CPU", tx("Auslastung, Takt und Programme mit hoher Last")) {
        auto* grid = new CardGrid(320, 3);
        auto* c1 = new Card;
        c1->body->addWidget(m_load = new Chart(tx("Auslastung"), "%", color::cpu));
        m_load->setFixedMax(100);
        m_load->setCapacity(120);
        grid->add(c1);
        auto* c2 = new Card;
        c2->body->addWidget(m_clock = new Chart(tx("Takt"), "GHz", color::cpu));
        m_clock->setDecimals(2);
        m_clock->setCapacity(120);
        grid->add(c2);
        auto* c3 = new Card;
        c3->body->addWidget(m_temp = new Chart(tx("Temperatur"), "°C", color::cpu));
        m_temp->setFixedMax(100);
        m_temp->setCapacity(120);
        m_temp->setEmptyText(tx("Dieses Mainboard meldet Windows keine CPU-Temperatur."));
        grid->add(c3);
        content->addWidget(grid);
        auto* cores = new Card(tx("Last je Thread"));
        cores->body->addWidget(m_cores = new CoreBars);
        m_cores->setFixedHeight(120);
        content->addWidget(cores);
        m_hint = new Card(tx("Einschätzung"));
        m_hintBody = new QVBoxLayout;
        m_hint->body->addLayout(m_hintBody);
        m_hintBody->addWidget(label(tx("Hintergrundlast wird gemessen …"), "muted"));
        content->addWidget(m_hint);
        auto* procs = new Card(tx("Programme nach CPU-Last"));
        procs->body->addWidget(m_procs = new ProcessTable(ProcessTable::ByCpu));
        content->addWidget(procs);
        content->addWidget(label(tx("TITAN BOOST ändert weder Spannung noch Takt noch BIOS-Einstellungen."), "muted", true));
        content->addStretch();
        connect(m_procs, &ProcessTable::updated, this, [this](const QList<win::ProcessInfo>& all) {
            if (++m_rounds < 3 || m_rounds % 5 != 3) return;
            clearLayout(m_hintBody);
            const quint32 fg = win::foregroundPid();
            double bg = 0;
            QStringList busy;
            for (const auto& p : all) {
                if (p.isProtected || p.pid == fg) continue;
                bg += p.cpuPercent;
                if (p.cpuPercent >= 3) busy << p.name + QString(" (%1 %)").arg(formatNumber(p.cpuPercent, 1));
            }
            m_hintBody->addWidget(busy.isEmpty()
                ? new InfoRow(glyph::ok, color::good, QString(tx("Hintergrundprogramme brauchen zusammen %1 % CPU")).arg(formatNumber(bg, 1)), tx("Kein einzelnes Programm fällt auf."))
                : new InfoRow(glyph::warn, color::warning, QString(tx("Hintergrundprogramme brauchen zusammen %1 % CPU")).arg(formatNumber(bg, 1)), tx("Auffällig: ") + busy.join(", ") + tx(". Der PC-Boost kann ihre Priorität senken.")));
        });
    }
    void activated() override { m_procs->start(); }
    void deactivated() override { m_procs->stop(); }
    void onSample(const SystemSnapshot& s, const std::vector<float>&) override {
        const double t = double(s.timestampMs) / 1000;
        m_load->append(t, s.cpu.load);
        m_clock->append(t, s.cpu.mhz ? std::optional(*s.cpu.mhz / 1000) : std::nullopt);
        m_temp->append(t, s.cpu.tempC);
        m_cores->setValues(s.cpu.cores);
    }
private:
    Chart *m_load, *m_clock, *m_temp;
    CoreBars* m_cores;
    ProcessTable* m_procs;
    Card* m_hint;
    QVBoxLayout* m_hintBody;
    int m_rounds = 0;
};

class RamPage : public Page {
public:
    explicit RamPage(Application& a) : Page(a, "RAM", tx("Speicherbelegung und speicherintensive Programme")) {
        auto* grid = new CardGrid(380, 2);
        auto* c1 = new Card;
        c1->body->addWidget(m_chart = new Chart(tx("Belegung"), "%", color::ram));
        m_chart->setFixedMax(100);
        m_chart->setCapacity(120);
        grid->add(c1);
        auto* c2 = new Card("Details");
        auto* f = new QFormLayout;
        f->setHorizontalSpacing(24);
        for (auto [l, t] : {std::pair{&m_total, tx("Gesamt")}, std::pair{&m_used, tx("Genutzt")}, std::pair{&m_free, tx("Frei")}, std::pair{&m_cache, tx("Datei-Cache")}, std::pair{&m_commit, tx("Zugesichert")}})
            f->addRow(label(t, "muted"), *l = label("–"));
        c2->body->addLayout(f);
        c2->body->addStretch();
        grid->add(c2);
        content->addWidget(grid);
        auto* diag = new Card(tx("Einschätzung"));
        m_diag = new QVBoxLayout;
        diag->body->addLayout(m_diag);
        content->addWidget(diag);
        auto* procs = new Card(tx("Programme nach Speicherbedarf"));
        procs->body->addWidget(m_procs = new ProcessTable(ProcessTable::ByRam));
        content->addWidget(procs);
        content->addWidget(label(tx("Kein „RAM leeren“: Erzwungenes Freigeben schreibt Daten auf den Datenträger, die Programme sofort wieder laden müssen. Das macht den PC langsamer. Wirksam ist, nicht benötigte Programme zu schließen."), "muted", true));
        content->addStretch();
    }
    void activated() override { m_procs->start(); }
    void deactivated() override { m_procs->stop(); m_last = -1; }
    void onSample(const SystemSnapshot& s, const std::vector<float>&) override {
        const auto& r = s.ram;
        m_chart->append(double(s.timestampMs) / 1000, r.load);
        if (!isVisible()) return;
        m_total->setText(formatBytes(double(r.total)));
        m_used->setText(formatBytes(double(r.used)));
        m_free->setText(formatBytes(double(r.available)));
        m_cache->setText(formatBytes(double(r.cached)));
        const double commit = r.commitLimit ? 100.0 * double(r.commitUsed) / double(r.commitLimit) : 0;
        m_commit->setText(QString(tx("%1 von %2")).arg(formatBytes(double(r.commitUsed)), formatBytes(double(r.commitLimit))));
        const int state = (r.load >= 90 ? 2 : r.load >= 80 ? 1 : 0) + (commit >= 90 ? 10 : 0);
        if (state == m_last) return;
        m_last = state;
        clearLayout(m_diag);
        if (r.load >= 90) m_diag->addWidget(new InfoRow(glyph::warn, color::critical, tx("Arbeitsspeicher fast voll"), tx("Windows lagert Daten auf den Datenträger aus. Das führt zu Rucklern. Schließe große Programme aus der Liste.")));
        else if (r.load >= 80) m_diag->addWidget(new InfoRow(glyph::warn, color::warning, tx("Wenig Reserve"), tx("Für ein großes Spiel kann der freie Speicher knapp werden.")));
        else m_diag->addWidget(new InfoRow(glyph::ok, color::good, tx("Genug freier Arbeitsspeicher"), tx("Belegter Speicher ist normal. Windows nutzt ihn als Cache und gibt ihn bei Bedarf frei.")));
        if (commit >= 90) m_diag->addWidget(new InfoRow(glyph::warn, color::critical, tx("Zugesicherter Speicher fast erschöpft"), tx("Programme können abstürzen. Vergrößere die Auslagerungsdatei oder schließe Programme.")));
    }
private:
    Chart* m_chart;
    QLabel *m_total, *m_used, *m_free, *m_cache, *m_commit;
    QVBoxLayout* m_diag;
    ProcessTable* m_procs;
    int m_last = -1;
};

class GpuPage : public Page {
public:
    explicit GpuPage(Application& a) : Page(a, "GPU", tx("Auslastung, Speicher und Sensoren deiner Grafikkarten")) {
        content->addLayout(m_list = new QVBoxLayout);
        m_list->setSpacing(16);
        content->addWidget(label(tx("Auslastung und Speicher kommen von Windows und gelten für NVIDIA, AMD und Intel. Temperatur und Takt liefert der Grafiktreiber, bei NVIDIA zusätzlich Leistung und Lüfter über NVML."), "muted", true));
        content->addStretch();
    }
    void onSample(const SystemSnapshot& s, const std::vector<float>&) override {
        if (s.gpus.size() != m_cards.size()) {
            clearLayout(m_list);
            m_cards.clear();
            for (const auto& g : s.gpus) {
                Entry e;
                auto* c = new Card(g.name);
                e.info = label("", "muted", true);
                c->body->addWidget(e.info);
                auto* grid = new CardGrid(300, 2);
                e.load = new Chart(tx("Auslastung"), "%", color::gpu);
                e.vram = new Chart("VRAM", "GB", color::gpu);
                e.temp = new Chart(tx("Temperatur"), "°C", color::gpu);
                e.clock = new Chart(tx("GPU-Takt"), "MHz", color::gpu);
                e.load->setFixedMax(100);
                e.temp->setFixedMax(100);
                e.vram->setDecimals(1);
                e.vram->setFixedMax(std::max(1.0, double(g.vramTotal) / (1ull << 30)));
                e.temp->setEmptyText(tx("Der Treiber liefert keine Temperatur."));
                e.clock->setEmptyText(tx("Der Treiber liefert keinen Takt."));
                for (auto* ch : {e.load, e.vram, e.temp, e.clock}) { ch->setCapacity(120); grid->add(ch); }
                c->body->addWidget(grid);
                e.sensors = label("", nullptr, true);
                c->body->addWidget(e.sensors);
                m_list->addWidget(c);
                m_cards.push_back(e);
            }
            if (s.gpus.empty()) m_list->addWidget(label(tx("Keine unterstützte Grafikkarte erkannt."), "muted"));
        }
        for (size_t i = 0; i < s.gpus.size(); ++i) {
            const auto& g = s.gpus[i];
            auto& e = m_cards[i];
            const double t = double(s.timestampMs) / 1000;
            e.load->append(t, g.load);
            e.vram->append(t, g.vramUsed ? std::optional(double(*g.vramUsed) / double(1ull << 30)) : std::nullopt);
            e.temp->append(t, g.tempC);
            e.clock->append(t, g.coreMhz);
            if (!isVisible()) continue;
            e.info->setText(QString(tx("%1 · %2 · Sensoren: %3")).arg(g.vendor, g.integrated ? tx("integriert, nutzt gemeinsamen Speicher") : formatBytes(double(g.vramTotal)) + " VRAM", g.sensorSource.isEmpty() ? tx("keine") : g.sensorSource));
            QStringList l;
            if (g.memMhz) l << tx("Speichertakt ") + value(g.memMhz, "MHz");
            if (g.powerW) l << tx("Leistung ") + value(g.powerW, "W");
            if (g.fanPercent) l << tx("Lüfter ") + value(g.fanPercent, "%");
            else if (g.fanRpm) l << tx("Lüfter ") + value(g.fanRpm, tx("U/min"));
            e.sensors->setText(l.join("   ·   "));
        }
    }
private:
    struct Entry { QLabel *info, *sensors; Chart *load, *vram, *temp, *clock; };
    QVBoxLayout* m_list;
    std::vector<Entry> m_cards;
};
} // namespace
Page* createDashboard(Application& a) { return new Dashboard(a); }
Page* createCpuPage(Application& a) { return new CpuPage(a); }
Page* createRamPage(Application& a) { return new RamPage(a); }
Page* createGpuPage(Application& a) { return new GpuPage(a); }
} // namespace titan::ui
