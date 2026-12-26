#include "titan/core/Language.h"
#include "titan/optimization/StorageTree.h"
#include "titan/core/Logger.h"
#include "titan/platform/WinUtil.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <condition_variable>
#include <mutex>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <thread>
#include <wrl/client.h>

namespace titan {
namespace {
using Microsoft::WRL::ComPtr;
quint32 unixTime(const FILETIME& f) {
    const quint64 t = ((quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 10000000ull;
    return t > 11644473600ull ? quint32(t - 11644473600ull) : 0;
}
QString native(const QString& p) {
    QString s = QDir::toNativeSeparators(QDir::cleanPath(p));
    while (s.endsWith('\\')) s.chop(1);
    return s;
}
bool isLocal(const QString& p) { return p.size() >= 2 && p[1] == ':' && p[0].isLetter(); }

struct Job { quint32 index; std::wstring path; };

/// Tatsaechlich belegter Platz. Nur bei komprimierten, luecken- oder cloudbasierten Dateien weicht er ab.
quint64 diskSize(const WIN32_FIND_DATAW& fd, const std::wstring& path) {
    const quint64 size = (quint64(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
    constexpr DWORD special = FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;
    if (!(fd.dwFileAttributes & special)) return size;
    DWORD high = 0;
    const DWORD low = GetCompressedFileSizeW(path.c_str(), &high);
    return low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR ? size : (quint64(high) << 32) | low;
}
} // namespace

std::shared_ptr<StorageTree> StorageTree::scan(const QString& path, Progress& pr, int threads) {
    const QString root = native(path);
    if (!isLocal(root) || !QFileInfo(root + "\\").isDir()) return nullptr;
    auto tree = std::make_shared<StorageTree>();
    auto& t = *tree;
    Node top;
    top.flags = Directory;
    top.nameLen = quint16(root.size());
    t.m_names.assign(reinterpret_cast<const char16_t*>(root.utf16()), reinterpret_cast<const char16_t*>(root.utf16()) + root.size());
    t.m_nodes.push_back(top);

    std::vector<Job> jobs;
    jobs.push_back(Job{0, L"\\\\?\\" + root.toStdWString()});
    std::mutex m;
    std::condition_variable cv;
    int active = 0;
    const auto work = [&] {
        QHash<QString, Type> types;
        std::vector<Node> found;
        std::vector<char16_t> names;
        std::unique_lock lock(m);
        for (;;) {
            cv.wait(lock, [&] { return !jobs.empty() || !active || pr.cancel; });
            if (pr.cancel || jobs.empty()) break;
            const Job job = std::move(jobs.back());   // Tiefe zuerst haelt die Warteschlange klein
            jobs.pop_back();
            ++active;
            lock.unlock();

            found.clear();
            names.clear();
            Node rest;
            rest.flags = Small;
            WIN32_FIND_DATAW fd;
            const HANDLE h = FindFirstFileExW((job.path + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
            const bool denied = h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED;
            quint64 bytes = 0, files = 0;
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    const std::wstring_view n(fd.cFileName);
                    if (n == L"." || n == L"..") continue;
                    // Verknuepfungen zeigen auf andere Orte und wuerden doppelt zaehlen.
                    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(fd.dwReserved0)) continue;
                    Node c;
                    c.modified = unixTime(fd.ftLastWriteTime);
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) c.flags = Directory;
                    else {
                        c.size = diskSize(fd, job.path + L"\\" + std::wstring(n));
                        c.files = 1;
                        bytes += c.size;
                        ++files;
                        const auto dot = n.rfind(L'.');
                        QString ext;
                        if (dot != n.npos && dot > 0 && n.size() - dot <= 12) ext = QString::fromWCharArray(n.data() + dot + 1, int(n.size() - dot - 1)).toLower();
                        Type& ty = types[ext];
                        ty.bytes += c.size;
                        ++ty.files;
                        if (c.size < kSmall) {
                            rest.size += c.size;
                            ++rest.files;
                            rest.modified = std::max(rest.modified, c.modified);
                            continue;
                        }
                    }
                    c.nameAt = names.size();
                    c.nameLen = quint16(n.size());
                    names.insert(names.end(), n.begin(), n.end());
                    found.push_back(c);
                } while (!pr.cancel && FindNextFileW(h, &fd));
                FindClose(h);
            }
            if (rest.files) found.push_back(rest);
            pr.files += files;
            pr.bytes += bytes;

            lock.lock();
            const auto first = quint32(t.m_nodes.size());
            t.m_nodes[job.index].first = first;
            t.m_nodes[job.index].count = quint32(found.size());
            if (denied) { t.m_nodes[job.index].flags |= Denied; ++t.m_denied; }
            const quint64 base = t.m_names.size();
            t.m_names.insert(t.m_names.end(), names.begin(), names.end());
            for (size_t i = 0; i < found.size(); ++i) {
                Node c = found[i];
                if (c.flags & Directory) {
                    const std::wstring sub(names.data() + c.nameAt, names.data() + c.nameAt + c.nameLen);
                    jobs.push_back(Job{first + quint32(i), job.path + L"\\" + sub});
                }
                c.parent = job.index;
                c.nameAt += base;
                t.m_nodes.push_back(c);
            }
            --active;
            if (jobs.empty() && !active) cv.notify_all();
            else if (jobs.size() > 1) cv.notify_one();
        }
        for (auto it = types.cbegin(); it != types.cend(); ++it) { Type& ty = t.m_types[it.key()]; ty.bytes += it.value().bytes; ty.files += it.value().files; }
        lock.unlock();
        cv.notify_all();
    };
    std::vector<std::thread> pool;
    for (int i = 0; i < std::max(1, threads); ++i) pool.emplace_back(work);
    for (auto& th : pool) th.join();
    if (pr.cancel) return nullptr;

    // Kinder stehen immer hinter ihrem Ordner, daher genuegt ein Durchlauf von hinten.
    for (size_t i = t.m_nodes.size() - 1; i > 0; --i) {
        const Node& c = t.m_nodes[i];
        Node& p = t.m_nodes[c.parent];
        p.size += c.size;
        p.files += c.files;
        p.modified = std::max(p.modified, c.modified);
    }
    t.m_order.resize(t.m_nodes.size());
    t.m_row.resize(t.m_nodes.size());
    for (quint32 i = 0; i < t.size(); ++i) t.m_order[i] = i;
    t.sort(BySize, true);
    return tree;
}

QString StorageTree::name(quint32 i) const {
    const Node& n = m_nodes[i];
    return QString(reinterpret_cast<const QChar*>(m_names.data() + n.nameAt), n.nameLen);
}
QString StorageTree::path(quint32 i) const {
    QString s = name(i);
    while (i) { i = m_nodes[i].parent; s.prepend(name(i) + "\\"); }
    return s.size() == 2 ? s + "\\" : s;
}

void StorageTree::sortRange(quint32 parent) {
    const Node& p = m_nodes[parent];
    const auto b = m_order.begin() + p.first;
    std::sort(b, b + p.count, [this](quint32 x, quint32 y) {
        if (m_desc) std::swap(x, y);
        const Node &a = m_nodes[x], &c = m_nodes[y];
        const quint64 va = m_by == BySize ? a.size : m_by == ByFiles ? a.files : m_by == ByDate ? a.modified : 0;
        const quint64 vc = m_by == BySize ? c.size : m_by == ByFiles ? c.files : m_by == ByDate ? c.modified : 0;
        if (va != vc) return va < vc;
        const int r = CompareStringOrdinal(reinterpret_cast<const wchar_t*>(m_names.data() + a.nameAt), a.nameLen,
                                           reinterpret_cast<const wchar_t*>(m_names.data() + c.nameAt), c.nameLen, TRUE);
        return r == CSTR_EQUAL ? x < y : r == CSTR_LESS_THAN;
    });
    for (quint32 r = 0; r < p.count; ++r) m_row[m_order[p.first + r]] = r;
}
void StorageTree::sort(Sort by, bool desc) {
    m_by = by;
    m_desc = desc;
    for (quint32 i = 0; i < size(); ++i) if (m_nodes[i].count) sortRange(i);
}

void StorageTree::remove(quint32 i) {
    if (!i || (m_nodes[i].flags & Removed)) return;
    Node& n = m_nodes[i];
    Node& p = m_nodes[n.parent];
    for (quint32 r = m_row[i]; r + 1 < p.count; ++r) {
        const quint32 next = m_order[p.first + r + 1];
        m_order[p.first + r] = next;
        m_row[next] = r;
    }
    --p.count;
    n.flags |= Removed;
    for (quint32 a = n.parent;; a = m_nodes[a].parent) {
        m_nodes[a].size -= n.size;
        m_nodes[a].files -= n.files;
        if (!a) break;
    }
}

std::vector<quint32> StorageTree::largestFiles(size_t n) const {
    std::vector<quint32> l;
    std::vector<bool> gone(m_nodes.size());
    for (quint32 i = 1; i < size(); ++i) {
        gone[i] = (m_nodes[i].flags & Removed) || gone[m_nodes[i].parent];
        if (!gone[i] && !(m_nodes[i].flags & (Directory | Small))) l.push_back(i);
    }
    n = std::min(n, l.size());
    std::partial_sort(l.begin(), l.begin() + ptrdiff_t(n), l.end(), [this](quint32 a, quint32 b) { return m_nodes[a].size > m_nodes[b].size; });
    l.resize(n);
    return l;
}

namespace storage {
namespace {
/// Loest Junctions, SUBST-Laufwerke und Kurznamen auf, damit Schutzregeln den echten Ort pruefen.
QString realPath(const QString& path) {
    const auto h = win::makeHandle(CreateFileW(win::w("\\\\?\\" + path), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    wchar_t buf[4096];
    const DWORD n = h ? GetFinalPathNameByHandleW(h.get(), buf, DWORD(std::size(buf)), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS) : 0;
    if (!n || n >= std::size(buf)) return {};
    QString s = QString::fromWCharArray(buf, int(n));
    if (s.startsWith("\\\\?\\")) s.remove(0, 4);
    return native(s);
}
bool within(const QString& p, const QString& dir) { return !dir.isEmpty() && (p == dir || p.startsWith(dir + "\\")); }

/// Alles darin ist tabu.
QString treeReason(const QString& p) {
    static const QSet<QString> systemTop{"windows", "windows.old", "$recycle.bin", "$sysreset", "$windows.~bt", "$windows.~ws", "$winreagent", "system volume information", "recovery", "boot", "efi",
                                         "perflogs", "config.msi", "msocache", "documents and settings", "dokumente und einstellungen", "wpsystem",
                                         "pagefile.sys", "hiberfil.sys", "swapfile.sys", "bootmgr", "bootnxt", "dumpstack.log", "dumpstack.log.tmp"};
    static const QSet<QString> programTop{"program files", "program files (x86)", "programme", "programdata", "windowsapps"};
    const QString top = p.section('\\', 1, 1);
    if (systemTop.contains(top) || within(p, native(win::windowsDir()).toLower())) return tx("Gehört zu Windows.");
    if (programTop.contains(top)) return tx("Gehört zu installierten Programmen. Entferne sie über die Windows-Einstellungen unter „Apps“.");
    if (within(p, native(QCoreApplication::applicationDirPath()).toLower())) return tx("Gehört zu TITAN BOOST.");
    const QStringList s = p.split('\\');
    if (s.value(1) == "users") {
        if (s.size() == 4 && s[3].startsWith("ntuser")) return tx("Gehört zum Windows-Benutzerprofil.");
        if (s.value(2) == "default" || s.value(2) == "all users") return tx("Gehört zu Windows.");
        if (s.value(3) == "appdata" && (s.value(5) == "microsoft" || (s.value(4) == "local" && s.value(5) == "packages"))) return tx("Enthält Daten von Windows und seinen Apps.");
        if (s.value(3) == "appdata" && s.value(4) == "local" && s.value(5) == "programs") return tx("Gehört zu installierten Programmen. Entferne sie über die Windows-Einstellungen unter „Apps“.");
        if (s.value(3) == "appdata" && s.value(4) == "local" && s.value(5) == "titanboost") return tx("Enthält die Sicherungen von TITAN BOOST.");
    }
    return {};
}
/// Der Ordner selbst ist tabu, sein Inhalt nicht unbedingt.
QString selfReason(const QString& p) {
    if (p.size() <= 2) return tx("Ein ganzes Laufwerk lässt sich hier nicht löschen.");
    const QStringList s = p.split('\\');
    if (s.value(1) == "users" && (s.size() <= 3 || (s[3] == "appdata" && s.size() <= 5))) return tx("Der Ordner gehört zum Benutzerprofil. Seinen Inhalt kannst du einzeln verwalten.");
    using S = QStandardPaths;
    for (auto loc : {S::HomeLocation, S::DesktopLocation, S::DocumentsLocation, S::DownloadLocation, S::PicturesLocation, S::MusicLocation, S::MoviesLocation, S::TempLocation})
        if (within(native(S::writableLocation(loc)).toLower(), p)) return tx("Der Ordner gehört zum Benutzerprofil. Seinen Inhalt kannst du einzeln verwalten.");
    for (const QString& own : {native(QCoreApplication::applicationDirPath()), native(win::windowsDir())})
        if (within(own.toLower(), p)) return tx("Darin liegen geschützte Programme.");
    return {};
}

Result com(HRESULT hr, const QString& what) {
    return SUCCEEDED(hr) ? Result::success() : Result::fail(QString("%1: %2").arg(what, win::errorText(DWORD(hr))));
}

/// Laeuft in einem eigenen STA-Thread, denn die Shell zeigt darin ihre Dialoge.
Outcome operate(const QStringList& paths, const QString& target, void* owner, bool silent) {
    Outcome o;
    std::thread([&] {
        const win::ComScope scope(COINIT_APARTMENTTHREADED);
        ComPtr<IFileOperation> op;
        HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op));
        // Passt etwas nicht in den Papierkorb, fragt Windows vor dem endgueltigen Loeschen nach.
        DWORD flags = FOF_ALLOWUNDO | FOF_WANTNUKEWARNING | FOF_NOCONFIRMMKDIR;
        if (target.isEmpty()) flags |= FOFX_RECYCLEONDELETE | FOF_NOCONFIRMATION;
        if (silent) flags |= FOF_SILENT | FOF_NOERRORUI | FOF_NOCONFIRMATION;
        if (SUCCEEDED(hr)) hr = op->SetOperationFlags(flags);
        if (SUCCEEDED(hr) && owner) op->SetOwnerWindow(HWND(owner));
        ComPtr<IShellItem> dest;
        if (SUCCEEDED(hr) && !target.isEmpty()) hr = SHCreateItemFromParsingName(win::w(target), nullptr, IID_PPV_ARGS(&dest));
        QStringList queued;
        for (const auto& p : paths) {
            if (FAILED(hr)) break;
            ComPtr<IShellItem> item;
            if (FAILED(SHCreateItemFromParsingName(win::w(p), nullptr, IID_PPV_ARGS(&item)))) continue;
            hr = target.isEmpty() ? op->DeleteItem(item.Get(), nullptr) : op->MoveItem(item.Get(), dest.Get(), nullptr, nullptr);
            if (SUCCEEDED(hr)) queued << p;
        }
        if (SUCCEEDED(hr) && queued.isEmpty()) { o.result = Result::fail(tx("Die Einträge gibt es nicht mehr.")); return; }
        if (SUCCEEDED(hr)) hr = op->PerformOperations();
        BOOL aborted = FALSE;
        if (op) op->GetAnyOperationsAborted(&aborted);
        for (const auto& p : queued) if (GetFileAttributesW(win::w("\\\\?\\" + p)) == INVALID_FILE_ATTRIBUTES && (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)) o.done << p;
        if (o.done.size() == paths.size()) return;
        if (aborted || hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) o.result = Result::fail(tx("Abgebrochen. Ein Teil der Einträge ist noch da."));
        else o.result = FAILED(hr) ? com(hr, tx("Windows meldet")) : Result::fail(tx("Nicht alle Einträge ließen sich bearbeiten. Vielleicht sind Dateien geöffnet."));
    }).join();
    return o;
}
QStringList allowed(const QStringList& paths, Outcome& o) {
    QStringList l;
    for (const auto& raw : paths) {
        const QString p = native(raw);
        if (const QString why = blockReason(p); !why.isEmpty()) o.result = Result::fail(p + "\n" + why, Result::Code::NotAllowed);
        else l << p;
    }
    return l;
}
} // namespace

QString blockReason(const QString& raw) {
    const QString p = native(raw);
    if (!isLocal(p)) return tx("Nur Dateien auf diesem PC lassen sich verwalten.");
    const QString real = realPath(p);
    for (const QString& c : {p.toLower(), real.toLower()}) {
        if (c.isEmpty()) continue;
        if (const QString r = treeReason(c); !r.isEmpty()) return r;
        if (const QString r = selfReason(c); !r.isEmpty()) return r;
    }
    const DWORD a = GetFileAttributesW(win::w("\\\\?\\" + p));
    if (a == INVALID_FILE_ATTRIBUTES) return tx("Der Eintrag ist nicht mehr da oder nicht lesbar.");
    if (real.isEmpty() && (a & FILE_ATTRIBUTE_SYSTEM)) return tx("Windows hat den Eintrag geschützt.");
    if ((a & FILE_ATTRIBUTE_SYSTEM) && (!(a & FILE_ATTRIBUTE_DIRECTORY) || (a & FILE_ATTRIBUTE_HIDDEN))) return tx("Windows hat den Eintrag als Systemdatei markiert.");
    return {};
}
QString targetReason(const QString& raw) {
    const QString p = native(raw);
    if (!isLocal(p) || !QFileInfo(p + "\\").isDir()) return tx("Bitte einen vorhandenen Ordner auf diesem PC wählen.");
    if (const QString r = treeReason(p.toLower()); !r.isEmpty()) return r;
    return treeReason(realPath(p).toLower());
}

Outcome recycle(const QStringList& paths, void* owner, bool silent) {
    Outcome blocked;
    const auto l = allowed(paths, blocked);
    if (!blocked.result) return blocked;   // ganz oder gar nicht
    const auto o = operate(l, {}, owner, silent);
    Log::info("storage", QString("%1 von %2 Einträgen in den Papierkorb gelegt").arg(o.done.size()).arg(l.size()));
    return o;
}
Outcome move(const QStringList& paths, const QString& dir, void* owner, bool silent) {
    Outcome blocked;
    if (const QString why = targetReason(dir); !why.isEmpty()) { blocked.result = Result::fail(why, Result::Code::NotAllowed); return blocked; }
    const auto l = allowed(paths, blocked);
    if (!blocked.result) return blocked;
    const QString target = native(dir);
    for (const auto& p : l)
        if (within(target.toLower(), p.toLower()) || QFileInfo(p).path().compare(QDir::fromNativeSeparators(target.size() == 2 ? target + "\\" : target), Qt::CaseInsensitive) == 0) {
            blocked.result = Result::fail(tx("Das Ziel liegt im selben Ordner."));
            return blocked;
        }
    const auto o = operate(l, target.size() == 2 ? target + "\\" : target, owner, silent);
    Log::info("storage", QString("%1 von %2 Einträgen verschoben nach %3").arg(o.done.size()).arg(l.size()).arg(target));
    return o;
}
void showInExplorer(const QString& path) {
    std::thread([p = native(path)] {
        const win::ComScope scope(COINIT_APARTMENTTHREADED);
        const QString full = p.size() == 2 ? p + "\\" : p;
        if (PIDLIST_ABSOLUTE id = ILCreateFromPathW(win::w(full))) { SHOpenFolderAndSelectItems(id, 0, nullptr, 0); ILFree(id); }
    }).detach();
}
} // namespace storage
} // namespace titan
