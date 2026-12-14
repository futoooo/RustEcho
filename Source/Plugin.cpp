#include <juce_audio_utils/juce_audio_utils.h>

// Rust Echo: every repeat corrodes a little more. Playing "heals" the rust.
class RustEcho : public juce::AudioProcessor
{
public:
    RustEcho()
        : AudioProcessor (BusesProperties()
              .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          params (*this, nullptr, "PARAMS", layout()) {}

    static juce::AudioProcessorValueTreeState::ParameterLayout layout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        auto add = [&l] (const char* id, const char* name, float lo, float hi, float def)
        {
            l.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (lo, hi), def));
        };
        add ("time", "Time (ms)", 30.0f, 1500.0f, 375.0f);
        add ("fb",   "Feedback",  0.0f, 0.95f, 0.6f);
        add ("rust", "Rust",      0.0f, 1.0f, 0.5f);
        add ("heal", "Heal",      0.0f, 1.0f, 0.5f);
        add ("mix",  "Mix",       0.0f, 1.0f, 0.35f);
        return l;
    }

    void prepareToPlay (double sampleRate, int) override
    {
        sr = sampleRate;
        buffer.setSize (2, (int) (sr * 2.0));
        buffer.clear();
        writePos = 0;
        envelope = 0.0f;
        lp[0] = lp[1] = 0.0f;
        drop[0] = drop[1] = dropTarget[0] = dropTarget[1] = 1.0f;
        dropCount = 0;
        delay.reset (sr, 0.15);
        delay.setCurrentAndTargetValue (value ("time") * 0.001f * (float) sr);
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& b) const override
    {
        auto out = b.getMainOutputChannelSet();
        return out == b.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const float fb = value ("fb"), rust = value ("rust"),
                    heal = value ("heal"), mix = value ("mix");
        delay.setTargetValue (value ("time") * 0.001f * (float) sr);

        const int channels = juce::jmin (2, audio.getNumChannels());
        const int size = buffer.getNumSamples();
        const float release = std::exp (-1.0f / (0.25f * (float) sr));

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            float level = 0.0f;
            for (int c = 0; c < channels; ++c)
                level = juce::jmax (level, std::abs (audio.getSample (c, i)));
            envelope = juce::jmax (level, envelope * release);

            const float r = rust * (1.0f - heal * juce::jmin (1.0f, envelope * 4.0f));
            const float cutoff = 18000.0f * std::pow (0.1f, r);
            const float coef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff / (float) sr);
            const float steps = std::pow (2.0f, 15.0f - 9.0f * r);

            if (--dropCount <= 0) // flakes of "rust" falling off, every 25 ms
            {
                dropCount = (int) (sr * 0.025);
                for (int c = 0; c < 2; ++c)
                    dropTarget[c] = random.nextFloat() < r * 0.15f ? 0.2f : 1.0f;
            }

            float readPos = (float) writePos - delay.getNextValue();
            if (readPos < 0.0f) readPos += (float) size;
            const int a = (int) readPos % size, b = (a + 1) % size;
            const float frac = readPos - std::floor (readPos);

            for (int c = 0; c < channels; ++c)
            {
                const float dry = audio.getSample (c, i);
                const float wet = buffer.getSample (c, a) * (1.0f - frac)
                                + buffer.getSample (c, b) * frac;

                lp[c] += coef * (wet - lp[c]);
                drop[c] += 0.01f * (dropTarget[c] - drop[c]);
                // trunc (not round) so quiet tails always die out
                const float corroded = std::trunc (lp[c] * steps) / steps * drop[c];

                buffer.setSample (c, writePos, std::tanh (dry + corroded * fb));
                audio.setSample (c, i, dry * (1.0f - mix) + wet * mix);
            }
            writePos = (writePos + 1) % size;
        }

        uiLevel = envelope;
        uiRust = rust * (1.0f - heal * juce::jmin (1.0f, envelope * 4.0f));
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Rust Echo"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& data) override
    {
        if (auto xml = params.copyState().createXml())
            copyXmlToBinary (*xml, data);
    }

    void setStateInformation (const void* data, int bytes) override
    {
        if (auto xml = getXmlFromBinary (data, bytes))
            params.replaceState (juce::ValueTree::fromXml (*xml));
    }

    juce::AudioProcessorValueTreeState params;
    std::atomic<float> uiLevel { 0.0f }, uiRust { 0.0f };

private:
    float value (const char* id) const { return params.getRawParameterValue (id)->load(); }

    juce::AudioBuffer<float> buffer;
    juce::SmoothedValue<float> delay;
    juce::Random random;
    double sr = 44100.0;
    float envelope = 0.0f, lp[2] {}, drop[2] {}, dropTarget[2] {};
    int writePos = 0, dropCount = 0;
};

class RustEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RustEditor (RustEcho& p) : AudioProcessorEditor (p), proc (p)
    {
        const char* ids[]   = { "time", "fb", "rust", "heal", "mix" };
        const char* names[] = { "Time", "Feedback", "Rust", "Heal", "Mix" };
        for (int i = 0; i < 5; ++i)
        {
            auto& k = knobs[i];
            k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
            k.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffd9772b));
            k.setColour (juce::Slider::thumbColourId, juce::Colour (0xff5fd3c6));
            labels[i].setText (names[i], juce::dontSendNotification);
            labels[i].setJustificationType (juce::Justification::centred);
            addAndMakeVisible (k);
            addAndMakeVisible (labels[i]);
            links[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.params, ids[i], k);
            k.setNumDecimalPlacesToDisplay (i == 0 ? 0 : 2);
        }
        setSize (520, 400);
        startTimerHz (30);
    }

    void resized() override
    {
        for (int i = 0; i < 5; ++i)
        {
            labels[i].setBounds (10 + i * 100, 290, 100, 18);
            knobs[i].setBounds (10 + i * 100, 308, 100, 84);
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff15181c));
        const juce::Point<float> mid (260.0f, 140.0f);
        const juce::Colour clean (0xff5fd3c6), rusty (0xffb5521f);
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (0, 0, 520, 285);

            for (auto& r : rings)
            {
                const float radius = 25.0f + r.age * 3.5f;
                const float alpha = juce::jlimit (0.0f, 1.0f, r.amp * (1.0f - r.age / 60.0f));
                juce::Path path; // the rustier the ring, the more jagged it gets
                for (int i = 0; i <= 90; ++i)
                {
                    const float angle = juce::MathConstants<float>::twoPi * (float) i / 90.0f;
                    const float jag = std::sin ((float) i * 12.9f + r.seed) * r.rust * 9.0f;
                    const auto pt = mid.getPointOnCircumference (radius + jag, angle);
                    if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
                }
                g.setColour (clean.interpolatedWith (rusty, r.rust).withAlpha (alpha));
                g.strokePath (path, juce::PathStrokeType (1.0f + 3.0f * r.amp));
            }

            for (auto& f : flakes)
            {
                g.setColour (rusty.withAlpha (f.life));
                g.fillRect (f.x, f.y, 3.0f, 3.0f);
            }

            const float core = 16.0f + juce::jmin (1.0f, level) * 30.0f;
            g.setColour (clean.interpolatedWith (rusty, rustNow));
            g.fillEllipse (juce::Rectangle<float> (core, core).withCentre (mid));
        }
        g.setColour (juce::Colours::white);
        g.setFont (20.0f);
        g.drawText ("RUST ECHO", 16, 10, 200, 24, juce::Justification::left);
    }

private:
    struct Hit   { float amp; int repeat; double next; };
    struct Ring  { float amp, rust, age, seed; };
    struct Flake { float x, y, speed, life; };

    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const float newLevel = proc.uiLevel.load();
        rustNow = proc.uiRust.load();

        if (newLevel > 0.03f && newLevel > level * 1.4f && hits.size() < 24)
            hits.push_back ({ juce::jmin (1.0f, 0.4f + newLevel), 0, now });
        level = newLevel;

        const float time = proc.params.getRawParameterValue ("time")->load();
        const float fb   = proc.params.getRawParameterValue ("fb")->load();
        const float rust = proc.params.getRawParameterValue ("rust")->load();

        for (auto& h : hits)
            if (now >= h.next)
            {
                const float age = juce::jmin (1.0f, rust * (float) h.repeat * 0.25f);
                rings.push_back ({ h.amp, age, 0.0f, random.nextFloat() * 6.28f });
                for (int i = 0; i < (int) (age * 8.0f); ++i)
                    flakes.push_back ({ 180.0f + random.nextFloat() * 160.0f, 90.0f + random.nextFloat() * 100.0f,
                                        1.0f + random.nextFloat() * 2.0f, 1.0f });
                h.amp *= fb;
                ++h.repeat;
                h.next = now + time;
            }

        for (auto& r : rings)  r.age += 1.0f;
        for (auto& f : flakes) { f.y += f.speed; f.life -= 0.02f; }

        hits.erase (std::remove_if (hits.begin(), hits.end(), [] (const Hit& h) { return h.amp < 0.05f; }), hits.end());
        rings.erase (std::remove_if (rings.begin(), rings.end(), [] (const Ring& r) { return r.age >= 60.0f; }), rings.end());
        flakes.erase (std::remove_if (flakes.begin(), flakes.end(), [] (const Flake& f) { return f.life <= 0.0f; }), flakes.end());
        repaint (0, 0, 520, 285);
    }

    RustEcho& proc;
    juce::Slider knobs[5];
    juce::Label labels[5];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> links[5];
    std::vector<Hit> hits;
    std::vector<Ring> rings;
    std::vector<Flake> flakes;
    juce::Random random;
    float level = 0.0f, rustNow = 0.0f;
};

juce::AudioProcessorEditor* RustEcho::createEditor() { return new RustEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RustEcho(); }
