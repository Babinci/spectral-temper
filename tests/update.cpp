// SPDX-License-Identifier: GPL-3.0-or-later
// Update checks. `sfs_update unit` needs no network. The other modes run against
// the local fake release server started by update.py.
#include <juce_core/juce_core.h>
#include "Feedback.h"
#include "Updater.h"
#include "sfs_shell.h"
#include <iostream>
#include <atomic>
#include <thread>
#include <vector>

using namespace sfs;
static int failures = 0;
#define EXPECT(c) do { if (!(c)) { std::cerr << "Failure line " << __LINE__ << ": " #c "\n"; ++failures; } } while (0)

static juce::var release(const char* tag, bool draft, juce::StringArray assets) {
    auto* r = new juce::DynamicObject();
    r->setProperty("tag_name", tag);
    r->setProperty("draft", draft);
    r->setProperty("html_url", juce::String("https://example.invalid/") + tag);
    juce::Array<juce::var> list;
    for (auto& a : assets) {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", a);
        o->setProperty("browser_download_url", "https://example.invalid/" + juce::String(tag) + "/" + a);
        list.add(juce::var(o));
    }
    r->setProperty("assets", list);
    return juce::var(r);
}

static int unit() {
    auto v = [](const char* s) { return *Version::parse(s); };
    EXPECT(v("1.0.0-beta.5") < v("1.0.0-beta.10"));
    EXPECT(v("v1.0.0-beta.9") < v("1.0.0"));
    EXPECT(v("1.0.0") < v("1.0.1-beta.1"));
    EXPECT(!(v("1.0.0-beta.5") < v("v1.0.0-beta.5")));
    // Builds from main: after their base, before the next beta, ordered by build number.
    EXPECT(v("1.0.0-beta.5") < v("1.0.0-beta.5+main.120"));
    EXPECT(v("1.0.0-beta.5+main.120") < v("1.0.0-beta.5+main.121"));
    EXPECT(v("1.0.0-beta.5+main.999") < v("1.0.0-beta.6"));
    EXPECT(v("1.0.0+main.3") < v("1.0.1-beta.1") && v("1.0.0") < v("1.0.0+main.3"));
    EXPECT(v("v1.0.0-beta.5+main.120").text == "1.0.0-beta.5+main.120");
    for (auto bad : {"", "1.0", "1.0.0-beta", "1.0.0-rc.1", "1.0.x", "1.0.0-beta.5.1", "123456.0.0",
                     "1.0.0-beta.5+build.1", "1.0.0-beta.5+main.", "1.0.0-beta.5+main.x", "1.0.0-beta.5+main.1+main.2"})
        EXPECT(!Version::parse(bad));

    const juce::StringArray all{"SHA256SUMS", assetFor(Os::Linux), assetFor(Os::Mac), assetFor(Os::Windows)};
    juce::Array<juce::var> list{release("v1.0.0", false, all), release("v1.0.9", true, all),
                                release("v1.0.3", false, {"SHA256SUMS", assetFor(Os::Windows)}),
                                release("v1.0.2", false, all), release("nightly", false, all)};
    auto pick = [&](Os os) { return newestRelease(juce::var(list), os); };
    EXPECT(pick(Os::Linux) && pick(Os::Linux)->version.text == "1.0.2");  // draft 1.0.9 skipped
    EXPECT(pick(Os::Windows) && pick(Os::Windows)->version.text == "1.0.3");
    EXPECT(pick(Os::Mac)->asset.endsWith("/v1.0.2/Spectral-Temper-macOS-universal.zip"));
    EXPECT(!newestRelease(juce::var(juce::Array<juce::var>{release("v1.0.7", false, {assetFor(Os::Linux)})}), Os::Linux));
    EXPECT(!newestRelease(juce::JSON::parse("{\"message\":\"API rate limit exceeded\"}"), Os::Linux));

    // Test versions and builds from main are never offered, whatever they are called and however they are marked.
    for (bool pre : {true, false})
        for (auto [tag, name] : {std::pair{"v2.0.0-beta.1", "Spectral Temper v2.0.0-beta.1"}, {"v2.0.0+main.3", "Spectral Temper 2.0.0+main.3"},
                                 {"main-20261217-abc1234", "Spectral Temper 2.0.0+main.120"}, {"main-20261218-abc1234", "Spectral Temper 2.0.0"}}) {
            auto r = release(tag, false, all);
            r.getDynamicObject()->setProperty("name", name);
            r.getDynamicObject()->setProperty("prerelease", pre);
            list.add(r);
            EXPECT(!newestRelease(juce::var(juce::Array<juce::var>{r}), Os::Linux));
        }
    EXPECT(pick(Os::Linux)->version.text == "1.0.2");
    EXPECT(engineAssetFor(Os::Linux) == "Spectral-Temper-engine-Linux-x86_64.so");
    EXPECT(engineAssetFor(Os::Mac) == "Spectral-Temper-engine-macOS-universal.dylib");
    EXPECT(engineAssetFor(Os::Windows) == "Spectral-Temper-engine-Windows-x64.dll");

    const juce::String sums = "07842d87374da76dd9c4283c396d944f57799f2adea58363553501abcc40338e  Spectral-Temper-Linux-x86_64.tar.gz\n"
                              "3B04C01CC4E458B58C4E80AC276AA52234090853194B0C65B91D703C7377CBEE *Spectral-Temper-Windows-x64.exe\n"
                              "abc  Spectral-Temper-macOS-universal.zip\n";
    EXPECT(checksumFor(sums, assetFor(Os::Linux)) == juce::String("07842d87374da76dd9c4283c396d944f57799f2adea58363553501abcc40338e"));
    EXPECT(checksumFor(sums, assetFor(Os::Windows))->startsWith("3b04c01c"));
    EXPECT(!checksumFor(sums, assetFor(Os::Mac)));  // malformed hash
    EXPECT(!checksumFor(sums, "Spectral-Temper.jsfx"));

    EXPECT(allowedUrl(juce::URL("https://api.github.com/x")));
    EXPECT(allowedUrl(juce::URL("http://127.0.0.1:8000/x")));
    EXPECT(!allowedUrl(juce::URL("http://github.com/x")));
    EXPECT(!allowedUrl(juce::URL("file:///etc/passwd")));

    // Windows and macOS: paths only, checked here on Linux.
    const juce::File home("/home/u"), mac("/Users/u"), win("C:/Users/u");
    EXPECT(userFolder(Os::Linux, Format::vst3, home).getFullPathName() == "/home/u/.vst3");
    EXPECT(userFolder(Os::Linux, Format::clap, home).getFullPathName() == "/home/u/.clap");
    EXPECT(userFolder(Os::Mac, Format::vst3, mac).getFullPathName() == "/Users/u/Library/Audio/Plug-Ins/VST3");
    EXPECT(userFolder(Os::Mac, Format::clap, mac).getFullPathName() == "/Users/u/Library/Audio/Plug-Ins/CLAP");
    EXPECT(userFolder(Os::Windows, Format::vst3, win).getFullPathName().endsWith("AppData/Local/Programs/Common/VST3"));
    EXPECT(assetFor(Os::Windows) == "Spectral-Temper-Windows-x64.exe");
    EXPECT(assetFor(Os::Mac) == "Spectral-Temper-macOS-universal.zip");
    // Files under the two names before Spectral Temper are still recognized.
    const auto legacyList = juce::JSON::parse(R"([
        {"tag_name":"v0.9.1","draft":false,"prerelease":true,"html_url":"https://example/b12",
         "assets":[
           {"name":"Spectral-Flex-Shaper-Linux-x86_64.tar.gz","browser_download_url":"https://example/old12.tgz"},
           {"name":"SHA256SUMS","browser_download_url":"https://example/sums12"}
         ]}
    ])");
    const auto legacyPick = newestRelease(legacyList, Os::Linux);
    EXPECT(legacyPick && legacyPick->version.text == "0.9.1"
           && legacyPick->assetName == "Spectral-Flex-Shaper-Linux-x86_64.tar.gz");
    const auto legacyFlexList = juce::JSON::parse(R"([
        {"tag_name":"v0.9.2","draft":false,"prerelease":true,"html_url":"https://example/b20",
         "assets":[
           {"name":"Spectral-Flex-Linux-x86_64.tar.gz","browser_download_url":"https://example/old20.tgz"},
           {"name":"SHA256SUMS","browser_download_url":"https://example/sums20"}
         ]}
    ])");
    const auto legacyFlexPick = newestRelease(legacyFlexList, Os::Linux);
    EXPECT(legacyFlexPick && legacyFlexPick->version.text == "0.9.2"
           && legacyFlexPick->assetName == "Spectral-Flex-Linux-x86_64.tar.gz");
    auto running = [](const char* p) { return runningBundle(juce::File(p)); };
    EXPECT(running("/home/u/.vst3/Spectral Temper.vst3/Contents/x86_64-linux/Spectral Temper.so")->first == Format::vst3);
    EXPECT(running("/home/u/.clap/Spectral Temper.clap")->first == Format::clap);
    EXPECT(running("/Users/u/Library/Audio/Plug-Ins/CLAP/Spectral Temper.clap/Contents/MacOS/Spectral Temper")->second.getFileName() == "Spectral Temper.clap");
    EXPECT(!running("/usr/bin/reaper"));

    // Archive paths: only the two bundles are unpacked, never outside them.
    const auto tmp = juce::File::createTempFile("sfs-unit");
    tmp.createDirectory();
    std::vector<Slot> slots{{Format::vst3, tmp.getChildFile("Spectral Temper.vst3")},
                            {Format::clap, tmp.getChildFile("Spectral Temper.clap")}};
    Unpacker u(slots);
    juce::File t;
    EXPECT(u.place("./Spectral Temper.vst3/Contents/x86_64-linux/Spectral Temper.so", t).wasOk()
           && t.isAChildOf(slots[0].incoming()));
    EXPECT(u.place("./Spectral Temper.clap", t).wasOk() && t == slots[1].incoming());
    EXPECT(u.place("./Documentation/README.md", t).wasOk() && t == juce::File{});
    EXPECT(u.place("Spectral Temper.vst3/../../evil", t).failed());
    EXPECT(u.place("/etc/evil", t).failed());

    // macOS zip layout, unpacked by the same code (Linux run).
    juce::ZipFile::Builder zb;
    const auto src = tmp.getChildFile("src");
    src.createDirectory();
    src.getChildFile("bin").replaceWithText("vst3 binary");
    src.getChildFile("clap").replaceWithText("clap binary");
    src.getChildFile("doc").replaceWithText("doc");
    zb.addFile(src.getChildFile("bin"), 0, "Spectral Temper.vst3/Contents/MacOS/Spectral Temper");
    zb.addFile(src.getChildFile("clap"), 9, "Spectral Temper.clap/Contents/MacOS/Spectral Temper");
    zb.addFile(src.getChildFile("doc"), 9, "Documentation/README.md");
    zb.addFile(src.getChildFile("doc"), 9, "__MACOSX/._junk");
    juce::MemoryOutputStream zipped;
    zb.writeToStream(zipped, nullptr);
    const auto unzipped = u.zip(zipped.getMemoryBlock());
    if (unzipped.failed()) std::cerr << "zip: " << unzipped.getErrorMessage() << "\n";
    EXPECT(unzipped.wasOk());
    EXPECT(binaryIn(Os::Mac, slots[0], slots[0].incoming()).loadFileAsString() == "vst3 binary");
    EXPECT(binaryIn(Os::Mac, slots[1], slots[1].incoming()).loadFileAsString() == "clap binary");
    EXPECT(!tmp.getChildFile("Documentation").exists() && !tmp.getChildFile("__MACOSX").exists());
    // The opt-in is off by default. The settings file of a version that still had a Channel list opens and keeps its other values.
    Updater::Options o;
    o.current = "1.6.1";
    o.settings = tmp.getChildFile("settings/updates.json");
    EXPECT(!Updater(o).checkOnOpen());
    Updater(o).setCheckOnOpen(true);
    EXPECT(Updater(o).checkOnOpen());
    EXPECT(Updater(o).snapshot().state == Updater::State::idle);  // no network on construction
    o.settings.replaceWithText("{\"checkOnOpen\":true,\"channel\":\"beta\",\"channelSchema\":3}");
    EXPECT(Updater(o).checkOnOpen());
    EXPECT(Updater(o).snapshot().state == Updater::State::idle && Updater(o).snapshot().text.isEmpty());
    tmp.deleteRecursively();

    // Feedback form formatting & prefilled GitHub issue URL (zero secrets, URL-limit safe, no network).
    {
        EXPECT(percentEncode("a b+c&d=e/f\n") == "a%20b%2Bc%26d%3De%2Ff%0A");
        FeedbackDraft d;
        d.version = "1.0.0-beta.17";
        d.format = "VST3";
        d.os = "Linux x86_64";
        d.host = "REAPER 7.86";
        d.sampleRate = 48000;
        d.blockSize = 512;
        d.engineMode = "Efficient";
        d.happened = "Max cut slider jumped on drag";
        d.expected = "Smooth 0.1 dB steps";
        d.email = "mix@example.com";
        d.pointLayout = "P01: 200 Hz, -8.0 dB, Q 0.80, Depth 100%, Max 3.0 dB, Bell/St";
        d.includePoints = false;
        const auto bodyNoPts = buildFeedbackBody(d);
        EXPECT(bodyNoPts.contains("Max cut slider jumped on drag"));
        EXPECT(bodyNoPts.contains("Smooth 0.1 dB steps"));
        EXPECT(bodyNoPts.contains("1.0.0-beta.17"));
        EXPECT(bodyNoPts.contains("REAPER 7.86"));
        EXPECT(bodyNoPts.contains("48000 Hz / 512"));
        EXPECT(bodyNoPts.contains("mix@example.com"));
        EXPECT(!bodyNoPts.contains("P01: 200 Hz"));

        d.includePoints = true;
        const auto bodyPts = buildFeedbackBody(d);
        EXPECT(bodyPts.contains("P01: 200 Hz, -8.0 dB, Q 0.80, Depth 100%, Max 3.0 dB, Bell/St"));

        bool truncated = false;
        const auto url = buildFeedbackIssueUrl(d, &truncated);
        EXPECT(!truncated);
        EXPECT(url.startsWith("https://github.com/Babinci/spectral-temper/issues/new?template=feedback.md&title="));
        EXPECT(url.contains("&body="));
        EXPECT(url.length() <= kFeedbackMaxUrlChars);
        EXPECT(!url.contains(" ") && !url.contains("\n"));

        // Very long report trims cleanly to URL limit with clipboard hint.
        FeedbackDraft huge = d;
        for (int i = 0; i < 400; ++i) huge.happened += "0123456789 abcdefghij ";
        bool hugeTrunc = false;
        const auto hugeUrl = buildFeedbackIssueUrl(huge, &hugeTrunc);
        EXPECT(hugeTrunc);
        EXPECT(hugeUrl.length() <= kFeedbackMaxUrlChars);
        EXPECT(hugeUrl.contains("Copy%20to%20clipboard"));
    }

    // Several hosts install the same version at the same moment, and all need its folder.
    {
        const auto top = juce::File::createTempFile("folders");
        std::atomic<int> refused{0};
        for (int round = 0; round < 200; ++round) {
            std::atomic<int> ready{0};
            std::vector<std::thread> hosts;
            for (int h = 0; h < 6; ++h)
                hosts.emplace_back([&] {
                    const auto folder = top.getChildFile(juce::String(round)).getChildFile("engines");
                    for (++ready; ready < 6;) {}
                    if (!makeFolder(folder)) ++refused;
                });
            for (auto& h : hosts) h.join();
        }
        top.deleteRecursively();
        EXPECT(refused == 0);
    }
    // Every sentence about an install, in REAPER and in another DAW.
    for (const bool inReaper : {true, false}) {
        const UpdateText say{UpdateText::hostName(inReaper)};
        const juce::String all[] = {say.installed("9.9.9"), say.installerOpened(), say.beforeInstall(),
                                    say.needsRestart(), say.runsNow(false), say.runsNow(true)};
        for (int i = 0; i < 6; ++i) {
            const auto& t = all[i];
            EXPECT(t.contains(i < 3 ? (inReaper ? "REAPER" : "your DAW") : "restart"));
            EXPECT(!t.containsIgnoreCase(inReaper ? "your DAW" : "REAPER"));
            for (const char* word : {"staged", "shim", "crossfade", "latency", "tested", "Unknown"}) EXPECT(!t.containsIgnoreCase(word));
        }
    }
    std::cout << (failures ? "unit checks FAILED\n" : "unit checks passed: version compare, release pick, normal releases only, SHA256SUMS, URL policy, Windows/macOS paths, archive paths, macOS zip, opt-in, settings of older versions, feedback URL builder, install messages\n");
    return failures ? 1 : 0;
}

// sfs_update run <api> <current> <home> [timeout ms] [linux|windows] [close] [host name]: check, then install if newer.
// Prints one line per step so update.py can assert on it.
static int run(const juce::StringArray& a) {
    Updater::Options o;
    o.api = a[2];
    o.current = a[3];
    o.home = juce::File(a[4]);
    o.settings = o.home.getChildFile(".config/Spectral Temper/updates.json");
    o.binary = o.home.getChildFile(".vst3/Spectral Temper.vst3/Contents/x86_64-linux/Spectral Temper.so");
    o.timeoutMs = a.size() > 5 ? a[5].getIntValue() : 4000;
    o.downloads = o.home;
    o.launchInstaller = false;
    o.shimAbi = SFS_SHIM_ABI;
    o.engines = o.home.getChildFile(".config/Spectral Temper/engines");
    if (a[8].isNotEmpty()) o.host = a[8];
    if (a[6] == "windows") o.os = Os::Windows;  // installer path: saved and verified, not opened
    if (a[7] == "close") {   // the last plug-in is deleted while the server keeps silent
        auto live = std::make_unique<Updater>(o);
        live->check();
        for (int i = 0; i < 600 && live->snapshot().state != Updater::State::available && i * 10 < 1500; ++i) juce::Thread::sleep(10);
        live->install();
        juce::Thread::sleep(500);
        const auto busy = live->snapshot().state;
        const auto t = juce::Time::getMillisecondCounter();
        live.reset();
        std::cout << (busy == Updater::State::checking || busy == Updater::State::installing ? "busy, " : "idle, ")
                  << "closed in " << juce::Time::getMillisecondCounter() - t << " ms\n";
        return 0;
    }
    Updater u(o);
    const auto started = juce::Time::getMillisecondCounter();
    u.runCheck();
    auto s = u.snapshot();
    std::cout << "check: " << s.text << " (" << juce::Time::getMillisecondCounter() - started << " ms)\n";
    if (s.state != Updater::State::available) return 0;
    u.runInstall();
    s = u.snapshot();
    std::cout << "install: " << s.text << "\n";
    return 0;
}

int main(int argc, char** argv) {
    juce::StringArray a(argv, argc);
    if (a[1] == "unit") return unit();
    if (a[1] == "run" && a.size() >= 5) return run(a);
    std::cerr << "usage: sfs_update unit | run <api> <current> <home> [timeout ms] [linux|windows]\n";
    return 2;
}
