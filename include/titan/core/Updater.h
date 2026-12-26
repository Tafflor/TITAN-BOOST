#pragma once
#include "titan/core/Result.h"
#include <QObject>
#include <QTimer>
#include <atomic>
#include <memory>
#include <optional>

namespace titan {

/// ECDSA P-256 ueber SHA-256 mit Windows CNG. Schluessel und Signaturen als rohe Bytes.
namespace signature {
struct KeyPair { QByteArray priv, pub; };
KeyPair generate();
QByteArray sign(const QByteArray& data, const QByteArray& priv);
bool verify(const QByteArray& data, const QByteArray& sig, const QByteArray& pub);
}

struct UpdateInfo { QString version, notes, fileName; QByteArray sha256; qint64 size = 0; };

/// Sucht signierte Updates in den GitHub-Releases und installiert sie nach Zustimmung.
class Updater : public QObject {
    Q_OBJECT
public:
    enum State { Idle, Checking, UpToDate, Available, Downloading, Installing, Failed };
    /// Leere Adresse: Updates sind in diesem Build abgeschaltet.
    Updater(const QString& baseUrl, const QByteArray& publicKey, const QString& currentVersion, const QString& downloadDir, QObject* parent = nullptr);
    ~Updater() override { *m_cancel = true; }
    static QString defaultUrl();
    static QByteArray defaultKey();

    bool configured() const { return !m_base.isEmpty(); }
    void setAutomatic(bool on);
    void check();
    void install();
    State state() const { return m_state; }
    const std::optional<UpdateInfo>& available() const { return m_info; }
    QString message() const { return m_message; }
    int percent() const { return m_percent; }

    /// Prueft Signatur und Inhalt. Aeltere oder gleiche Versionen ergeben keine Info, aber auch keinen Fehler.
    static ValueResult<std::optional<UpdateInfo>> parse(const QByteArray& manifest, const QByteArray& sig, const QByteArray& pub, const QString& current);
    /// Laedt und prueft das Setup. value ist der Pfad.
    static ValueResult<QString> download(const QString& url, const UpdateInfo& info, const QString& dir, const std::atomic_bool& cancel, std::atomic_int& percent);
    /// Startet das Setup nur, wenn die Datei in diesem Moment noch zur Pruefsumme passt.
    static Result launch(const QString& setup, const UpdateInfo& info);
signals:
    void changed();
    /// Einmal je gefundener Version, fuer die Benachrichtigung.
    void found(const QString& version);
    /// Das Setup wartet, bis TITAN BOOST beendet ist.
    void quitRequested();
private:
    void set(State s, const QString& message = {});
    QString m_base, m_current, m_dir, m_message, m_announced;
    QByteArray m_key;
    std::optional<UpdateInfo> m_info;
    State m_state = Idle;
    int m_percent = 0;
    QTimer m_timer, m_progress;
    std::shared_ptr<std::atomic_bool> m_cancel = std::make_shared<std::atomic_bool>(false);
};

} // namespace titan
