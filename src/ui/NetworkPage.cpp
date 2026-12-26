#include "titan/core/Language.h"
#include "titan/core/Async.h"
#include "titan/optimization/NetworkAnalyzer.h"
#include "titan/ui/Page.h"
#include "titan/monitoring/SystemInfo.h"

namespace titan::ui {
namespace {
class NetworkPage : public Page {
public:
    explicit NetworkPage(Application& a) : Page(a, tx("Netzwerk"), tx("Latenz, Paketverlust und Diagnose deiner Verbindung")) {
        auto* test = new Card(tx("Verbindungstest"));
        auto* row = new QHBoxLayout;
        m_target = new QLineEdit(app.settings.pingTarget());
        m_target->setAccessibleName(tx("Zieladresse"));
        m_target->setPlaceholderText(tx("Adresse oder Name, z. B. 1.1.1.1"));
        row->addWidget(label(tx("Ziel"), "muted"));
        row->addWidget(m_target, 1);
        row->addWidget(m_run = button(tx("Test starten"), "primary"));
        test->body->addLayout(row);
        auto* grid = new CardGrid(140, 5);
        for (auto [l, t] : {std::pair{&m_avg, tx("Mittlere Latenz")}, std::pair{&m_range, tx("Kleinste / größte")}, std::pair{&m_jitter, tx("Schwankung")}, std::pair{&m_loss, tx("Paketverlust")}, std::pair{&m_dns, tx("DNS-Antwort")}}) {
            auto* w = new QWidget;
            auto* v = new QVBoxLayout(w);
            v->setContentsMargins(0, 6, 0, 6);
            v->addWidget(label(t, "muted"));
            v->addWidget(*l = label("–", "cardTitle"));
            grid->add(w);
        }
        test->body->addWidget(grid);
        test->body->addWidget(m_chart = new Chart(tx("Antwortzeit"), "ms", color::cpu));
        m_chart->setDecimals(1);
        m_chart->setEmptyText(tx("Der Test sendet 30 Pakete und dauert etwa 15 Sekunden."));
        content->addWidget(test);
        m_diag = new Card(tx("Diagnose"));
        m_rows = new QVBoxLayout;
        m_diag->body->addLayout(m_rows);
        m_diag->hide();
        content->addWidget(m_diag);
        auto* ad = new Card(tx("Aktive Netzwerkadapter"));
        ad->body->addWidget(m_live = label("", "muted"));
        ad->body->addWidget(m_table = new Table({"Adapter", tx("Typ"), tx("Verbindung"), "IPv4", "Router", tx("DNS-Server")}, 5));
        content->addWidget(ad);
        content->addWidget(label(tx("TITAN BOOST ändert weder TCP-Einstellungen noch DNS-Server."), "muted", true));
        content->addStretch();
        connect(m_run, &QPushButton::clicked, this, [this] { run(); });
        connect(m_target, &QLineEdit::returnPressed, this, [this] { if (!m_busy) run(); });
    }
    ~NetworkPage() override { *m_cancel = true; }
    void activated() override {
        runAsync(this, [] { return NetworkAnalyzer::adapters(); }, [this](const QList<AdapterInfo>& l) {
            m_table->setRowCount(int(l.size()));
            for (int i = 0; i < l.size(); ++i) {
                const auto& a = l[i];
                m_table->set(i, 0, a.name)->setToolTip(a.description);
                m_table->set(i, 1, a.type);
                m_table->set(i, 2, a.linkBps ? numberLocale().toString(double(a.linkBps) / 1e6, 'f', 0) + " Mbit/s" : "–");
                m_table->set(i, 3, a.ipv4.isEmpty() ? "–" : a.ipv4);
                m_table->set(i, 4, a.gateway.isEmpty() ? "–" : a.gateway);
                m_table->set(i, 5, a.dns.isEmpty() ? "–" : a.dns.join(", "));
            }
            m_table->updateGeometry();
        });
    }
    void onSample(const SystemSnapshot& s, const std::vector<float>&) override {
        if (isVisible()) m_live->setText(QString(tx("Empfang %1/s · Senden %2/s")).arg(formatBytes(s.net.downBps), formatBytes(s.net.upBps)));
    }
private:
    void run() {
        if (m_busy) { *m_cancel = true; return; }
        const QString target = m_target->text().trimmed();
        if (target.isEmpty()) { m_target->setFocus(); return; }
        app.settings.setPingTarget(target);
        m_busy = true;
        m_cancel = std::make_shared<std::atomic_bool>(false);
        m_run->setText(tx("Abbrechen"));
        m_chart->clear();
        m_chart->setEmptyText(tx("Router wird geprüft …"));
        m_n = 0;
        QPointer<NetworkPage> self(this);
        runAsync(this, [target, c = m_cancel, self] {
            return NetworkAnalyzer::diagnose(target, *c, [self](double ms) {
                QMetaObject::invokeMethod(qApp, [self, ms] { if (self) self->m_chart->append(self->m_n++ * 0.2, ms < 0 ? std::nullopt : std::optional(ms)); });
            });
        }, [this](const NetworkReport& r) {
            m_busy = false;
            m_run->setText(tx("Test starten"));
            if (*m_cancel) { m_chart->setEmptyText(tx("Test abgebrochen.")); return; }
            const auto& p = r.internet;
            const auto ms = [](double v) { return value(v, "ms", 1); };
            m_avg->setText(p.received ? ms(p.average()) : "–");
            m_range->setText(p.received ? ms(p.minimum()) + " / " + ms(p.maximum()) : "–");
            m_jitter->setText(p.received ? ms(p.jitter()) : "–");
            m_loss->setText(p.sent ? value(p.loss(), "%", 1) : "–");
            m_dns->setText(r.dnsMs ? ms(*r.dnsMs) : tx("keine Antwort"));
            clearLayout(m_rows);
            for (const auto& f : r.findings) m_rows->addWidget(new InfoRow(f.ok ? glyph::ok : glyph::warn, f.ok ? color::good : color::warning, f.title, f.detail));
            m_diag->show();
        });
    }
    QLineEdit* m_target;
    QPushButton* m_run;
    QLabel *m_avg, *m_range, *m_jitter, *m_loss, *m_dns, *m_live;
    Chart* m_chart;
    Card* m_diag;
    QVBoxLayout* m_rows;
    Table* m_table;
    std::shared_ptr<std::atomic_bool> m_cancel = std::make_shared<std::atomic_bool>(false);
    bool m_busy = false;
    int m_n = 0;
};
} // namespace
Page* createNetworkPage(Application& a) { return new NetworkPage(a); }
} // namespace titan::ui
