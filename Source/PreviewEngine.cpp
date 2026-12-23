#include "PreviewEngine.h"
#include "SampleData.h"
#include <cmath>

namespace
{
    constexpr double maxPreviewSeconds = 180.0;
    constexpr size_t maxCacheBytes = 96u * 1024u * 1024u, maxCacheClips = 32;
    constexpr double fadeSeconds = 0.005, maxDriftSeconds = 0.02;
    constexpr int firstBlock = 16384, blockSize = 65536;
}

PreviewEngine::PreviewEngine() : juce::Thread ("VSV preview loader")
{
    registerReadableFormats (formats);
    startThread();
}

PreviewEngine::~PreviewEngine()
{
    ++requestCounter;
    signalThreadShouldExit();
    notify();
    stopThread (5000);
}

//==============================================================================
void PreviewEngine::play (const Request& request)
{
    Clip::Ptr clip;

    {
        const juce::ScopedLock sl (requestLock);
        clip = findPlayable (request.path);

        if (clip != decoding || clip == nullptr)
            ++requestCounter;            // interrompt le décodage en cours, sauf si c'est justement ce fichier

        wanted = clip == nullptr ? request : Request();

        if (clip != nullptr)
            shownWaveform = clip->waveform;
    }

    if (clip != nullptr)
        send (clip.get(), request);
    else
        notify();
}

void PreviewEngine::prefetch (const juce::StringArray& paths)
{
    {
        const juce::ScopedLock sl (requestLock);
        prefetchPaths = paths;
    }
    notify();
}

void PreviewEngine::stop()
{
    ++requestCounter;
    {
        const juce::ScopedLock sl (requestLock);
        wanted = {};
    }
    send (nullptr, {});
}

juce::String PreviewEngine::takeError()
{
    const juce::ScopedLock sl (requestLock);
    return std::exchange (error, {});
}

std::shared_ptr<const Waveform> PreviewEngine::getWaveform() const
{
    const juce::ScopedLock sl (requestLock);
    return shownWaveform;
}

void PreviewEngine::send (Clip* clip, const Request& request)
{
    Voice v;

    if (clip != nullptr)
    {
        v.clip = clip;
        v.position = juce::jlimit (0.0, 1.0, (double) request.start) * clip->length();
        v.bpm = request.bpm;

        if (request.isLoop && request.bpm > 0.0)
            v.beats = std::round (clip->length() / clip->sampleRate * request.bpm / 60.0);
    }

    const juce::SpinLock::ScopedLockType sl (commandLock);
    command = v;
    hasCommand = true;
}

//==============================================================================
// Appelé avec requestLock pris. Un décodage interrompu ne compte pas.
PreviewEngine::Clip::Ptr PreviewEngine::findPlayable (const juce::String& path)
{
    for (size_t i = 0; i < cache.size(); ++i)
    {
        if (cache[i]->path == path && (cache[i]->isComplete() || (cache[i] == decoding && decoding->available.load() > 0)))
        {
            auto clip = cache[i];
            cache.erase (cache.begin() + (std::ptrdiff_t) i);   // le plus récent va à la fin
            cache.push_back (clip);
            return clip;
        }
    }

    return {};
}

void PreviewEngine::trimCache()
{
    const auto bytesOf = [] (const Clip::Ptr& c)
    {
        return (size_t) c->audio.getNumChannels() * (size_t) c->length() * sizeof (float);
    };

    size_t bytes = 0;
    for (const auto& c : cache)
        bytes += bytesOf (c);

    for (size_t i = 0; i < cache.size();)
    {
        const bool unused = cache[i]->getReferenceCount() == 1;        // plus tenu que par le cache

        if (unused && (bytes > maxCacheBytes || cache.size() > maxCacheClips || ! cache[i]->isComplete()))
        {
            bytes -= bytesOf (cache[i]);
            cache.erase (cache.begin() + (std::ptrdiff_t) i);
        }
        else
        {
            ++i;
        }
    }
}

PreviewEngine::Clip::Ptr PreviewEngine::decode (const Request& request, int requestId, bool playWhenReady)
{
    const auto reader = openReadOnly (formats, juce::File (request.path), blockSize);

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0 || reader->numChannels == 0)
        return {};

    const auto length = (int) std::min<juce::int64> (reader->lengthInSamples,
                                                     (juce::int64) (maxPreviewSeconds * std::min (reader->sampleRate, 384000.0)));

    Clip::Ptr clip = new Clip();
    clip->path = request.path;
    clip->sampleRate = reader->sampleRate;
    clip->audio.setSize (juce::jmin (2, (int) reader->numChannels), length);

    {
        const juce::ScopedLock sl (requestLock);
        cache.push_back (clip);
        decoding = clip;
        trimCache();
    }

    auto waveform = std::make_shared<Waveform>();
    waveform->path = request.path;
    bool sent = ! playWhenReady;

    for (int pos = 0; pos < length;)
    {
        if (threadShouldExit() || requestCounter.load() != requestId)
            break;

        const int n = juce::jmin (pos == 0 ? firstBlock : blockSize, length - pos);
        reader->read (&clip->audio, pos, n, pos, true, true);

        // Crêtes des colonnes désormais complètes
        const int ready = pos + n;
        auto next = std::make_shared<Waveform> (*waveform);

        for (; next->binsReady < Waveform::numBins; ++next->binsReady)
        {
            const auto bin = (juce::int64) next->binsReady;
            const int from = (int) (bin * length / Waveform::numBins);
            const int to = juce::jmax (from + 1, (int) ((bin + 1) * length / Waveform::numBins));

            if (to > ready)
                break;

            juce::Range<float> range;
            for (int c = 0; c < clip->audio.getNumChannels(); ++c)
            {
                const auto r = juce::FloatVectorOperations::findMinAndMax (clip->audio.getReadPointer (c, from), to - from);
                range = c == 0 ? r : range.getUnionWith (r);
            }

            next->low[(size_t) next->binsReady] = range.getStart();
            next->high[(size_t) next->binsReady] = range.getEnd();
        }

        pos = ready;
        waveform = next;

        {
            const juce::ScopedLock sl (requestLock);

            // Affichée si c'est le fichier demandé, ou s'il l'est devenu pendant son préchargement.
            const bool shown = shownWaveform != nullptr && shownWaveform == clip->waveform;
            clip->waveform = waveform;
            clip->available.store (pos);         // le thread audio peut lire jusqu'ici

            if (shown || (! sent && requestCounter.load() == requestId))
                shownWaveform = waveform;
        }

        if (! sent && requestCounter.load() == requestId)
        {
            send (clip.get(), request);
            sent = true;
        }
    }

    const juce::ScopedLock sl (requestLock);
    decoding = nullptr;
    return clip;
}

void PreviewEngine::run()
{
    while (! threadShouldExit())
    {
        Request request;
        bool shouldPlay = false, alreadyLoaded = false;
        int id = 0;

        {
            const juce::ScopedLock sl (requestLock);
            id = requestCounter.load();
            trimCache();

            if (wanted.path.isNotEmpty())
            {
                request = std::exchange (wanted, {});
                shouldPlay = true;
            }
            else if (! prefetchPaths.isEmpty())
            {
                request.path = prefetchPaths[0];
                prefetchPaths.remove (0);
                alreadyLoaded = findPlayable (request.path) != nullptr;
            }
        }

        if (request.path.isEmpty())
        {
            wait (-1);
            continue;
        }

        if (alreadyLoaded)
            continue;

        if (decode (request, id, shouldPlay) == nullptr && shouldPlay && id == requestCounter.load())
        {
            send (nullptr, {});
            const juce::ScopedLock sl (requestLock);
            shownWaveform = nullptr;
            error = "Lecture impossible : " + juce::File (request.path).getFileName();
        }
    }
}

//==============================================================================
// Thread audio
//==============================================================================
void PreviewEngine::prepare (double sampleRate)
{
    hostRate = sampleRate > 0.0 ? sampleRate : 44100.0;
}

void PreviewEngine::fadeOutCurrent()
{
    if (current.clip != nullptr)
    {
        fading = current;
        fading.fadeStep = (float) (-1.0 / (fadeSeconds * hostRate));
    }
}

bool PreviewEngine::renderVoice (Voice& v, juce::AudioBuffer<float>& output, double step, bool wrap,
                                 float gain, float gainStep) const
{
    const auto& audio = v.clip->audio;
    const int length = v.clip->length();
    const int available = v.clip->available.load();
    const bool complete = available == length;
    const float* left = audio.getReadPointer (0);
    const float* right = audio.getReadPointer (audio.getNumChannels() > 1 ? 1 : 0);
    float* outL = output.getWritePointer (0);
    float* outR = output.getNumChannels() > 1 ? output.getWritePointer (1) : nullptr;

    const auto index = [length, wrap] (int i)
    {
        if (i < 0)       return wrap ? i + length : -1;
        if (i >= length) return wrap ? i % length : -1;
        return i;
    };

    for (int n = 0; n < output.getNumSamples(); ++n)
    {
        if (v.position >= (double) length)
        {
            if (! wrap)
                return false;

            v.position = std::fmod (v.position, (double) length);
        }

        const int i1 = (int) v.position;

        if (! complete && i1 + 2 >= available)
            return true;                 // le décodage n'est pas encore arrivé là : on attend, en silence

        const float f = (float) (v.position - i1);
        const int i0 = ! complete && i1 == 0 ? -1 : index (i1 - 1);
        const int i2 = index (i1 + 1), i3 = index (i1 + 2);

        // Interpolation cubique (Hermite) pour adapter la fréquence d'échantillonnage.
        const auto read = [&] (const float* d)
        {
            const float a = i0 >= 0 ? d[i0] : 0.0f, b = d[i1];
            const float c = i2 >= 0 ? d[i2] : 0.0f, e = i3 >= 0 ? d[i3] : 0.0f;
            const float c1 = 0.5f * (c - a);
            const float c2 = a - 2.5f * b + 2.0f * c - 0.5f * e;
            const float c3 = 0.5f * (e - a) + 1.5f * (b - c);
            return ((c3 * f + c2) * f + c1) * f + b;
        };

        const float g = gain * v.fade;
        outL[n] += read (left) * g;
        if (outR != nullptr)
            outR[n] += read (right) * g;

        gain += gainStep;
        v.position += step;
        v.played += step;

        if (! juce::exactlyEqual (v.fadeStep, 0.0f))
        {
            v.fade += v.fadeStep;

            if (v.fade <= 0.0f)
                return false;

            if (v.fade >= 1.0f)
            {
                v.fade = 1.0f;
                v.fadeStep = 0.0f;
            }
        }
    }

    return true;
}

void PreviewEngine::render (juce::AudioBuffer<float>& output, float gain, bool loop, const HostState& host)
{
    const auto fadeIn = [this] (Voice& v)
    {
        v.fade = 0.0f;
        v.fadeStep = (float) (1.0 / (fadeSeconds * hostRate));
    };

    {
        const juce::SpinLock::ScopedTryLockType sl (commandLock);

        if (sl.isLocked() && hasCommand)
        {
            hasCommand = false;
            fadeOutCurrent();                // évite le clic au changement
            current = command;
            command = {};

            if (current.position > 0.0)      // un départ au début garde l'attaque intacte
                fadeIn (current);
        }
    }

    const int samples = output.getNumSamples();

    if (samples == 0 || output.getNumChannels() == 0)
        return;

    double step = 1.0;
    bool wrap = loop, waiting = false;

    if (current.clip != nullptr)
    {
        const double length = current.clip->length(), rate = current.clip->sampleRate;
        step = rate / hostRate;

        if (host.sync && host.bpm > 0.0 && current.bpm > 0.0)
        {
            // Demi-tempo et double tempo sont équivalents : 87 BPM se cale sur 174 sans doubler la vitesse.
            double ratio = host.bpm / current.bpm, beats = current.beats;
            while (ratio > 1.5)  { ratio *= 0.5; beats *= 2.0; }
            while (ratio < 0.67) { ratio *= 2.0; beats *= 0.5; }

            step *= ratio;

            if (host.playing && beats >= 1.0)
            {
                // Projet en lecture : la boucle entre en phase avec lui, comme si elle tournait déjà.
                step = length / beats * host.bpm / 60.0 / hostRate;
                wrap = true;

                double target = std::fmod (host.ppq, beats) / beats;
                target = (target < 0.0 ? target + 1.0 : target) * length;
                double drift = std::abs (target - current.position);
                drift = std::min (drift, length - drift);

                if (! current.locked || drift > maxDriftSeconds * rate)
                {
                    if (! current.clip->isComplete() && (int) target + samples * 4 >= current.clip->available.load())
                    {
                        waiting = true;
                    }
                    else
                    {
                        if (current.locked || current.played > 0.0)
                            fadeOutCurrent();

                        current.position = target;
                        current.locked = true;

                        if (target > 0.0)
                            fadeIn (current);
                    }
                }
            }
            else
            {
                current.locked = false;
            }
        }
        else
        {
            current.locked = false;
        }
    }

    const float gainStep = (gain - lastGain) / (float) samples;

    if (fading.clip != nullptr
         && ! renderVoice (fading, output, fading.clip->sampleRate / hostRate, true, lastGain, gainStep))
        fading.clip = nullptr;

    if (current.clip != nullptr && ! waiting)
    {
        const bool alive = renderVoice (current, output, step, wrap, lastGain, gainStep);
        progress = (float) juce::jlimit (0.0, 1.0, current.position / current.clip->length());

        // Calé sur le projet mais sans "Loop" : un seul tour complet.
        if (! alive || (current.locked && ! loop && current.played >= current.clip->length()))
        {
            if (alive)
                fadeOutCurrent();
            current.clip = nullptr;
        }
    }

    lastGain = gain;
    playing = current.clip != nullptr;
}
