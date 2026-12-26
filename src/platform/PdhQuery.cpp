#include "titan/platform/PdhQuery.h"
#include "titan/core/Logger.h"
#include <pdhmsg.h>

namespace titan::win {
PdhQuery::PdhQuery() { PdhOpenQueryW(nullptr, 0, &m_query); }
PdhQuery::~PdhQuery() { if (m_query) PdhCloseQuery(m_query); }

PDH_HCOUNTER PdhQuery::add(const wchar_t* path) {
    PDH_HCOUNTER c = nullptr;
    const PDH_STATUS s = PdhAddEnglishCounterW(m_query, path, 0, &c);
    if (s != ERROR_SUCCESS) {
        Log::info("pdh", QString("Zähler nicht verfügbar: %1 (0x%2)").arg(QString::fromWCharArray(path)).arg(quint32(s), 0, 16));
        return nullptr;
    }
    return c;
}
void PdhQuery::collect() { PdhCollectQueryData(m_query); }

std::optional<double> PdhQuery::value(PDH_HCOUNTER c) const {
    PDH_FMT_COUNTERVALUE v{};
    if (!c || PdhGetFormattedCounterValue(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) != ERROR_SUCCESS) return std::nullopt;
    if (v.CStatus != PDH_CSTATUS_VALID_DATA && v.CStatus != PDH_CSTATUS_NEW_DATA) return std::nullopt;
    return v.doubleValue;
}

std::vector<std::pair<QString, double>> PdhQuery::values(PDH_HCOUNTER c) const {
    std::vector<std::pair<QString, double>> out;
    if (!c) return out;
    DWORD size = 0, count = 0;
    constexpr DWORD fmt = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100;
    if (PdhGetFormattedCounterArrayW(c, fmt, &size, &count, nullptr) != PDH_STATUS(PDH_MORE_DATA)) return out;
    std::vector<BYTE> buf(size);
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buf.data());
    if (PdhGetFormattedCounterArrayW(c, fmt, &size, &count, items) != ERROR_SUCCESS) return out;
    out.reserve(count);
    for (DWORD i = 0; i < count; ++i)
        if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA)
            out.emplace_back(QString::fromWCharArray(items[i].szName), items[i].FmtValue.doubleValue);
    return out;
}
} // namespace titan::win
