#include "titan/core/Language.h"
#include "titan/core/Changelog.h"
#include "titan/ui/Page.h"

namespace titan::ui {
void showNews(QWidget* parent, const QString& lastSeen) {
    QFile f(english() ? ":/resources/changelog_en.txt" : ":/resources/changelog.txt");
    if (!f.open(QIODevice::ReadOnly)) return;
    auto* d = new QDialog(parent);
    d->setObjectName("news");
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tx("Was ist neu"));
    d->resize(600, 600);
    auto* v = new QVBoxLayout(d);
    v->setContentsMargins(24, 20, 24, 20);
    v->setSpacing(14);
    v->addWidget(label(tx("Was ist neu"), "title"));
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* page = new QWidget;
    page->setObjectName("page");
    auto* list = new QVBoxLayout(page);
    list->setContentsMargins(0, 0, 10, 0);
    list->setSpacing(12);
    for (const auto& r : parseChangelog(QString::fromUtf8(f.readAll()))) {
        const bool fresh = isNewSince(r.version, lastSeen, TITAN_VERSION);
        auto* c = new Card("Version " + r.version + (fresh ? tx("  ·  Neu") : ""));
        for (const auto& item : r.items) {
            auto* row = new QVBoxLayout;
            row->setSpacing(2);
            const auto cut = item.indexOf(": ");
            if (cut > 0) row->addWidget(label(item.left(cut), nullptr, true));
            row->addWidget(label(cut > 0 ? item.mid(cut + 2) : item, "muted", true));
            c->body->addLayout(row);
        }
        list->addWidget(c);
    }
    list->addStretch();
    scroll->setWidget(page);
    v->addWidget(scroll, 1);
    auto* ok = button(tx("Alles klar"), "primary");
    ok->setDefault(true);
    QObject::connect(ok, &QPushButton::clicked, d, &QDialog::accept);
    v->addWidget(ok, 0, Qt::AlignRight);
    d->open();
}
} // namespace titan::ui
