#pragma once
#include "sampler.h"
#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QTimer>
#include <QSet>
#include <memory>

// The table renders ranks, while the process model owns persistent identities.
// Sorting can therefore change the contents of a rank without throwing away
// a ListView delegate, moving its viewport or breaking a persistent PID index.
class Monitor;
class RankModel final : public QAbstractListModel {
public:
    explicit RankModel(Monitor *parent);
    void invalidateCache(){formatted.clear();}
    int rowCount(const QModelIndex &parent = {}) const override {return parent.isValid()?0:frame.size();}
    QHash<int,QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &,int role) const override;
    void publish(const QList<Process> &rows, int page, bool retranslate=false);
private:
    Monitor *source;
    QList<Process> frame;
    struct Formatted { Process row; QStringList cells; };
    mutable QHash<QString,Formatted> formatted;
    int current=Cpu;
};

class Monitor final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* ranks READ ranks CONSTANT)
    Q_PROPERTY(QStringList sources READ sources NOTIFY sourcesChanged)
    Q_PROPERTY(int page READ page NOTIFY pageChanged)
    Q_PROPERTY(int sortColumn READ sortColumn NOTIFY sortingChanged)
    Q_PROPERTY(bool descending READ descending NOTIFY sortingChanged)
    Q_PROPERTY(QString selected READ selected NOTIFY selectionChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countUpdated)
    Q_PROPERTY(int interval READ interval NOTIFY settingsChanged)
    Q_PROPERTY(bool mine READ mine NOTIFY settingsChanged)
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(bool sandboxed READ sandboxed CONSTANT)
    Q_PROPERTY(bool hostReader READ hostReader NOTIFY settingsChanged)
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY settingsChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY settingsChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY updated)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY summaryChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY updated)
    Q_PROPERTY(bool chinese READ chinese NOTIFY languageChanged)
public:
    enum Role { Key = Qt::UserRole+1, Cells, Icon };
    QAbstractItemModel *ranks(){return &view;}
    explicit Monitor(bool demoMode, bool zh, bool useHost=false, QObject *parent=nullptr);
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid()?0:rows.size(); }
    QHash<int,QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &, int) const override;
    int page() const { return current; }
    int interval() const { return seconds; }
    int sortColumn() const { return column; }
    bool descending() const { return desc; }
    bool demo() const { return simulated; }
    bool sandboxed() const { return restricted; }
    bool hostReader() const { return useReader; }
    bool readOnly() const { return !simulated && (restricted || useReader); }
    Q_INVOKABLE void setHostReader(bool on);
    bool chinese() const { return zh; }
    bool paused() const { return stopped; }
    bool mine() const { return ownOnly; }
    bool failed() const { return error; }
    QString selected() const { return selection; }
    QVariantMap summary() const { return stats; }
    QVariantList history() const { return samples; }
    QStringList sources() const {return names;}
    Q_INVOKABLE void chooseSource(int index);
    Process selectedProcess() const;
    static QString elapsedText(double seconds);
    QString statusText(char code) const;
    void publish(Snapshot s);
    void start(int initial, bool singleFrame=false);
    void reduceFrequency(bool reduced);
    int periodMs() const { return background || (useReader && error) ? 10000 : seconds*1000; }
    Q_INVOKABLE void switchPage(int number);
    Q_INVOKABLE void sortBy(int col);
    Q_INVOKABLE void filter(const QString &text);
    Q_INVOKABLE void select(const QString &id);
    Q_INVOKABLE int step(int direction);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setInterval(int value);
    Q_INVOKABLE void toggleMine();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void toggleLanguage();
    Q_INVOKABLE QStringList details() const;
    Q_INVOKABLE static QString sizeText(double value);
signals:
    void updated();
    void sourcesChanged();
    void sortingChanged();
    void selectionChanged();
    void countUpdated();
    void settingsChanged();
    void summaryChanged();
    void pageChanged();
    void languageChanged();
    void sampled(bool applied);
    void measured(int rows, int scanUs, int applyUs);
private:
    friend class RankModel;
    friend class Inspector;
    void removeFixture(const QString &key);
    QSet<QString> removed;
    QString cell(const Process &, int page, int column) const;
    void reconcile();
    void schedule();
    void addPoint(const Snapshot &);
    void seedChart();
    void setDevices(const QList<Process> &);
    void setTrafficStats(int device);
    QStringList display(const Process &) const;
    bool simulated, zh, stopped=false, ownOnly=false, background=false, pending=false, busy=false, error=false;
    bool restricted=false, useReader=false;
    int seconds=2, column=1, current=0, frame=119;
    bool desc=true, discard=false;
    QString query, selection;
    QList<Process> all, rows, devices;
    // Implicitly shared while unfiltered. Drop it on any new snapshot, sort,
    // scope or page change so clearing the search never revives stale rows.
    QList<Process> fullOrder;
    QList<int> order;
    QStringList names;
    QString diskKey, netKey;
    QVariantMap stats;
    QVariantList samples;
    RankModel view{this};
    QTimer timer;
    QFutureWatcher<Snapshot> watcher;
    std::shared_ptr<Sampler> sampler;
};
