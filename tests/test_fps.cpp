// Prueft die ETW-Messung gegen ein eigenes Direct3D-11-Fenster mit bekannter Bildzahl.
#include "titan/monitoring/FpsMonitor.h"
#include "titan/benchmark/PerformanceAnalyzer.h"
#include <QtTest>
#include <d3d11.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
using namespace titan;

class TestFps : public QObject {
    Q_OBJECT
private slots:
    void countsPresents() {
        FpsMonitor m;
        const auto st = m.start();
        if (st == FpsMonitor::Status::AccessDenied) QSKIP("ETW braucht Adminrechte. Test als Administrator wiederholen.");
        qInfo().noquote() << m.statusText();
        QCOMPARE(st, FpsMonitor::Status::Running);
        m.setTarget(GetCurrentProcessId());
        const HWND w = CreateWindowW(L"STATIC", L"TitanFpsTest", WS_OVERLAPPEDWINDOW, 0, 0, 320, 200, nullptr, nullptr, nullptr, nullptr);
        DXGI_SWAP_CHAIN_DESC d{};
        d.BufferCount = 2; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.OutputWindow = w; d.SampleDesc.Count = 1; d.Windowed = TRUE; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<IDXGISwapChain> chain;
        ComPtr<ID3D11Device> dev;
        QVERIFY(SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &chain, &dev, nullptr, nullptr)));
        QTest::qWait(500);
        m.takeFrames();
        QElapsedTimer t;
        t.start();
        for (int i = 0; i < 100; ++i) { chain->Present(0, 0); chain->Present(0, DXGI_PRESENT_TEST); Sleep(20); }
        const double real = double(t.nsecsElapsed()) / 1e6 / 100;
        QTest::qWait(2500);
        const auto s = computeFrameStats(m.takeFrames());
        qInfo() << "Bilder" << s.frames << "Frametime" << s.avgMs << "ms, erwartet" << real;
        QVERIFY(s.frames >= 98 && s.frames <= 100);
        QVERIFY(qAbs(s.avgMs - real) < real * 0.05);
        DestroyWindow(w);
    }
};
QTEST_GUILESS_MAIN(TestFps)
#include "test_fps.moc"
