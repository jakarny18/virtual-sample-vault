#include "NameParser.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
    bool isDigit (char c) { return c >= '0' && c <= '9'; }
    bool isLower (char c) { return c >= 'a' && c <= 'z'; }
    bool isUpper (char c) { return c >= 'A' && c <= 'Z'; }

    std::string lower (std::string s)
    {
        for (auto& c : s)
            if (isUpper (c))
                c = (char) (c + 32);
        return s;
    }

    // Découpe sur les séparateurs, en gardant le point décimal de "174.5".
    std::vector<std::string> splitTokens (std::string_view s)
    {
        std::vector<std::string> out;
        std::string current;

        for (size_t i = 0; i < s.size(); ++i)
        {
            const char c = s[i];
            const bool decimalPoint = c == '.' && i > 0 && i + 1 < s.size()
                                       && isDigit (s[i - 1]) && isDigit (s[i + 1]);

            if (! decimalPoint && std::string_view (" _-.,()[]{}+&~'").find (c) != std::string_view::npos)
            {
                if (! current.empty())
                    out.push_back (current);
                current.clear();
            }
            else
            {
                current += c;
            }
        }

        if (! current.empty())
            out.push_back (current);

        return out;
    }

    // Découpe aussi entre lettres et chiffres et sur le camelCase : "OpenHat01" -> open, hat, 01.
    std::vector<std::string> splitWords (std::string_view s)
    {
        std::vector<std::string> out;

        for (const auto& token : splitTokens (s))
        {
            std::string current;

            for (char c : token)
            {
                if (! current.empty())
                {
                    const char previous = current.back();

                    if (isDigit (previous) != isDigit (c) || (isLower (previous) && isUpper (c)))
                    {
                        out.push_back (lower (current));
                        current.clear();
                    }
                }
                current += c;
            }

            if (! current.empty())
                out.push_back (lower (current));
        }

        return out;
    }

    //==========================================================================
    bool parseNumber (const std::string& s, double& value)
    {
        if (s.empty() || ! isDigit (s.front()) || ! isDigit (s.back()))
            return false;

        for (char c : s)
            if (! isDigit (c) && c != '.')
                return false;

        value = juce::String (s).getDoubleValue();
        return true;
    }

    // Une boucle bien coupée dure un nombre pair de temps à son tempo.
    // Tolérance de 60 ms : l'encodage MP3 ajoute un peu de silence.
    bool durationMatches (double seconds, double bpm)
    {
        const double pairs = seconds * bpm / 120.0;
        return pairs > 0.9 && std::abs (pairs - std::round (pairs)) * 120.0 / bpm < 0.06;
    }

    double findBpm (const std::vector<std::string>& tokens, double duration, int& tokenIndex)
    {
        const auto plausible = [] (double v) { return v >= 40.0 && v <= 260.0; };
        const int count = (int) tokens.size();
        double value = 0.0;

        // 1) Mention explicite : "120bpm", "120 BPM", "bpm120", "BPM 120"
        for (int i = 0; i < count; ++i)
        {
            const auto t = lower (tokens[(size_t) i]);
            const auto pos = t.find ("bpm");

            if (pos == std::string::npos)
                continue;

            auto start = pos;
            while (start > 0 && (isDigit (t[start - 1]) || t[start - 1] == '.'))
                --start;

            auto end = pos + 3;
            while (end < t.size() && (isDigit (t[end]) || t[end] == '.'))
                ++end;

            tokenIndex = i;

            if (parseNumber (t.substr (start, pos - start), value) && plausible (value))   return value;
            if (parseNumber (t.substr (pos + 3, end - pos - 3), value) && plausible (value)) return value;

            if (i > 0 && parseNumber (tokens[(size_t) i - 1], value) && plausible (value))
            {
                tokenIndex = i - 1;
                return value;
            }

            if (i + 1 < count && parseNumber (tokens[(size_t) i + 1], value) && plausible (value))
            {
                tokenIndex = i + 1;
                return value;
            }
        }

        tokenIndex = -1;

        if (duration < oneShotMaxSeconds)
            return 0.0;

        // 2) Nombre isolé dans une boucle. Confirmé par la durée, ou bien à
        //    trois chiffres et pas en fin de nom (sinon c'est souvent un numéro).
        for (const bool requireMatch : { true, false })
        {
            for (int i = 0; i < count; ++i)
            {
                const auto& t = tokens[(size_t) i];

                if (t.front() == '0' || ! parseNumber (t, value) || value < 60.0 || value > 200.0)
                    continue;

                if (requireMatch ? durationMatches (duration, value)
                                 : (value >= 100.0 && i + 1 < count))
                {
                    tokenIndex = i;
                    return value;
                }
            }
        }

        return 0.0;
    }

    //==========================================================================
    enum class Mode { none, major, minor };

    Mode modeFromWord (const std::string& word)
    {
        const auto w = lower (word);
        if (w == "min" || w == "minor" || w == "mineur") return Mode::minor;
        if (w == "maj" || w == "major" || w == "majeur") return Mode::major;
        return Mode::none;
    }

    juce::uint8 findKey (const std::vector<std::string>& tokens, int bpmToken)
    {
        const int count = (int) tokens.size();

        // Les indices sûrs d'abord ("F#m", "Amin"), puis la lettre seule à côté du BPM ("C_120").
        for (const bool strict : { true, false })
        {
            for (int i = 0; i < count; ++i)
            {
                const auto& t = tokens[(size_t) i];
                const char letter = t.front();
                const char root = isLower (letter) ? (char) (letter - 32) : letter;

                if (root < 'A' || root > 'G')
                    continue;

                auto rest = t.substr (1);
                char accidental = '\0';

                if (! rest.empty() && (rest.front() == '#' || rest.front() == 'b'))
                {
                    accidental = rest.front();
                    rest = rest.substr (1);
                }
                else if (lower (rest).rfind ("sharp", 0) == 0) { accidental = '#'; rest = rest.substr (5); }
                else if (lower (rest).rfind ("flat", 0) == 0)  { accidental = 'b'; rest = rest.substr (4); }

                const bool uppercase = isUpper (letter);
                auto mode = modeFromWord (rest);
                bool accept = mode != Mode::none;

                if (! accept && rest == "m" && uppercase)
                {
                    mode = Mode::minor;
                    accept = true;
                }

                if (! accept && rest.empty())
                {
                    if (i + 1 < count)
                        mode = modeFromWord (tokens[(size_t) i + 1]);

                    accept = mode != Mode::none || (accidental != '\0' && uppercase);

                    if (! accept && ! strict && uppercase && bpmToken >= 0)
                        accept = std::abs (i - bpmToken) == 1;
                }

                // Note avec octave ("F#2") : sans altération, "B2" est plutôt un numéro.
                if (! accept && uppercase && accidental != '\0' && rest.size() == 1 && isDigit (rest.front()))
                    accept = true;

                if (accept)
                    return Key::make (root, accidental, mode == Mode::minor);
            }
        }

        return 0;
    }

    //==========================================================================
    struct Rule
    {
        Category category;
        std::vector<std::string> parts;   // reconnus n'importe où dans le texte
        std::vector<std::string> words;   // reconnus seulement comme mot entier
    };

    const std::vector<Rule>& rules()
    {
        // L'ordre compte : "808 Kick" est un Kick, "Bass Vocal" un Vocal.
        static const std::vector<Rule> list
        {
            { Category::kick,  { "kick", "bassdrum", "bass drum" },              { "bd", "kik", "kck" } },
            { Category::snare, { "snare" },                                      { "sd", "snr", "snares" } },
            { Category::clap,  { "clap" },                                       { "cp", "clp", "snap", "snaps" } },
            { Category::hat,   { "hihat", "hi hat", "openhat", "closedhat" },    { "hat", "hats", "hh", "oh", "ch", "chh", "ohh" } },
            { Category::vocal, { "vocal", "acapella", "acappella", "adlib" },    { "vox", "voice", "voices", "vocals", "choir", "chant", "vocoder" } },
            { Category::perc,  { "percu", "shaker", "tambour", "conga", "bongo", "cowbell", "cymbal", "rimshot", "djembe", "timbale" },
                               { "perc", "percs", "tom", "toms", "rim", "rims", "ride", "rides", "crash", "crashes", "tamb", "clave", "claves", "triangle", "tabla" } },
            { Category::fx,    { "riser", "uplifter", "downlifter", "whoosh", "foley", "ambien", "atmos", "transition", "explosion" },
                               { "fx", "sfx", "impact", "impacts", "sweep", "sweeps", "noise", "glitch", "drone", "texture", "textures" } },
            { Category::bass,  { "bass", "reese" },                              { "808", "808s", "sub", "subs" } },
            { Category::synth, { "synth", "pluck", "piano", "rhodes", "melod" }, { "lead", "leads", "pad", "pads", "arp", "arps", "chord", "chords", "keys", "stab", "stabs", "organ", "strings", "bells", "bell" } },
            { Category::perc,  { "drumloop", "breakbeat", "toploop" },           { "drum", "drums", "break", "breaks", "beat", "beats", "groove" } }
        };
        return list;
    }

}

NameParser::Music NameParser::parseMusic (std::string_view name, double duration)
{
    const auto tokens = splitTokens (name);
    int bpmToken = -1;
    Music m;
    m.bpm = findBpm (tokens, duration, bpmToken);
    m.key = findKey (tokens, bpmToken);
    return m;
}

int NameParser::guessCategory (std::string_view text)
{
    const auto words = splitWords (text);
    std::string joined;

    for (const auto& w : words)
        joined += (joined.empty() ? "" : " ") + w;

    for (const auto& rule : rules())
    {
        for (const auto& part : rule.parts)
            if (joined.find (part) != std::string::npos)
                return (int) rule.category;

        for (const auto& word : rule.words)
            if (std::find (words.begin(), words.end(), word) != words.end())
                return (int) rule.category;
    }

    return -1;
}
