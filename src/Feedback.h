// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>
#include "Version.h"

// Safe default feedback formatter for Spectral Temper.
// Zero secrets in the plug-in, zero background network activity: builds the
// exact plain-text / Markdown report the user previews in the Feedback panel
// and either copies to the clipboard or opens as a prefilled GitHub issue URL.
namespace sfs {

inline const juce::String feedbackIssueBase =
    "https://github.com/Babinci/spectral-temper/issues/new";
constexpr int kFeedbackMaxUrlChars = 6000;

struct FeedbackDraft {
    juce::String version;
    juce::String format;
    juce::String os;
    juce::String host;
    int sampleRate = 0;
    int blockSize = 0;
    juce::String engineMode;
    juce::String happened;
    juce::String expected;
    juce::String email;
    juce::String pointLayout;
    bool includePoints = false;
};

// RFC 3986 percent-encoding of UTF-8 bytes so query parameters survive every
// browser and desktop URL launcher without spaces, newlines or ambiguous '+'.
inline juce::String percentEncode(const juce::String& text) {
    static constexpr char hex[] = "0123456789ABCDEF";
    const auto utf8 = text.toRawUTF8();
    const size_t len = std::strlen(utf8);
    juce::String out;
    out.preallocateBytes(len * 2 + 16);
    for (size_t i = 0; i < len; ++i) {
        const auto c = static_cast<unsigned char>(utf8[i]);
        const bool unreserved = (c >= 'A' && c <= 'Z')
                             || (c >= 'a' && c <= 'z')
                             || (c >= '0' && c <= '9')
                             || c == '-' || c == '_' || c == '.' || c == '~';
        if (unreserved) {
            out += static_cast<char>(c);
        } else {
            char buf[4] = {'%', hex[(c >> 4) & 0xf], hex[c & 0xf], '\0'};
            out += buf;
        }
    }
    return out;
}

inline juce::String buildFeedbackTitle(const FeedbackDraft& d) {
    auto line = d.happened.trim().upToFirstOccurrenceOf("\n", false, false).trim();
    if (line.length() > 72) line = line.substring(0, 69).trimEnd() + "...";
    if (line.isNotEmpty()) return "[Feedback] " + line;
    return "[Feedback] " + product + " " + (d.version.isNotEmpty() ? d.version : juce::String("report"));
}

inline juce::String buildFeedbackBody(const FeedbackDraft& d) {
    juce::String out;
    const auto happened = d.happened.trim();
    const auto expected = d.expected.trim();
    const auto email = d.email.trim();

    out << "### What happened\n"
        << (happened.isNotEmpty() ? happened : juce::String("_Not filled in_")) << "\n\n"
        << "### What I expected\n"
        << (expected.isNotEmpty() ? expected : juce::String("_Not filled in_")) << "\n\n";

    if (email.isNotEmpty())
        out << "### Contact (optional)\n" << email << "\n\n";

    out << "### Environment\n"
        << "- **Version:** " << (d.version.isNotEmpty() ? d.version : juce::String("unknown"));
    if (d.format.isNotEmpty()) out << " (" << d.format << ")";
    if (d.engineMode.isNotEmpty()) out << ", " << d.engineMode;
    out << "\n"
        << "- **OS:** " << (d.os.isNotEmpty() ? d.os : juce::String("unknown")) << "\n"
        << "- **Host:** " << (d.host.isNotEmpty() ? d.host : juce::String("unknown")) << "\n"
        << "- **Audio:** " << d.sampleRate << " Hz / " << d.blockSize << " samples\n";

    if (d.includePoints) {
        const auto pts = d.pointLayout.trim();
        out << "\n### Point layout\n```text\n"
            << (pts.isNotEmpty() ? pts : juce::String("No active points"))
            << "\n```\n";
    }
    return out;
}

inline juce::String buildFeedbackIssueUrl(const FeedbackDraft& d, bool* truncated = nullptr) {
    if (truncated) *truncated = false;
    const juce::String prefix = feedbackIssueBase
        + "?template=feedback.md&title=" + percentEncode(buildFeedbackTitle(d))
        + "&body=";
    const juce::String body = buildFeedbackBody(d);
    const juce::String full = prefix + percentEncode(body);
    if (full.length() <= kFeedbackMaxUrlChars) return full;

    if (truncated) *truncated = true;
    const juce::String note =
        "\n\n_(Shortened for browser URL limit. Use Copy to clipboard in Spectral Temper for the full report.)_";
    const juce::String encNote = percentEncode(note);
    const int budget = juce::jmax(0, kFeedbackMaxUrlChars - prefix.length() - encNote.length());
    // Binary search on character count so we never split a UTF-8 sequence or percent-escape.
    int lo = 0, hi = body.length();
    while (lo < hi) {
        const int mid = lo + (hi - lo + 1) / 2;
        if (percentEncode(body.substring(0, mid)).length() <= budget) lo = mid;
        else hi = mid - 1;
    }
    return prefix + percentEncode(body.substring(0, lo).trimEnd()) + encNote;
}

}  // namespace sfs
