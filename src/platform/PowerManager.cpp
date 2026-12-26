#include "titan/platform/PowerManager.h"
#include "titan/platform/WinUtil.h"
#include <QUuid>
#include <powrprof.h>
#include <vector>

namespace titan::win {
static QString guidText(const GUID& g) { return QUuid(g).toString(); }

QString activePowerPlan() {
    GUID* g = nullptr;
    if (PowerGetActiveScheme(nullptr, &g) != ERROR_SUCCESS) return {};
    const QString s = guidText(*g);
    LocalFree(g);
    return s;
}

QList<PowerPlan> powerPlans() {
    QList<PowerPlan> out;
    const QString active = activePowerPlan();
    GUID g;
    for (ULONG i = 0;; ++i) {
        DWORD size = sizeof g;
        if (PowerEnumerate(nullptr, nullptr, nullptr, ACCESS_SCHEME, i, reinterpret_cast<UCHAR*>(&g), &size) != ERROR_SUCCESS) break;
        DWORD n = 0;
        PowerReadFriendlyName(nullptr, &g, nullptr, nullptr, nullptr, &n);
        std::vector<wchar_t> name(n / sizeof(wchar_t) + 1, L'\0');
        PowerReadFriendlyName(nullptr, &g, nullptr, nullptr, reinterpret_cast<UCHAR*>(name.data()), &n);
        const QString id = guidText(g);
        out << PowerPlan{id, QString::fromWCharArray(name.data()), id == active};
    }
    return out;
}

Result setActivePowerPlan(const QString& guid) {
    const GUID g = QUuid(guid);
    const DWORD rc = PowerSetActiveScheme(nullptr, &g);
    return rc == ERROR_SUCCESS ? Result::success()
                               : Result::fail(errorText(rc), rc == ERROR_ACCESS_DENIED ? Result::Code::AccessDenied : Result::Code::Failed);
}

bool onBattery() {
    SYSTEM_POWER_STATUS s{};
    return GetSystemPowerStatus(&s) && s.ACLineStatus == 0;
}
} // namespace titan::win
