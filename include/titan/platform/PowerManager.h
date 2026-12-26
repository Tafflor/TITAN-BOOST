#pragma once
#include "titan/core/Result.h"
#include <QList>

namespace titan::win {
struct PowerPlan { QString guid, name; bool active = false; };
QList<PowerPlan> powerPlans();
QString activePowerPlan();
Result setActivePowerPlan(const QString& guid);
bool onBattery();
inline constexpr const char* kHighPerformance = "{8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c}";
inline constexpr const char* kBalanced = "{381b4222-f694-41f0-9685-ff5bb260df2e}";
inline constexpr const char* kPowerSaver = "{a1841308-3541-4fab-bc81-f71556f20b4a}";
}
