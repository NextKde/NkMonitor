#pragma once

#include "sampler.h"

// The optional host companion exposes one bounded operation over a private
// AF_UNIX socket. No command, path, PID or signal can be supplied by a client.
namespace Reader {
constexpr int MaxPayload=16*1024*1024;
constexpr int MaxRows=65536;
constexpr int MaxDevices=4096;
constexpr int TimeoutMs=2400;
QByteArray endpoint(bool create=false);
QByteArray encode(const Snapshot &s);
bool decode(const QByteArray &wire, int expectedPage, Snapshot &s);
Snapshot sample(int page, bool verifyOwner);
int serve(int idleSeconds);
}
