#pragma once
#include <windows.h>
#include <pdh.h>
#include <QString>
#include <optional>
#include <utility>
#include <vector>

namespace titan::win {
/// Duenner RAII-Wrapper um eine PDH-Abfrage mit sprachunabhaengigen Zaehlernamen.
class PdhQuery {
public:
    PdhQuery();
    ~PdhQuery();
    PdhQuery(const PdhQuery&) = delete;
    PdhQuery& operator=(const PdhQuery&) = delete;
    /// nullptr, wenn dieses System den Zaehler nicht anbietet.
    PDH_HCOUNTER add(const wchar_t* path);
    void collect();
    std::optional<double> value(PDH_HCOUNTER c) const;
    std::vector<std::pair<QString, double>> values(PDH_HCOUNTER c) const;
private:
    PDH_HQUERY m_query = nullptr;
};
}
