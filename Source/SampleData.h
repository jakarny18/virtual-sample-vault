#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>

// Les textes de l'interface contiennent des accents : toujours passer par utf8().
inline juce::String utf8 (const char* text) { return juce::String::fromUTF8 (text); }

// Les mêmes décodeurs partout, sans dépendre des codecs installés dans Windows.
inline void registerReadableFormats (juce::AudioFormatManager& manager)
{
    manager.registerFormat (new juce::WavAudioFormat(), true);
    manager.registerFormat (new juce::AiffAudioFormat(), false);
    manager.registerFormat (new juce::FlacAudioFormat(), false);
    manager.registerFormat (new juce::MP3AudioFormat(), false);
}

// Seul point d'accès aux fichiers audio : un flux d'entrée, donc jamais d'écriture.
// Le tampon évite des dizaines de petits accès disque pendant la lecture des en-têtes.
inline std::unique_ptr<juce::AudioFormatReader> openReadOnly (juce::AudioFormatManager& manager,
                                                              const juce::File& file, int bufferSize)
{
    auto stream = std::make_unique<juce::FileInputStream> (file);

    if (stream->failedToOpen())
        return {};

    if (auto* format = manager.findFormatForFileExtension (file.getFileExtension()))
        return std::unique_ptr<juce::AudioFormatReader> (
            format->createReaderFor (new juce::BufferedInputStream (stream.release(), bufferSize, true), true));

    return {};
}

enum class Category : juce::uint8 { kick, snare, clap, hat, perc, bass, synth, vocal, fx, other };

constexpr int numCategories = 10;

inline const juce::String& categoryName (Category c)
{
    static const std::array<juce::String, numCategories> names
        { "Kick", "Snare", "Clap", "Hat", "Perc", "Bass/808", "Synth", "Vocal", "FX", "Autre" };
    return names[(size_t) c];
}

inline Category categoryFromName (const juce::String& name)
{
    for (int i = 0; i < numCategories; ++i)
        if (categoryName ((Category) i) == name)
            return (Category) i;

    return Category::other;
}

// Sous cette durée (en secondes), un sample est un One-Shot, sinon une Loop.
constexpr float oneShotMaxSeconds = 2.5f;

// Tonalité sur un octet : 0 = inconnue, sinon 1 + note * 6 + altération * 2 + mineur.
namespace Key
{
    constexpr int count = 43;

    inline juce::uint8 make (char note, char accidental, bool minor)
    {
        const int a = accidental == '#' ? 1 : accidental == 'b' ? 2 : 0;
        return (juce::uint8) (1 + (note - 'A') * 6 + a * 2 + (minor ? 1 : 0));
    }

    inline const juce::String& name (juce::uint8 key)
    {
        static const auto names = []
        {
            std::array<juce::String, count> n;
            for (int k = 1; k < count; ++k)
            {
                const int v = k - 1, a = (v / 2) % 3;
                n[(size_t) k] = juce::String::charToString ((juce::juce_wchar) ('A' + v / 6))
                                  + (a == 1 ? "#" : a == 2 ? "b" : "") + (v % 2 != 0 ? "m" : "");
            }
            return n;
        }();

        return names[key < count ? key : 0];
    }
}

// Ce que l'utilisateur a décidé. Jamais modifié par un scan.
struct UserData
{
    bool favourite = false;
    int category = -1;                                    // -1 : catégorie devinée
    juce::StringArray tags;

    bool isEmpty() const { return ! favourite && category < 0 && tags.isEmpty(); }
};
