#include "sampler.h"
#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>
#include <algorithm>
#include <chrono>
#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
QByteArray smallFile(int dir, const char *name) {
    const int fd = openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return {};
    char buf[4096];
    ssize_t n;
    do { n = ::read(fd, buf, sizeof buf); } while (n < 0 && errno == EINTR);
    close(fd);
    return n > 0 ? QByteArray(buf, n) : QByteArray();
}
QByteArray file(const QByteArray &path) {
    QFile f(QString::fromLocal8Bit(path));
    return f.open(QIODevice::ReadOnly) ? f.read(16384) : QByteArray();
}
qint64 field(const QByteArray &data, const QByteArray &name) {
    const auto i = data.startsWith(name + ':') ? 0 : data.indexOf('\n' + name + ':') + 1;
    if (!i && !data.startsWith(name + ':')) return -1;
    QByteArrayView rest = QByteArrayView(data).sliced(i + name.size() + 1).trimmed();
    const auto end = rest.indexOf('\n');
    if (end >= 0) rest = rest.first(end);
    bool ok = false;
    auto number = rest.first(rest.indexOf(' ') < 0 ? rest.size() : rest.indexOf(' ')).toLongLong(&ok);
    return ok && number >= 0 ? number : -1;
}
double rate(qint64 n, qint64 old, double dt) {
    return dt > 0 && old >= 0 && n >= old ? (n - old) / dt : -1;
}
void memorySummary(const QByteArray &root, Snapshot &s) {
    const auto mi = file(root + "/meminfo");
    auto bytes = [&mi](const char *key) {
        auto value = field(mi, key);
        return value < 0 ? -1LL : value * 1024LL;
    };
    const auto total = bytes("MemTotal"), avail = bytes("MemAvailable");
    const auto swap = bytes("SwapTotal"), free = bytes("SwapFree");
    const auto cached = bytes("Cached"), reclaim = bytes("SReclaimable"), shared = bytes("Shmem");
    s.summary["physical"] = total;
    s.summary["used"] = avail >= 0 && total >= avail ? total - avail : -1;
    s.summary["cached"] = cached < 0 || shared < 0 || reclaim < 0 ? -1 : std::max(0LL, cached + reclaim - shared);
    s.summary["swap"] = free >= 0 && swap >= free ? swap - free : -1;
    s.summary["anonymous"] = bytes("AnonPages");
    s.summary["slab"] = bytes("Slab");
    s.summary["shmem"] = shared;
    const auto pressure = file(root + "/pressure/memory");
    if (pressure.startsWith("some avg10=")) {
        bool ok = false;
        const double psi = pressure.split(' ').value(1).mid(6).toDouble(&ok);
        if (ok && psi >= 0 && psi <= 100) s.lower = psi;
    }
    s.summary["pressure"] = s.lower;
}
}
Sampler::Sampler(QByteArray path, QByteArray sysPath)
    : root(std::move(path)), sys(std::move(sysPath)), hz(sysconf(_SC_CLK_TCK)), pageSize(sysconf(_SC_PAGESIZE)) {}

QString Sampler::owner(uint uid) {
    const auto it = owners.constFind(uid);
    if (it != owners.cend()) return it.value();
    // Do not ask network-backed name services about other users.
    QString value = QString::number(uid);
    if (!uid) value = "root";
    else if (uid == geteuid()) {
        char buffer[8192]; passwd p{}, *entry = nullptr;
        if (getpwuid_r(uid, &p, buffer, sizeof buffer, &entry) == 0 && entry)
            value = QString::fromLocal8Bit(p.pw_name);
    }
    owners.insert(uid, value);
    return value;
}

bool Sampler::parseStat(QByteArrayView in, Process &p, long pageSize) {
    const auto a = in.indexOf('('), b = in.lastIndexOf(')');
    if (a < 1 || b <= a || b + 2 >= in.size()) return false;
    bool ok;
    p.pid = in.first(a).trimmed().toInt(&ok);
    if (!ok || p.pid <= 0) return false;
    p.name = QString::fromUtf8(in.sliced(a + 1, b - a - 1)).simplified();
    // Field 3 (state) follows the final ')'. A Linux comm may itself contain ')'.
    std::array<QByteArrayView,22> f;
    auto rest = in.sliced(b+2).trimmed();
    for (auto &part : f) {
        if (rest.isEmpty()) return false;
        const auto end = rest.indexOf(' ');
        part = end < 0 ? rest : rest.first(end);
        rest = end < 0 ? QByteArrayView() : rest.sliced(end+1);
    }
    if (f[0].size() != 1) return false;
    p.state = f[0][0];
    p.start = f[19].toULongLong(&ok); if (!ok) return false;
    const auto user = f[11].toULongLong(&ok); if (!ok) return false;
    const auto kernel = f[12].toULongLong(&ok); if (!ok) return false;
    p.ticks = user + kernel;
    p.nice = f[16].toInt(&ok); if (!ok) return false;
    p.threads = f[17].toInt(&ok); if (!ok || p.threads < 0) return false;
    p.virtualSize = f[20].toLongLong(&ok); if (!ok) return false;
    const qint64 pages = f[21].toLongLong(&ok);
    if (!ok || pageSize <= 0 || pages < 0 || pages > INT64_MAX / pageSize) return false;
    p.resident = pages * pageSize;
    return true;
}

Snapshot Sampler::take(int page, qint64 nowNs, bool verifyOwner) {
    QElapsedTimer elapsed; elapsed.start();
    Snapshot s; s.page = page;
    using namespace std::chrono;
    const auto now = nowNs > 0 ? nowNs : duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    if (page == Network) {
        traffic(s, now);
        lastPage = page;
        s.elapsedUs = elapsed.nsecsElapsed()/1000;
        return s;
    }
    if (page == Disk) traffic(s, now);
    if (page == Energy) power(s, now);
    DIR *dir = opendir(root.constData());
    if (!dir || hz <= 0 || pageSize <= 0) {
        if (dir) closedir(dir);
        s.failed = true;
        return s;
    }
    if (page == Cpu || page == Energy) {
        const auto c = file(root + "/stat").split('\n').value(0).simplified().split(' ');
        if (c.size() >= 9 && c[0] == "cpu") {
            const std::array<quint64,3> counts{
                c[1].toULongLong() + c[2].toULongLong(),
                c[3].toULongLong() + c[6].toULongLong() + c[7].toULongLong() + c[8].toULongLong(),
                c[4].toULongLong() + c[5].toULongLong()};
            if ((lastPage == Cpu || lastPage == Energy) && previousCpu[0] &&
                 counts[0] >= previousCpu[0] && counts[1] >= previousCpu[1] && counts[2] >= previousCpu[2]) {
                const auto u = counts[0]-previousCpu[0], k = counts[1]-previousCpu[1], i = counts[2]-previousCpu[2];
                const double sum = double(u) + k + i;
                if (sum > 0) {
                    s.lower = 100.0*u/sum; s.upper = 100.0*k/sum;
                    s.summary = {{"user",s.lower},{"system",s.upper},{"idle",100.0*i/sum}};
                }
            }
            previousCpu = counts;
        } else previousCpu = {};
    } else if (page == Memory) memorySummary(root, s);
    const double dt = (now - lastTime)/1e9;
    QHash<int, Process> current;
    current.reserve(previous.size()); s.rows.reserve(previous.size());
    int threads = 0, readable = 0;
    while (const auto *e = readdir(dir)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        const int fd = openat(dirfd(dir), e->d_name, O_RDONLY | O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0) continue;
        Process p;
        struct stat st{};
        if (!parseStat(smallFile(fd,"stat"),p,pageSize) || fstat(fd,&st) != 0) {
            close(fd); continue;
        }
        p.uid = st.st_uid;
        if(verifyOwner){
            const auto status=smallFile(fd,"status");
            for(const auto &line:status.split('\n')){
                if(!line.startsWith("Uid:"))continue;
                const auto ids=line.mid(4).simplified().split(' ');
                bool ok=false;const auto effective=ids.value(1).toUInt(&ok);
                if(ok && ids.size()==4){p.uid=effective;p.userConfirmed=true;}
                break;
            }
        }
        const auto old = previous.constFind(p.pid);
        const bool same = old != previous.cend() && old->start == p.start;
        p.key = same ? old->key : QString::number(p.pid) + ':' + QString::number(p.start);
        p.icon = same && old->name == p.name ? old->icon : iconFor(p.name);
        p.owner = same && old->uid == p.uid ? old->owner : owner(p.uid);
        p.seconds = double(p.ticks) / hz;
        if (same && p.ticks >= old->ticks && dt > 0 && lastPage != Network)
            p.cpu = (p.ticks - old->ticks) * 100.0 / (dt * hz);
        if (page == Memory) {
            bool ok;
            auto pages = smallFile(fd, "statm").simplified().split(' ').value(2).toLongLong(&ok);
            if (ok && pages >= 0 && pages <= INT64_MAX / pageSize) p.shared = pages * pageSize;
        } else if (page == Disk) {
            const auto io = smallFile(fd,"io");
            p.read = field(io,"read_bytes"); p.written = field(io,"write_bytes");
            if (p.read >= 0 && p.written >= 0) {
                ++readable;
                if (same && lastPage == Disk) {
                    p.inRate = rate(p.read,old->read,dt);
                    p.outRate = rate(p.written,old->written,dt);
                }
            }
        }
        close(fd);
        threads += p.threads;
        current.insert(p.pid,p); s.rows.append(p);
    }
    closedir(dir);
    previous.swap(current); lastTime = now; lastPage = page;
    if (page == Disk) s.summary["readable"] = readable;
    s.summary["threads"] = threads;
    s.summary["count"] = s.rows.size();
    s.elapsedUs = elapsed.nsecsElapsed()/1000;
    return s;
}
