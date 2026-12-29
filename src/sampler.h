#pragma once
#include <QHash>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <array>
#include <sys/types.h>

enum Page { Cpu, Memory, Energy, Disk, Network };
struct Process {
    int pid = 0, threads = 0, nice = 0;
    uint uid = 0;
    bool userConfirmed=false;
    quint64 start = 0, ticks = 0;
    QString name, owner, key, icon;
    char state = '?';
    qint64 resident = -1, virtualSize = -1, shared = -1;
    qint64 read = -1, written = -1, rxPackets = -1, txPackets = -1;
    double eventsIn = -1, eventsOut = -1;
    double cpu = -1, seconds = 0, inRate = -1, outRate = -1;
    bool operator==(const Process &) const = default;
};
struct Snapshot {
    int page = Cpu;
    QList<Process> rows;
    QList<Process> devices; // Unfiltered counters used by the single-source footer.
    QVariantMap summary;
    double lower = -1, upper = -1;
    int elapsedUs = 0;
    bool failed = false;
};
Snapshot example(int page, int frame);
QString iconFor(const QString &name);
class Sampler {
public:
    explicit Sampler(QByteArray root = "/proc", QByteArray sysRoot = "/sys");
    Snapshot take(int page, qint64 nowNs = 0, bool verifyOwner=false);
    static bool parseStat(QByteArrayView input, Process &out, long pageSize);
private:
    QByteArray root, sys;
    const long hz, pageSize;
    QHash<int, Process> previous;
    QHash<QString, Process> previousDevices;
    QString powerPath;
    qint64 previousEnergy=-1, energyStamp=0;
    QHash<uint, QString> owners;
    std::array<quint64, 3> previousCpu{};
    qint64 lastTime = 0, deviceStamp = 0;
    int lastPage = -1;
    QString owner(uint uid);
    void traffic(Snapshot &, qint64 now);
    void power(Snapshot &, qint64 now);
};
