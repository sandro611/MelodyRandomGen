#include "PluginProcessor.h"

namespace
{
    struct Scale { const char* name; std::vector<int> notes; };

    const std::vector<Scale>& getScales()
    {
        static const std::vector<Scale> scales = {
            { "Major",            { 0, 2, 4, 5, 7, 9, 11 } },
            { "Minor",            { 0, 2, 3, 5, 7, 8, 10 } },
            { "Dorian",           { 0, 2, 3, 5, 7, 9, 10 } },
            { "Phrygian",         { 0, 1, 3, 5, 7, 8, 10 } },
            { "Lydian",           { 0, 2, 4, 6, 7, 9, 11 } },
            { "Mixolydian",       { 0, 2, 4, 5, 7, 9, 10 } },
            { "Harmonic Minor",   { 0, 2, 3, 5, 7, 8, 11 } },
            { "Minor Pentatonic", { 0, 3, 5, 7, 10 } },
            { "Major Pentatonic", { 0, 2, 4, 7, 9 } },
            { "Blues",            { 0, 3, 5, 6, 7, 10 } }
        };
        return scales;
    }

    // Chord shapes as offsets in scale degrees from the chord root (-1 = unused).
    const int chordShapes[6][5] = {
        { 0, 2, 4, -1, -1 },   // Triad
        { 0, 2, 4, 6, -1 },    // Seventh
        { 0, 1, 4, -1, -1 },   // Sus2
        { 0, 3, 4, -1, -1 },   // Sus4
        { 0, 2, 4, 8, -1 },    // Add9
        { 0, 4, -1, -1, -1 }   // Power
    };

    // Stateless hash so the same seed always yields the same melody.
    uint64_t mix (uint64_t x)
    {
        x += 0x9E3779B97F4A7C15ULL;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
        return x ^ (x >> 31);
    }

    int64_t floorDiv (int64_t a, int64_t b)
    {
        int64_t q = a / b;
        if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
        return q;
    }
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout MelodyRandomizerProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    StringArray scaleNames;
    for (auto& s : getScales()) scaleNames.add (s.name);

    auto fl = [] (float lo, float hi) { return NormalisableRange<float> (lo, hi); };

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode",
        StringArray { "Single Note", "Chords" }, 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "chord", 1 }, "Chord Type",
        StringArray { "Triad", "Seventh", "Sus2", "Sus4", "Add9", "Power (root + 5th)" }, 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "root", 1 }, "Root Note",
        StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "octave", 1 }, "Base Octave", 1, 6, 4));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", scaleNames, 1));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "range", 1 }, "Range (Octaves)", 1, 3, 2));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "steps", 1 }, "Steps", 1, 32, 16));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "rate", 1 }, "Rate",
        StringArray { "1/4", "1/8", "1/16", "1/32" }, 1));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "density", 1 }, "Density", fl (0.f, 1.f), 0.7f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "smooth", 1 }, "Stepwise Motion", fl (0.f, 1.f), 0.6f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "long", 1 }, "Long Note Chance", fl (0.f, 1.f), 0.15f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "gate", 1 }, "Gate", fl (0.05f, 0.95f), 0.8f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "swing", 1 }, "Swing", fl (0.f, 0.5f), 0.f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "strum", 1 }, "Chord Strum", fl (0.f, 0.5f), 0.f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "inversion", 1 }, "Chord Inversion Chance", fl (0.f, 1.f), 0.3f));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "velMin", 1 }, "Velocity Min", 1, 127, 65));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "velMax", 1 }, "Velocity Max", 1, 127, 110));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "seed", 1 }, "Seed", 0, 9999, 1));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "evolve", 1 }, "New Melody Each Loop", false));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "anchor", 1 }, "Start On Root", true));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "channel", 1 }, "MIDI Channel", 1, 16, 1));

    ClipCapture::addParameters (p);

    return { std::make_move_iterator (p.begin()), std::make_move_iterator (p.end()) };
}

//==============================================================================
MelodyRandomizerProcessor::MelodyRandomizerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pRoot      = apvts.getRawParameterValue ("root");
    pOctave    = apvts.getRawParameterValue ("octave");
    pScale     = apvts.getRawParameterValue ("scale");
    pMode      = apvts.getRawParameterValue ("mode");
    pChord     = apvts.getRawParameterValue ("chord");
    pSteps     = apvts.getRawParameterValue ("steps");
    pRate      = apvts.getRawParameterValue ("rate");
    pRange     = apvts.getRawParameterValue ("range");
    pDensity   = apvts.getRawParameterValue ("density");
    pSmooth    = apvts.getRawParameterValue ("smooth");
    pLong      = apvts.getRawParameterValue ("long");
    pGate      = apvts.getRawParameterValue ("gate");
    pSwing     = apvts.getRawParameterValue ("swing");
    pStrum     = apvts.getRawParameterValue ("strum");
    pInversion = apvts.getRawParameterValue ("inversion");
    pVelMin    = apvts.getRawParameterValue ("velMin");
    pVelMax    = apvts.getRawParameterValue ("velMax");
    pSeed      = apvts.getRawParameterValue ("seed");
    pEvolve    = apvts.getRawParameterValue ("evolve");
    pAnchor    = apvts.getRawParameterValue ("anchor");
    pChannel   = apvts.getRawParameterValue ("channel");
}

void MelodyRandomizerProcessor::prepareToPlay (double, int)
{
    queueCount = 0;
    suppressK = std::numeric_limits<int64_t>::min();
    lastEndPpq = -1.0;
}

bool MelodyRandomizerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void MelodyRandomizerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    processGenerated (buffer, midi);
    capture.processBlock (getPlayHead(), midi, buffer.getNumSamples(), getSampleRate());
}

void MelodyRandomizerProcessor::processGenerated (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    midi.clear();

    const int numSamples = buffer.getNumSamples();

    // stop everything: release all scheduled notes, drop notes that have not started yet
    auto flushAll = [&] (int offset)
    {
        for (int i = 0; i < queueCount; ++i)
            if (! queue[(size_t) i].on)
                midi.addEvent (juce::MidiMessage::noteOff (queue[(size_t) i].channel, queue[(size_t) i].note), offset);
        queueCount = 0;
        suppressK = std::numeric_limits<int64_t>::min();
    };

    // --- transport -----------------------------------------------------------
    bool playing = false;
    double startPpq = 0.0, bpm = 120.0;

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto pp = pos->getPpqPosition()) startPpq = *pp; else playing = false;
            bpm = pos->getBpm().orFallback (120.0);
        }

    if (! playing)
    {
        flushAll (0);
        lastEndPpq = -1.0;
        return;
    }

    if (bpm <= 0.0) bpm = 120.0;

    const double samplesPerPpq = getSampleRate() * 60.0 / bpm;
    const double endPpq = startPpq + numSamples / samplesPerPpq;

    if (lastEndPpq >= 0.0 && startPpq < lastEndPpq - 1e-3)   // loop or jump back
        flushAll (0);
    lastEndPpq = endPpq;

    // --- parameters ----------------------------------------------------------
    static const double rateLengths[] = { 1.0, 0.5, 0.25, 0.125 };
    const double L          = rateLengths[juce::jlimit (0, 3, (int) pRate->load())];
    const int    steps      = juce::jlimit (1, 32, (int) pSteps->load());
    const double swing      = pSwing->load();
    const double gate       = pGate->load();
    const double strumSpan  = pStrum->load() * L;
    const float  density    = pDensity->load();
    const float  smooth     = pSmooth->load();
    const float  longP      = pLong->load();
    const float  inversionP = pInversion->load();
    const int    velMin     = (int) pVelMin->load();
    const int    velMax     = juce::jmax (velMin, (int) pVelMax->load());
    const uint64_t seed     = (uint64_t) pSeed->load();
    const bool   evolve     = pEvolve->load() > 0.5f;
    const bool   anchor     = pAnchor->load() > 0.5f;
    const bool   chordMode  = (int) pMode->load() == 1;
    const int    chordType  = juce::jlimit (0, 5, (int) pChord->load());
    const int    channel    = juce::jlimit (1, 16, (int) pChannel->load());
    const int    baseNote   = 12 * ((int) pOctave->load() + 1) + (int) pRoot->load();

    const auto& scale = getScales()[(size_t) juce::jlimit (0, (int) getScales().size() - 1, (int) pScale->load())].notes;
    const int scaleLen = (int) scale.size();
    const int range = scaleLen * juce::jlimit (1, 3, (int) pRange->load());

    auto stepPos = [&] (int64_t k)
    {
        return (double) k * L + ((k & 1) ? swing * L * 0.5 : 0.0);
    };

    auto degToNote = [&] (int d)
    {
        if (d < 0) d = 0;
        return juce::jlimit (0, 127, baseNote + 12 * (d / scaleLen) + scale[(size_t) (d % scaleLen)]);
    };

    struct StepData { bool active; bool longNote; int velocity; int count; std::array<int, 6> notes; };

    // Deterministic step generator: a seeded random walk over scale degrees.
    auto gen = [&] (int64_t k) -> StepData
    {
        const int idx = (int) (((k % steps) + steps) % steps);
        const int64_t cycle = evolve ? floorDiv (k, steps) : 0;

        juce::Random rw ((juce::int64) mix (mix (mix (seed) + (uint64_t) cycle) + 0x5151ULL));

        int deg = 0;
        bool active = false, longNote = false;
        float velRoll = 0.0f, invRoll = 0.0f;

        for (int i = 0; i <= idx; ++i)
        {
            const float aRoll     = rw.nextFloat();
            const float moveRoll  = rw.nextFloat();
            const float dirRoll   = rw.nextFloat();
            const float extraRoll = rw.nextFloat();
            const int   jump      = rw.nextInt (range);
            const float vRoll     = rw.nextFloat();
            const float lRoll     = rw.nextFloat();
            const float iRoll     = rw.nextFloat();

            if (i == 0)
                deg = anchor ? 0 : jump;
            else if (moveRoll < smooth)
            {
                const int stepSize = 1 + (extraRoll < 0.25f ? 1 : 0);
                deg += (dirRoll < 0.5f) ? -stepSize : stepSize;
            }
            else
                deg = jump;

            if (deg < 0) deg = -deg;                               // bounce off the bottom
            if (deg >= range) deg = 2 * (range - 1) - deg;         // bounce off the top
            deg = juce::jlimit (0, range - 1, deg);

            if (i == idx)
            {
                active   = (i == 0 && anchor) || aRoll < density;
                longNote = lRoll < longP;
                velRoll  = vRoll;
                invRoll  = iRoll;
            }
        }

        StepData s {};
        s.active = active;
        s.longNote = longNote;

        int vel = velMin + (int) (velRoll * (float) (velMax - velMin + 1));
        if (idx % 4 == 0) vel += 8;
        s.velocity = juce::jlimit (1, 127, vel);

        if (! chordMode)
        {
            s.count = 1;
            s.notes[0] = degToNote (deg);
        }
        else
        {
            int count = 0;
            for (int j = 0; j < 5 && chordShapes[chordType][j] >= 0; ++j)
                s.notes[(size_t) count++] = degToNote (deg + chordShapes[chordType][j]);
            s.count = count;

            auto rotate = [&]
            {
                const int first = juce::jmin (127, s.notes[0] + 12);
                for (int j = 0; j + 1 < s.count; ++j) s.notes[(size_t) j] = s.notes[(size_t) j + 1];
                s.notes[(size_t) (s.count - 1)] = first;
            };

            if (s.count > 1 && invRoll < inversionP)
            {
                rotate();
                if (invRoll < inversionP * 0.4f) rotate();
            }
        }

        return s;
    };

    auto schedule = [&] (const Pending& e)
    {
        if (queueCount < queueSize)
            queue[(size_t) queueCount++] = e;
    };

    // --- generate the steps that start inside this block -------------------------
    for (int64_t k = (int64_t) std::floor (startPpq / L) - 1; ; ++k)
    {
        const double pos = stepPos (k);
        if (pos >= endPpq) break;
        if (pos < startPpq) continue;
        if (k == suppressK) continue;           // swallowed by the previous long note

        const StepData s = gen (k);
        if (! s.active) continue;

        const int span = s.longNote ? 2 : 1;
        const double offPpq = juce::jmax (pos + 0.01,
                                          juce::jmin (pos + gate * L * span, stepPos (k + span) - 1e-4));
        if (s.longNote) suppressK = k + 1;

        for (int i = 0; i < s.count; ++i)
        {
            double onPpq = pos + strumSpan * i / s.count;
            if (onPpq >= offPpq - 1e-3) onPpq = pos;

            schedule ({ onPpq, s.notes[(size_t) i], s.velocity, channel, true });
            schedule ({ offPpq, s.notes[(size_t) i], 0, channel, false });
        }
    }

    // --- emit everything that is due in this block --------------------------------
    int w = 0;
    for (int r = 0; r < queueCount; ++r)
    {
        const Pending e = queue[(size_t) r];

        if (e.ppq < endPpq)
        {
            const int offset = juce::jlimit (0, numSamples - 1, (int) ((e.ppq - startPpq) * samplesPerPpq));
            if (e.on)
                midi.addEvent (juce::MidiMessage::noteOn (e.channel, e.note, (juce::uint8) e.velocity), offset);
            else
                midi.addEvent (juce::MidiMessage::noteOff (e.channel, e.note), offset);
        }
        else
            queue[(size_t) w++] = e;
    }
    queueCount = w;
}

//==============================================================================
class MelodyRandomizerEditor : public juce::AudioProcessorEditor
{
public:
    explicit MelodyRandomizerEditor (MelodyRandomizerProcessor& p)
        : AudioProcessorEditor (&p), proc (p), generic (p), clipUI (p.capture)
    {
        addAndMakeVisible (randomButton);
        randomButton.setButtonText ("Randomize melody");
        randomButton.onClick = [this]
        {
            if (auto* seed = proc.apvts.getParameter ("seed"))
            {
                seed->beginChangeGesture();
                seed->setValueNotifyingHost (juce::Random::getSystemRandom().nextFloat());
                seed->endChangeGesture();
            }
        };
        addAndMakeVisible (clipUI);
        addAndMakeVisible (generic);
        setSize (460, 860);
    }

    void resized() override
    {
        auto b = getLocalBounds();
        randomButton.setBounds (b.removeFromTop (44).reduced (6));
        clipUI.setBounds (b.removeFromTop (250));
        generic.setBounds (b);
    }

private:
    MelodyRandomizerProcessor& proc;
    juce::GenericAudioProcessorEditor generic;
    ClipCaptureUI clipUI;
    juce::TextButton randomButton;
};

juce::AudioProcessorEditor* MelodyRandomizerProcessor::createEditor()
{
    return new MelodyRandomizerEditor (*this);
}

//==============================================================================
void MelodyRandomizerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    capture.saveToTree (state);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void MelodyRandomizerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            apvts.replaceState (tree);
            capture.loadFromTree (tree);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MelodyRandomizerProcessor();
}
