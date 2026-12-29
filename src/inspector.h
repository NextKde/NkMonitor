#pragma once

#include "monitor.h"
#include <QFutureWatcher>
#include <QObject>
#include <memory>

// The only identity accepted by the UI is the current model selection.
// Each inspector owns a short-lived, pinned handle and one confirmation.
class Inspector final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(QString reason READ reason NOTIFY changed)
    Q_PROPERTY(bool permitted READ permitted NOTIFY changed)
    Q_PROPERTY(bool sending READ sending NOTIFY changed)
public:
    explicit Inspector(Monitor &model);
    Q_INVOKABLE bool open(bool requestQuit=false);
    Q_INVOKABLE void ask(bool force);
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void dismiss();
    QVariantMap values() const {return fields;}
    QString mode() const {return screen;}
    QString reason() const {return message;}
    bool permitted() const;
    bool sending() const {return inFlight;}
    int reads() const {return lookups;}
signals:
    void changed();
private:
    struct Target;
    struct Check {
        Process process;
        QString path, reason;
        std::shared_ptr<Target> handle;
        qint64 epoch=-1;
    };
    static Check inspect(const Process &,bool demo,std::shared_ptr<Target> handle);
    static QString deliver(const std::shared_ptr<Target> &,const Process &,bool force);
    void refresh();
    void invalidate();
    void present(const Check &);
    Monitor &monitor;
    std::shared_ptr<Target> target;
    Process bound;
    QVariantMap fields;
    QString screen, message;
    quint64 revision=0;
    int lookups=0;
    bool allowed=false, loading=false, inFlight=false;
};
