#pragma once
#include <array>
#include <limits>
#include <juce_audio_processors/juce_audio_processors.h>
#include "ClipCapture.h"

class MelodyRandomizerProcessor : public juce::AudioProcessor
{
public:
    MelodyRandomizerProcessor();
    ~MelodyRandomizerProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Melody Randomizer"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    ClipCapture capture { apvts };   // records our MIDI output into a draggable clip

private:
    void processGenerated (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::atomic<float> *pRoot, *pOctave, *pScale, *pMode, *pChord, *pSteps, *pRate,
        *pRange, *pDensity, *pSmooth, *pLong, *pGate, *pSwing, *pStrum, *pInversion,
        *pVelMin, *pVelMax, *pSeed, *pEvolve, *pAnchor, *pChannel;

    // Scheduled note events (so strummed chord notes and note-offs can cross block boundaries).
    struct Pending { double ppq; int note; int velocity; int channel; bool on; };
    static constexpr int queueSize = 128;
    std::array<Pending, (size_t) queueSize> queue {};
    int queueCount = 0;

    int64_t suppressK = std::numeric_limits<int64_t>::min();   // step swallowed by a long note
    double lastEndPpq = -1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MelodyRandomizerProcessor)
};
