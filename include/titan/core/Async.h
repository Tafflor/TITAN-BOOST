#pragma once
#include "titan/core/Logger.h"
#include <QFutureWatcher>
#include <QObject>
#include <QtConcurrent>
#include <exception>
#include <optional>
#include <type_traits>

namespace titan {

/// Fuehrt work im Threadpool aus und ruft done im Thread von context auf.
/// Stirbt context vorher, entfaellt done. Ausnahmen werden protokolliert, done erhaelt dann einen Standardwert.
template <class Work, class Done>
void runAsync(QObject* context, Work work, Done done) {
    using R = std::invoke_result_t<Work>;
    auto* watcher = new QFutureWatcher<R>(context);
    QObject::connect(watcher, &QFutureWatcher<R>::finished, context, [watcher, done]() mutable {
        watcher->deleteLater();
        done(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([work]() mutable -> R {
        try {
            return work();
        } catch (const std::exception& e) {
            Log::error("async", QString::fromLocal8Bit(e.what()));
        }
        return R{};
    }));
}

} // namespace titan
