#include "sampler.h"

QString iconFor(const QString &label) {
    const QString n = label.toLower();
    if (n.contains("mail")) return "envelope";
    if (n.contains("music") || n.contains("audio")) return "music_note";
    if (n.contains("photo") || n.contains("image")) return "photo";
    if (n.contains("firefox") || n.contains("web") || n.contains("browser")) return "globe";
    if (n.contains("konsole") || n.contains("terminal")) return "chevron_left_slash_chevron_right";
    if (n.contains("code") || n.contains("creator")) return "hammer";
    if (n.contains("chat") || n.contains("telegram")) return "paperplane";
    if (n.contains("note") || n.contains("kate")) return "doc_text";
    if (n.contains("monitor") || n.contains("wire")) return "waveform";
    if (n.contains("dolphin") || n.contains("file")) return "folder";
    if (n.contains("kwin") || n.contains("plasma")) return "desktopcomputer";
    if (n.contains("network")) return "wifi";
    if (n.contains("settings")) return "gear";
    if (n.contains("pdf") || n.contains("okular")) return "book";
    if (n.contains("calendar")) return "calendar";
    if (n.contains("office")) return "chart_bar";
    return {};
}
