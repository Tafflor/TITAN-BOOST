#pragma once
#include "titan/core/Database.h"
#include <QDateTime>
#include <QList>
#include <QString>
#include <atomic>
#include <functional>
#include <optional>

namespace titan {

struct Metric {
    QString key, name, unit;
    bool higherIsBetter = true;
    double value = 0;            ///< Median der Durchlaeufe
    double spreadPercent = 0;    ///< Streuung zwischen den Durchlaeufen
};
struct BenchmarkRun { qint64 id = 0; QString label; QDateTime created; QList<Metric> metrics; QStringList notes; };

struct Comparison {
    enum Verdict { Better, Worse, Noise };
    Metric before, after;
    double changePercent = 0;    ///< positiv = besser
    Verdict verdict = Noise;
};

class BenchmarkEngine {
public:
    explicit BenchmarkEngine(Database& db) : m_db(db) {}
    using Progress = std::function<void(int, QString)>;
    /// Dauert etwa 25 Sekunden. Leeres Ergebnis bei Abbruch.
    BenchmarkRun run(const QString& label, const std::atomic_bool& cancel, const Progress& progress);
    qint64 save(BenchmarkRun& run);
    QList<BenchmarkRun> list();
    void remove(qint64 id);
    /// Unterschiede innerhalb der Messstreuung (mindestens 3 %) gelten nicht als Veraenderung.
    static QList<Comparison> compare(const BenchmarkRun& before, const BenchmarkRun& after);
    static Metric summarize(Metric m, std::vector<double> samples);
    /// Letzte von Windows gemessene Startzeit in Sekunden. Das Protokoll ist nur mit Adminrechten lesbar.
    static std::optional<double> bootSeconds(QString* why = nullptr);
private:
    Database& m_db;
};

} // namespace titan
