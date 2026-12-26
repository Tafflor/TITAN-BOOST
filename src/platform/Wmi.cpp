#include "titan/platform/Wmi.h"
#include "titan/core/Logger.h"
#include "titan/platform/WinUtil.h"
#include <comdef.h>
#include <wbemidl.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace titan::win {
namespace {
QVariant toVariant(const VARIANT& v) {
    switch (v.vt) {
    case VT_BSTR: return QString::fromWCharArray(v.bstrVal).trimmed();
    case VT_I4: return qint32(v.lVal);
    case VT_UI4: return quint32(v.ulVal);
    case VT_I2: return v.iVal;
    case VT_UI1: return v.bVal;
    case VT_BOOL: return v.boolVal != VARIANT_FALSE;
    case VT_R4: return v.fltVal;
    case VT_R8: return v.dblVal;
    default: return {};
    }
}
}

QList<QVariantMap> wmiQuery(const QString& ns, const QString& wql, const QStringList& fields) {
    QList<QVariantMap> rows;
    ComScope com;
    ComPtr<IWbemLocator> locator;
    HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator));
    if (FAILED(hr)) { Log::warn("wmi", errorText(DWORD(hr))); return rows; }
    ComPtr<IWbemServices> svc;
    hr = locator->ConnectServer(_bstr_t(w(ns)), nullptr, nullptr, nullptr, WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr, &svc);
    if (FAILED(hr)) { Log::warn("wmi", ns + ": " + errorText(DWORD(hr))); return rows; }
    CoSetProxyBlanket(svc.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                      RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    ComPtr<IEnumWbemClassObject> en;
    hr = svc->ExecQuery(_bstr_t(L"WQL"), _bstr_t(w(wql)), WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en);
    if (FAILED(hr)) { Log::warn("wmi", wql + ": " + errorText(DWORD(hr))); return rows; }
    for (;;) {
        ComPtr<IWbemClassObject> obj;
        ULONG n = 0;
        if (en->Next(8000, 1, &obj, &n) != WBEM_S_NO_ERROR || !n) break;
        QVariantMap row;
        for (const auto& f : fields) {
            VARIANT v;
            VariantInit(&v);
            if (SUCCEEDED(obj->Get(w(f), 0, &v, nullptr, nullptr))) row.insert(f, toVariant(v));
            VariantClear(&v);
        }
        rows << row;
    }
    return rows;
}
} // namespace titan::win
