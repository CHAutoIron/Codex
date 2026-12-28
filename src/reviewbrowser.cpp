#include "reviewbrowser.h"
#include "oa.h"
#include <QtWidgets>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wrl/client.h>
#include <WebView2.h>

namespace {
using Microsoft::WRL::ComPtr;

// The Windows SDK's WRL Callback helper is unavailable in MinGW. Use the same
// COM lifetime and explicit public interface IDs with both Windows toolchains.
template <typename Interface, typename A, typename B> class Handler final : public Interface {
    std::atomic<ULONG> refs{1};
    GUID iid;
    std::function<void(A, B)> call;

  public:
    Handler(const char *id, std::function<void(A, B)> fn) : iid(QUuid(id)), call(std::move(fn)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (id != IID_IUnknown && id != iid)
            return E_NOINTERFACE;
        *result = static_cast<Interface *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++refs;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto n = --refs;
        if (!n)
            delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(A a, B b) override {
        call(a, b);
        return S_OK;
    }
};

template <typename I, typename A, typename B> ComPtr<I> handler(const char *id, std::function<void(A, B)> fn) {
    ComPtr<I> result;
    result.Attach(new Handler<I, A, B>(id, std::move(fn)));
    return result;
}

template <class T> QUrl uri(T *args) {
    LPWSTR text = nullptr;
    if (!args || FAILED(args->get_Uri(&text)))
        return {};
    auto url = QUrl(QString::fromWCharArray(text), QUrl::StrictMode);
    CoTaskMemFree(text);
    return url;
}

class Browser final : public QWidget {
    ReviewPage page;
    ComPtr<ICoreWebView2Environment10> env;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2_2> web;
    ComPtr<ICoreWebView2CookieManager> jar;
    QLabel *status;

    void failed() {
        hide();
        status->setText("无法启动内置网页。请检查 Microsoft Edge WebView2 运行时，Windows 7 SP1 需使用 109 版。"
                        "也可在系统浏览器中打开，届时可能需要登录 OA。");
        window()->resize(720, 150);
    }
    HWND handle() {
        return reinterpret_cast<HWND>(winId());
    }
    void bounds() {
        RECT rect{};
        if (controller && GetClientRect(handle(), &rect))
            controller->put_Bounds(rect);
    }
    void resizeEvent(QResizeEvent *) override {
        bounds();
    }
    bool setSession() {
        if (FAILED(web->get_CookieManager(&jar)) || FAILED(jar->DeleteAllCookies()))
            return false;
        for (const auto &source : std::as_const(page.cookies)) {
            ComPtr<ICoreWebView2Cookie> cookie;
            const auto path = source.path().isEmpty() ? QString("/") : source.path();
            // Never widen a cookie to a parent domain or persist its expiry on disk.
            if (FAILED(jar->CreateCookie(QString::fromLatin1(source.name()).toStdWString().c_str(),
                                         QString::fromLatin1(source.value()).toStdWString().c_str(),
                                         page.url.host().toStdWString().c_str(), path.toStdWString().c_str(),
                                         &cookie)) ||
                FAILED(cookie->put_IsHttpOnly(source.isHttpOnly())) ||
                FAILED(cookie->put_IsSecure(source.isSecure())) || FAILED(jar->AddOrUpdateCookie(cookie.Get())))
                return false;
        }
        page.cookies.clear();
        return true;
    }
    bool restrictSite() {
        QPointer<Browser> self(this);
        EventRegistrationToken token{};
        auto navigation = handler<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2 *,
                                  ICoreWebView2NavigationStartingEventArgs *>(
            "9adbe429-f36d-432b-9ddc-f8881fbd76e3", [self](auto, auto args) {
                if (!self || !self->page.allows(uri(args)))
                    args->put_Cancel(TRUE);
            });
        auto popup = handler<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2 *,
                             ICoreWebView2NewWindowRequestedEventArgs *>(
            "d4c185fe-c81c-4989-97af-2d3fa7ab5651", [self](auto, auto args) {
                args->put_Handled(TRUE);
                auto url = uri(args);
                if (self && self->page.allows(url))
                    QTimer::singleShot(0, self, [self, url] { self->navigate(url); });
            });
        auto request = handler<ICoreWebView2WebResourceRequestedEventHandler, ICoreWebView2 *,
                               ICoreWebView2WebResourceRequestedEventArgs *>(
            "ab00b74c-15f1-4646-80e8-e76341d25d71", [self](auto, auto args) {
                ComPtr<ICoreWebView2WebResourceRequest> item;
                if (!self || FAILED(args->get_Request(&item)))
                    return;
                const auto url = uri(item.Get());
                if (self->page.allows(url) || url.scheme() == "data" || url.scheme() == "blob")
                    return;
                ComPtr<ICoreWebView2WebResourceResponse> blocked;
                if (SUCCEEDED(self->env->CreateWebResourceResponse(nullptr, 403, L"Forbidden", L"", &blocked)))
                    args->put_Response(blocked.Get());
            });
        auto completed = handler<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2 *,
                                 ICoreWebView2NavigationCompletedEventArgs *>(
            "d33a35bf-1c49-4f98-93ab-006e0533fe1c", [self](auto, auto args) {
                BOOL ok = FALSE;
                if (self && SUCCEEDED(args->get_IsSuccess(&ok)))
                    self->status->setText(ok ? "当前 OA 会话 · 关闭窗口即结束本次网页会话"
                                             : "评审网页未加载成功，请检查 OA 网络与访问权限。");
            });
        return SUCCEEDED(web->add_NavigationCompleted(completed.Get(), &token)) &&
               SUCCEEDED(web->add_NavigationStarting(navigation.Get(), &token)) &&
               SUCCEEDED(web->add_FrameNavigationStarting(navigation.Get(), &token)) &&
               SUCCEEDED(web->add_NewWindowRequested(popup.Get(), &token)) &&
               SUCCEEDED(web->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL)) &&
               SUCCEEDED(web->add_WebResourceRequested(request.Get(), &token));
    }
    void navigate(const QUrl &url) {
        if (!web || !page.allows(url) ||
            FAILED(web->Navigate(url.toString(QUrl::FullyEncoded).toStdWString().c_str())))
            failed();
    }
    bool init(ICoreWebView2Controller *created) {
        controller = created;
        ComPtr<ICoreWebView2> base;
        const GUID webId = QUuid("9e8f0cf8-e670-4b5e-b2bc-73e061e3184c");
        if (FAILED(controller->get_CoreWebView2(&base)) ||
            FAILED(base->QueryInterface(webId, reinterpret_cast<void **>(web.GetAddressOf()))) ||
            !restrictSite() || !setSession())
            return false;
        bounds();
        controller->put_IsVisible(TRUE);
        navigate(page.url);
        return true;
    }
    bool create(ICoreWebView2Environment *environment) {
        const GUID envId = QUuid("ee0eb9df-6f12-46ce-b53f-3f47b9c928e0");
        ComPtr<ICoreWebView2ControllerOptions> options;
        const auto profile = QString("AIOA-%1").arg(QCoreApplication::applicationPid());
        if (FAILED(environment->QueryInterface(envId, reinterpret_cast<void **>(env.GetAddressOf()))) ||
            FAILED(env->CreateCoreWebView2ControllerOptions(&options)) ||
            FAILED(options->put_ProfileName(profile.toStdWString().c_str())) ||
            FAILED(options->put_IsInPrivateModeEnabled(TRUE)))
            return false;
        auto done = handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT,
                            ICoreWebView2Controller *>(
            "6c4819f3-c9b7-4260-8127-c9f5bde7f68c", [self = QPointer<Browser>(this)](HRESULT hr, auto created) {
                if (!self) {
                    if (created)
                        created->Close();
                } else if (FAILED(hr) || !created || !self->init(created))
                    self->failed();
            });
        return SUCCEEDED(env->CreateCoreWebView2ControllerWithOptions(handle(), options.Get(), done.Get()));
    }

  public:
    Browser(QWidget *parent, const ReviewPage &p, QLabel *label) : QWidget(parent), page(p), status(label) {
        setAttribute(Qt::WA_NativeWindow);
    }
    ~Browser() override {
        if (jar)
            jar->DeleteAllCookies();
        if (controller)
            controller->Close();
    }
    void start() {
        static QLibrary loader(QCoreApplication::applicationDirPath() + "/WebView2Loader.dll");
        auto createEnv = reinterpret_cast<decltype(&CreateCoreWebView2EnvironmentWithOptions)>(
            loader.resolve("CreateCoreWebView2EnvironmentWithOptions"));
        auto root = QDir::toNativeSeparators(
            QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/ReviewWebView");
        auto done = handler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT,
                            ICoreWebView2Environment *>(
            "4e8a3389-c9d8-4bd2-b6b5-124fee6cc14d", [self = QPointer<Browser>(this)](HRESULT hr, auto created) {
                if (self && (FAILED(hr) || !created || !self->create(created)))
                    self->failed();
            });
        if (!createEnv || FAILED(createEnv(nullptr, root.toStdWString().c_str(), nullptr, done.Get())))
            failed();
    }
};
} // namespace
#endif

void showReviewBrowser(QWidget *parent, const QString &mark, const ReviewPage &page) {
#ifdef Q_OS_WIN
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    auto cleanup = qScopeGuard([apartment] {
        if (SUCCEEDED(apartment))
            CoUninitialize();
    });
#endif
    QDialog dialog(parent);
    dialog.setObjectName("reviewBrowser");
    dialog.setWindowTitle("OA 评审 · " + mark);
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint);
    dialog.resize(QSize(1210, 830).boundedTo(parent->screen()->availableGeometry().size() - QSize(36, 72)));
    auto layout = new QVBoxLayout(&dialog);
    auto row = new QHBoxLayout;
    auto status = new QLabel("正在打开 OA 评审网页…");
    status->setWordWrap(true);
    row->addWidget(status, 1);
    auto external = new QPushButton("用系统浏览器打开");
    external->setToolTip("仅打开评审网址，系统浏览器需要自己的登录会话");
    QObject::connect(external, &QPushButton::clicked, &dialog,
                     [url = page.url] { QDesktopServices::openUrl(url); });
    row->addWidget(external);
    auto close = new QPushButton("关闭");
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    row->addWidget(close);
    layout->addLayout(row);
#ifdef Q_OS_WIN
    auto browser = new Browser(&dialog, page, status);
    layout->addWidget(browser, 1);
    QTimer::singleShot(0, browser, &Browser::start);
#else
    status->setText("内置 OA 网页仅支持 Windows，系统浏览器使用自己的登录会话。");
    dialog.resize(600, 116);
#endif
    dialog.exec();
}
