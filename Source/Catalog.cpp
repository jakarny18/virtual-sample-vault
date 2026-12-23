#include "Catalog.h"
#include <algorithm>
#include <cstring>
#include <numeric>

namespace
{
    juce::String toString (std::string_view s) { return juce::String::fromUTF8 (s.data(), (int) s.size()); }

    // Lettre de base des caractères latins accentués U+00C0 à U+017F ('\0' : garder tel quel).
    char baseLetter (juce::juce_wchar c)
    {
        static const char table[] =
            "aaaaaaaceeeeiiii"
            "dnooooo\0ouuuuy\0s"
            "aaaaaaaceeeeiiii"
            "dnooooo\0ouuuuy\0y"
            "aaaaaaccccccccdd"
            "ddeeeeeeeeeegggg"
            "gggghhhhiiiiiiii"
            "iiiijjkkklllllll"
            "lllnnnnnnnnnoooo"
            "oooorrrrrrssssss"
            "ssttttttuuuuuuuu"
            "uuuuwwyyyzzzzzzs";
        static_assert (sizeof (table) >= 0x180 - 0xC0);
        return c >= 0xC0 && c < 0x180 ? table[c - 0xC0] : '\0';
    }

    juce::uint64 checksum (const char* data, size_t size)
    {
        juce::uint64 h = 0xcbf29ce484222325ull ^ size;

        while (size > 0)
        {
            juce::uint64 word = 0;
            const auto n = std::min (size, sizeof (word));
            std::memcpy (&word, data, n);
            h = (h ^ word) * 0x100000001b3ull;
            h ^= h >> 29;
            data += n;
            size -= n;
        }

        return h;
    }
}

std::string foldText (std::string_view text)
{
    std::string out;
    out.reserve (text.size());

    for (size_t i = 0; i < text.size();)
    {
        const auto c = (unsigned char) text[i];

        if (c < 0x80)
        {
            out += (char) (c >= 'A' && c <= 'Z' ? c + 32 : c);
            ++i;
            continue;
        }

        // Un caractère UTF-8 complet
        size_t length = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        length = std::min (length, text.size() - i);

        if (length == 2)
        {
            const auto code = (juce::juce_wchar) (((c & 0x1F) << 6) | ((unsigned char) text[i + 1] & 0x3F));

            if (code >= 0x300 && code < 0x370)          // accent combinant (noms venant de macOS)
            {
                i += length;
                continue;
            }

            if (const char base = baseLetter (code))
            {
                out += base;
                i += length;
                continue;
            }
        }

        out += toString (text.substr (i, length)).toLowerCase().toStdString();
        i += length;
    }

    return out;
}

int compareNatural (std::string_view a, std::string_view b)
{
    const auto digit = [] (char c) { return c >= '0' && c <= '9'; };
    size_t i = 0, j = 0;

    while (i < a.size() && j < b.size())
    {
        if (digit (a[i]) && digit (b[j]))
        {
            while (i < a.size() && a[i] == '0') ++i;
            while (j < b.size() && b[j] == '0') ++j;
            const auto si = i, sj = j;
            while (i < a.size() && digit (a[i])) ++i;
            while (j < b.size() && digit (b[j])) ++j;

            if (i - si != j - sj)
                return i - si < j - sj ? -1 : 1;

            if (const int c = a.substr (si, i - si).compare (b.substr (sj, j - sj)); c != 0)
                return c;
        }
        else
        {
            if (a[i] != b[j])
                return (unsigned char) a[i] < (unsigned char) b[j] ? -1 : 1;
            ++i;
            ++j;
        }
    }

    return (int) (i < a.size()) - (int) (j < b.size());
}

//==============================================================================
juce::String Catalog::displayName (int row) const
{
    const auto name = fileName (row);
    return toString (name.substr (0, name.size() - files[(size_t) row].extensionSize));
}

juce::String Catalog::path (int row) const
{
    const auto& folder = folderOf (row).path;
    std::string result;
    const auto name = fileName (row);
    result.reserve (folder.size() + name.size() + 1);
    result += folder;

    if (result.empty() || result.back() != (char) juce::File::getSeparatorChar())     // "C:\" en a déjà un
        result += (char) juce::File::getSeparatorChar();

    result += name;
    return toString (result);
}

int Catalog::find (const juce::String& fullPath) const
{
    const auto file = juce::File::createFileWithoutCheckingPath (fullPath);
    const auto folder = folderLookup.find (file.getParentDirectory().getFullPathName().toStdString());

    if (folder == folderLookup.end())
        return -1;

    const auto name = file.getFileName().toStdString();
    const auto& f = folders[folder->second];

    for (auto row = f.firstRow; row < f.firstRow + f.count; ++row)
        if (fileName ((int) row) == name)
            return (int) row;

    return -1;
}

const Catalog::Folder* Catalog::findFolder (const std::string& folderPath) const
{
    const auto it = folderLookup.find (folderPath);
    return it != folderLookup.end() ? &folders[it->second] : nullptr;
}

size_t Catalog::memoryUsage() const
{
    size_t total = names.capacity() + searches.capacity() + files.capacity() * sizeof (File)
                     + byName.capacity() * sizeof (juce::uint32) + folders.capacity() * sizeof (Folder);
    for (const auto& f : folders)
        total += 2 * f.path.capacity() + f.search.capacity() + 96;
    return total;
}

juce::uint32 Catalog::addRoot (const juce::String& path)
{
    roots.push_back (path.toStdString());
    return (juce::uint32) roots.size() - 1;
}

void Catalog::addFolder (const juce::String& path, juce::uint32 root)
{
    // Un dossier sans fichier audio n'a pas besoin d'exister dans le catalogue.
    if (! folders.empty() && folders.back().count == 0)
        folders.pop_back();

    Folder f;
    f.path = path.toStdString();
    f.root = root;
    f.firstRow = (juce::uint32) files.size();
    folders.push_back (std::move (f));
}

void Catalog::addFile (std::string_view name, juce::int64 size, juce::int64 modified)
{
    jassert (name.size() < 65536);
    File f;
    f.size = size;
    f.modified = modified;
    f.nameStart = (juce::uint32) names.size();
    f.nameSize = (juce::uint16) name.size();
    f.folder = (juce::uint32) folders.size() - 1;

    const auto dot = name.rfind ('.');
    f.extensionSize = dot == std::string_view::npos ? (juce::uint8) 0
                                                    : (juce::uint8) std::min<size_t> (255, name.size() - dot);
    names += name;
    files.push_back (f);
    ++folders.back().count;
}

void Catalog::finish()
{
    if (! folders.empty() && folders.back().count == 0)
        folders.pop_back();

    names.shrink_to_fit();
    files.shrink_to_fit();
    buildDerivedData (false);
}

void Catalog::buildDerivedData (bool alreadySorted)
{
    searches.clear();
    searches.reserve (names.size());

    for (size_t i = 0; i < files.size(); ++i)
    {
        auto& f = files[i];
        const auto name = fileName ((int) i);
        const auto folded = foldText (name.substr (0, name.size() - f.extensionSize));
        f.searchStart = (juce::uint32) searches.size();
        f.searchSize = (juce::uint16) std::min<size_t> (65535, folded.size());
        searches.append (folded, 0, f.searchSize);
    }

    if (! alreadySorted)
    {
        byName.resize (files.size());
        std::iota (byName.begin(), byName.end(), 0u);
        std::sort (byName.begin(), byName.end(), [this] (juce::uint32 a, juce::uint32 b)
        {
            const int c = compareNatural (searchText ((int) a), searchText ((int) b));
            return c != 0 ? c < 0 : a < b;
        });
    }

    for (size_t i = 0; i < byName.size(); ++i)
        files[byName[i]].rank = (juce::uint32) i;

    folderLookup.clear();
    std::vector<juce::uint32> folderOrder (folders.size());
    std::iota (folderOrder.begin(), folderOrder.end(), 0u);
    std::vector<std::string> foldedNames;

    for (size_t i = 0; i < folders.size(); ++i)
    {
        auto& f = folders[i];
        const auto separator = f.path.find_last_of ("/\\");
        const auto name = separator == std::string::npos || separator + 1 == f.path.size() ? f.path : f.path.substr (separator + 1);
        f.name = toString (name);
        foldedNames.push_back (foldText (name));

        // Le nom de la racine compte aussi : on repart de son dossier parent.
        const auto& root = roots[f.root];
        const auto rootSeparator = root.find_last_of ("/\\", root.empty() ? 0 : root.size() - 1);
        const auto start = rootSeparator == std::string::npos ? 0 : rootSeparator + 1;
        f.search = foldText (std::string_view (f.path).substr (std::min (start, f.path.size())));
        folderLookup.emplace (f.path, (juce::uint32) i);
    }

    std::sort (folderOrder.begin(), folderOrder.end(), [&] (juce::uint32 a, juce::uint32 b)
    {
        const int c = compareNatural (foldedNames[a], foldedNames[b]);
        return c != 0 ? c < 0 : a < b;
    });

    // Deux dossiers homonymes ("Kicks") partagent le même rang : leurs samples se mélangent par nom.
    juce::uint32 rank = 0;
    for (size_t i = 0; i < folderOrder.size(); ++i)
    {
        if (i > 0 && foldedNames[folderOrder[i]] != foldedNames[folderOrder[i - 1]])
            ++rank;
        folders[folderOrder[i]].rank = rank;
    }
}

bool Catalog::sameFilesAs (const Catalog& other) const
{
    if (roots != other.roots || names != other.names || files.size() != other.files.size()
         || folders.size() != other.folders.size())
        return false;

    for (size_t i = 0; i < folders.size(); ++i)
        if (folders[i].path != other.folders[i].path || folders[i].count != other.folders[i].count
             || folders[i].root != other.folders[i].root)
            return false;

    for (size_t i = 0; i < files.size(); ++i)
        if (files[i].size != other.files[i].size || files[i].modified != other.files[i].modified
             || files[i].nameSize != other.files[i].nameSize)
            return false;

    return true;
}

//==============================================================================
namespace
{
    constexpr juce::uint32 indexMagic = 0x49535659, indexVersion = 1;   // "YVSI"

    struct Writer
    {
        std::string data;

        template <typename T> void value (const T& v)
        {
            static_assert (std::is_trivially_copyable_v<T>);
            data.append (reinterpret_cast<const char*> (&v), sizeof (T));
        }

        void text (std::string_view s)
        {
            value ((juce::uint32) s.size());
            data.append (s);
        }

        template <typename T> void array (const std::vector<T>& v)
        {
            static_assert (std::is_trivially_copyable_v<T>);
            value ((juce::uint32) v.size());
            if (! v.empty())
                data.append (reinterpret_cast<const char*> (v.data()), v.size() * sizeof (T));
        }
    };

    // Chaque lecture vérifie les limites : un fichier abîmé donne ok = false, jamais un crash.
    struct Reader
    {
        const char* data;
        size_t left;
        bool ok = true;

        bool take (void* target, size_t n)
        {
            if (! ok || n > left)
                return ok = false;
            if (n > 0)
                std::memcpy (target, data, n);
            data += n;
            left -= n;
            return true;
        }

        template <typename T> T value()
        {
            T v {};
            take (&v, sizeof (T));
            return v;
        }

        std::string text()
        {
            const auto n = value<juce::uint32>();
            std::string s;
            if (ok && n <= left)
            {
                s.assign (data, n);
                data += n;
                left -= n;
            }
            else
                ok = false;
            return s;
        }

        template <typename T> void array (std::vector<T>& v)
        {
            const auto n = value<juce::uint32>();
            if (! ok || (juce::uint64) n * sizeof (T) > left)
            {
                ok = false;
                return;
            }
            v.resize (n);
            take (v.data(), n * sizeof (T));
        }
    };

    // Forme stockée d'un fichier : sans remplissage ni valeur recalculable.
    struct StoredFile
    {
        juce::int64 size, modified;
        juce::uint32 nameSize, extensionSize;
    };
    static_assert (sizeof (StoredFile) == 24 && sizeof (Meta) == 16);
}

bool IndexFile::save (const juce::File& target, const Index& index)
{
    const auto& c = *index.catalog;
    jassert (index.meta.size() == c.files.size());

    Writer w;
    w.data.reserve (c.names.size() + c.files.size() * 46 + 4096);
    w.value (indexMagic);
    w.value (indexVersion);
    w.value ((juce::uint32) c.roots.size());
    for (const auto& r : c.roots)
        w.text (r);

    w.value ((juce::uint32) c.folders.size());
    for (const auto& f : c.folders)
    {
        w.text (f.path);
        w.value (f.root);
        w.value (f.count);
    }

    std::vector<StoredFile> stored;
    stored.reserve (c.files.size());
    for (const auto& f : c.files)
        stored.push_back ({ f.size, f.modified, f.nameSize, f.extensionSize });

    w.array (stored);
    w.text (c.names);
    w.array (c.byName);
    w.array (index.meta);
    w.value (checksum (w.data.data(), w.data.size()));

    target.getParentDirectory().createDirectory();
    juce::TemporaryFile temp (target);
    {
        juce::FileOutputStream out (temp.getFile());
        if (out.failedToOpen() || ! out.write (w.data.data(), w.data.size()))
            return false;
        out.flush();
        if (out.getStatus().failed())
            return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

std::unique_ptr<Index> IndexFile::load (const juce::File& source)
{
    juce::MemoryBlock block;

    if (! source.existsAsFile() || ! source.loadFileAsData (block) || block.getSize() < 16)
        return {};

    const auto* bytes = static_cast<const char*> (block.getData());
    const auto size = block.getSize() - sizeof (juce::uint64);
    juce::uint64 expected = 0;
    std::memcpy (&expected, bytes + size, sizeof (expected));

    if (checksum (bytes, size) != expected)
        return {};

    Reader r { bytes, size };

    if (r.value<juce::uint32>() != indexMagic || r.value<juce::uint32>() != indexVersion)
        return {};

    auto catalog = std::make_shared<Catalog>();
    auto& c = *catalog;

    for (auto n = r.value<juce::uint32>(); r.ok && n > 0; --n)
        c.roots.push_back (r.text());

    juce::uint64 row = 0;
    for (auto n = r.value<juce::uint32>(); r.ok && n > 0; --n)
    {
        Catalog::Folder f;
        f.path = r.text();
        f.root = r.value<juce::uint32>();
        f.count = r.value<juce::uint32>();
        f.firstRow = (juce::uint32) row;
        row += f.count;

        if (f.root >= c.roots.size())
            return {};

        c.folders.push_back (std::move (f));
    }

    std::vector<StoredFile> stored;
    auto index = std::make_unique<Index>();
    r.array (stored);
    c.names = r.text();
    r.array (c.byName);
    r.array (index->meta);

    if (! r.ok || row != stored.size() || c.byName.size() != stored.size() || index->meta.size() != stored.size())
        return {};

    c.files.reserve (stored.size());
    juce::uint64 nameStart = 0;

    for (juce::uint32 folder = 0; folder < c.folders.size(); ++folder)
    {
        for (juce::uint32 i = 0; i < c.folders[folder].count; ++i)
        {
            const auto& s = stored[c.files.size()];

            if (s.nameSize > 65535 || s.extensionSize > std::min<juce::uint32> (255, s.nameSize)
                 || nameStart + s.nameSize > c.names.size() || c.byName[c.files.size()] >= stored.size())
                return {};

            Catalog::File f;
            f.size = s.size;
            f.modified = s.modified;
            f.nameStart = (juce::uint32) nameStart;
            f.nameSize = (juce::uint16) s.nameSize;
            f.extensionSize = (juce::uint8) s.extensionSize;
            f.folder = folder;
            nameStart += s.nameSize;
            c.files.push_back (f);
        }
    }

    for (const auto& m : index->meta)
        if (m.key >= Key::count || (int) m.category >= numCategories || m.state > Meta::unreadable)
            return {};

    c.buildDerivedData (true);
    index->catalog = std::move (catalog);
    return index;
}
