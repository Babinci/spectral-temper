// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <climits>
#include <optional>

namespace sfs {

#ifndef SFS_PRODUCT
#define SFS_PRODUCT "Spectral Temper"
#endif
inline const juce::String product = SFS_PRODUCT;   // also the name of the settings folder

// 1.0.0-beta.5, 1.0.0, or a build from main: 1.0.0-beta.5+main.123 (123 = commits
// on main). SemVer ignores build metadata, so this order is our own: a main build
// sorts after its base version and before the next one, a tag counts as main.0.
struct Version {
    std::array<int,5> parts{};  // major, minor, patch, beta (INT_MAX if final), main build (0 if tagged)
    juce::String text;

    static std::optional<Version> parse(juce::String s) {
        s = s.trim();
        if (s.startsWithChar('v')) s = s.substring(1);
        int build = 0;
        if (s.contains("+")) {
            const auto meta = s.fromFirstOccurrenceOf("+", false, false);
            if (!meta.startsWith("main.") || meta.length() < 6 || meta.length() > 12
                || !meta.substring(5).containsOnly("0123456789")) return std::nullopt;
            build = meta.substring(5).getIntValue();
            s = s.upToFirstOccurrenceOf("+", false, false);
        }
        const bool beta = s.contains("-beta.");
        auto fields = juce::StringArray::fromTokens(s.replace("-beta.", "."), ".", "");
        if (fields.size() != (beta ? 4 : 3)) return std::nullopt;
        Version v;
        v.parts[3] = INT_MAX;
        for (int i = 0; i < fields.size(); ++i) {
            if (fields[i].isEmpty() || fields[i].length() > 5 || !fields[i].containsOnly("0123456789"))
                return std::nullopt;
            v.parts[(size_t)i] = fields[i].getIntValue();
        }
        v.parts[4] = build;
        v.text = s + (build ? "+main." + juce::String(build) : juce::String());
        return v;
    }
    bool operator<(const Version& o) const { return parts < o.parts; }
};

}  // namespace sfs
