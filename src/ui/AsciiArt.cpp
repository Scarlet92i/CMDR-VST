#include "AsciiArt.h"

#include "CmdrAssets.h"

namespace cmdr
{
AsciiArtLibrary::AsciiArtLibrary()
{
    reload();
}

juce::File AsciiArtLibrary::userFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("CMDR").getChildFile ("ascii");
}

void AsciiArtLibrary::reload()
{
    art.clear();

    for (int i = 0; i < CmdrAssets::namedResourceListSize; ++i)
    {
        const juce::String file (CmdrAssets::originalFilenames[i]);
        if (! file.endsWithIgnoreCase (".txt"))
            continue;

        int size = 0;
        if (const auto* data = CmdrAssets::getNamedResource (CmdrAssets::namedResourceList[i], size))
            art[file.upToLastOccurrenceOf (".", false, false).toLowerCase().toStdString()] = std::string (data, (size_t) size);
    }

    const auto folder = userFolder();
    if (folder.isDirectory())
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.txt"))
            art[f.getFileNameWithoutExtension().toLowerCase().toStdString()] = f.loadFileAsString().toStdString();
}

std::optional<std::string> AsciiArtLibrary::find (const std::string& name) const
{
    const auto it = art.find (juce::String (name).toLowerCase().toStdString());
    if (it == art.end())
        return std::nullopt;
    return it->second;
}

std::vector<std::string> AsciiArtLibrary::names() const
{
    std::vector<std::string> out;
    for (const auto& [name, content] : art)
        out.push_back (name);
    return out;
}
} // namespace cmdr
