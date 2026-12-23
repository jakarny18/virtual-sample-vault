#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include <vector>

// Crêtes d'un sample, réparties sur une largeur fixe.
struct Waveform
{
    static constexpr int numBins = 1024;

    juce::String path;
    std::array<float, numBins> low {}, high {};
    int binsReady = 0;                             // grandit pendant le décodage
};

// Pré-écoute : un thread décode les fichiers en mémoire, le thread audio ne
// fait que lire des tampons déjà prêts (ni disque, ni allocation, ni attente).
// La lecture démarre dès le premier bloc décodé, même pour un long MP3.
class PreviewEngine : private juce::Thread
{
public:
    struct Request
    {
        juce::String path;
        float start = 0.0f;                        // 0 à 1
        double bpm = 0.0;                          // 0 : inconnu, donc jamais calé
        bool isLoop = false;
    };

    struct HostState
    {
        double bpm = 0.0, ppq = 0.0;
        bool playing = false, sync = false;
    };

    PreviewEngine();
    ~PreviewEngine() override;

    // Thread message
    void play (const Request&);
    void prefetch (const juce::StringArray& paths);
    void stop();

    bool isPlaying() const                              { return playing.load(); }
    float getProgress() const                           { return progress.load(); }
    std::shared_ptr<const Waveform> getWaveform() const;
    juce::String takeError();

    // Thread audio
    void prepare (double sampleRate);
    void render (juce::AudioBuffer<float>& output, float gain, bool loop, const HostState&);

private:
    struct Clip : juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<Clip>;
        juce::String path;
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        std::atomic<int> available { 0 };          // échantillons déjà décodés
        std::shared_ptr<const Waveform> waveform;  // protégé par requestLock

        int length() const                              { return audio.getNumSamples(); }
        bool isComplete() const                         { return available.load() == length(); }
    };

    struct Voice
    {
        Clip::Ptr clip;
        double position = 0.0, played = 0.0;
        double bpm = 0.0, beats = 0.0;
        float fade = 1.0f, fadeStep = 0.0f;
        bool locked = false;
    };

    void run() override;
    Clip::Ptr findPlayable (const juce::String& path);
    Clip::Ptr decode (const Request&, int requestId, bool playWhenReady);
    void trimCache();
    void send (Clip*, const Request&);
    bool renderVoice (Voice&, juce::AudioBuffer<float>&, double step, bool wrap, float startGain, float gainStep) const;
    void fadeOutCurrent();

    juce::AudioFormatManager formats;

    juce::CriticalSection requestLock;             // jamais pris par le thread audio
    Request wanted;
    juce::String error;
    juce::StringArray prefetchPaths;
    std::shared_ptr<const Waveform> shownWaveform;
    std::atomic<int> requestCounter { 0 };

    // Tout clip visible du thread audio reste aussi dans le cache : le thread
    // audio ne libère donc jamais de mémoire.
    std::vector<Clip::Ptr> cache;
    Clip::Ptr decoding;

    juce::SpinLock commandLock;                    // le thread audio fait seulement un "try"
    Voice command;
    bool hasCommand = false;

    Voice current, fading;
    double hostRate = 44100.0;
    float lastGain = 0.0f;
    std::atomic<bool> playing { false };
    std::atomic<float> progress { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PreviewEngine)
};
