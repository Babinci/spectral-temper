// SPDX-License-Identifier: GPL-3.0-or-later
// A minimal headless VST3 host: loads the bundle at argv[1], processes one block
// and prints the plug-in's name. Used by update.py as the "next start" after an update.
#include <juce_audio_processors/juce_audio_processors.h>
#include <iostream>

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    juce::ScopedJuceInitialiser_GUI init;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile(found, juce::String::fromUTF8(argv[1]));
    if (found.isEmpty()) { std::cerr << "no plug-in in " << argv[1] << "\n"; return 1; }
    juce::String error;
    auto plugin = format.createInstanceFromDescription(*found[0], 48000, 512, error);
    if (!plugin) { std::cerr << "load failed: " << error << "\n"; return 1; }
    plugin->prepareToPlay(48000, 512);
    juce::AudioBuffer<float> buffer(4, 512);
    buffer.clear();
    juce::MidiBuffer midi;
    plugin->processBlock(buffer, midi);
    std::cout << "loaded " << plugin->getName() << " from " << found[0]->fileOrIdentifier << "\n";
    plugin.reset();
    return 0;
}
