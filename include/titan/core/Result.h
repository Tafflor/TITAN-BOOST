#pragma once
#include "titan/core/Language.h"
#include <QString>
#include <utility>

namespace titan {

struct Result {
    enum class Code { Ok, Failed, AccessDenied, NotFound, Conflict, Gone, NotAllowed };
    Code code = Code::Ok;
    QString message;

    explicit operator bool() const { return code == Code::Ok; }
    static Result success() { return {}; }
    static Result fail(QString msg, Code c = Code::Failed) { return {c, std::move(msg)}; }
};

template <class T>
struct ValueResult {
    Result result;
    T value{};

    ValueResult() : result(Result::fail(tx("Interner Fehler. Details stehen im Protokoll."))) {}
    ValueResult(T v) : value(std::move(v)) {}
    ValueResult(Result r) : result(std::move(r)) {}
    explicit operator bool() const { return static_cast<bool>(result); }
};

} // namespace titan
