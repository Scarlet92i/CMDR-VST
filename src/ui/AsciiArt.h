// Dessins ASCII : ceux du dossier ascii/ du projet sont intégrés au plugin,
// et ceux de Documents/CMDR/ascii sur ton PC sont lus en plus (ils
// remplacent un dessin du même nom). Pas besoin de recompiler pour essayer.
#pragma once

#include <juce_core/juce_core.h>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace cmdr
{
class AsciiArtLibrary
{
public:
    AsciiArtLibrary();

    void reload();
    std::optional<std::string> find (const std::string& name) const;
    std::vector<std::string> names() const;

    static juce::File userFolder();

private:
    std::map<std::string, std::string> art;
};
} // namespace cmdr
