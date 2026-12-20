#pragma once
#include <QThread>
#include <QTimer>
#include <functional>
#include <memory>

// A blocked SMB read can outlive its window. Tasks own their data and never capture widgets.
// Completion and timeout handlers are delivered only on the object's original thread.
class BackgroundRead final : public QObject {
    QThread *active = nullptr;
    QTimer timeout;

  public:
    BackgroundRead() {
        timeout.setSingleShot(true);
    }
    ~BackgroundRead() override {
        cancel();
    }
    bool busy() const {
        return active != nullptr;
    }
    void cancel() {
        timeout.stop();
        if (active) {
            active->requestInterruption();
            active = nullptr;
        }
    }
    void start(std::function<void()> read, std::function<void(QString)> done, std::function<void()> slow = {}) {
        Q_ASSERT(!busy());
        auto error = std::make_shared<QString>();
        auto job = QThread::create([read = std::move(read), error] {
            try {
                if (!QThread::currentThread()->isInterruptionRequested())
                    read();
            } catch (const QString &text) {
                *error = text;
            } catch (const std::exception &) {
                *error = "无法读取数据，请检查工作目录和可用内存。";
            }
        });
        active = job;
        connect(
            job, &QThread::finished, this,
            [this, job, error, done = std::move(done)] {
                if (active != job)
                    return;
                timeout.stop();
                active = nullptr;
                done(*error);
            },
            Qt::QueuedConnection);
        connect(job, &QThread::finished, job, &QObject::deleteLater);
        timeout.disconnect(this);
        if (slow) {
            connect(&timeout, &QTimer::timeout, this, std::move(slow));
            timeout.start(5000);
        }
        job->start();
    }
};
