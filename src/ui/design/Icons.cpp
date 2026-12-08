#include "Icons.h"
#include "TuneBinaryData.h"

namespace tune::ui::icons
{
namespace
{
    struct Cache
    {
        std::map<juce::String, std::unique_ptr<juce::Drawable>> plain;      // drawn in black
        std::map<std::pair<juce::String, juce::uint32>, std::unique_ptr<juce::Drawable>> coloured;

        juce::Drawable* getPlain (const juce::String& name)
        {
            if (auto it = plain.find (name); it != plain.end())
                return it->second.get();

            std::unique_ptr<juce::Drawable> d;
            const auto filename = name + ".svg";

            for (int i = 0; i < TuneBinaryData::namedResourceListSize; ++i)
            {
                if (filename == TuneBinaryData::originalFilenames[i])
                {
                    int size = 0;
                    auto* data = TuneBinaryData::getNamedResource (TuneBinaryData::namedResourceList[i], size);
                    // Lucide strokes with "currentColor", which JUCE's SVG parser doesn't know.
                    auto svg = juce::String::fromUTF8 (data, size).replace ("currentColor", "#000000");

                    d = juce::Drawable::createFromSVGString (svg);
                    break;
                }
            }

            jassert (d != nullptr); // unknown icon name
            return (plain[name] = std::move (d)).get();
        }

        juce::Drawable* get (const juce::String& name, juce::Colour colour)
        {
            const auto key = std::make_pair (name, colour.getARGB()); // no allocation: String copies share

            if (auto it = coloured.find (key); it != coloured.end())
                return it->second.get();

            std::unique_ptr<juce::Drawable> copy;

            if (auto* p = getPlain (name))
            {
                copy = p->createCopy();
                copy->replaceColour (juce::Colours::black, colour);
            }

            // Theme and accent changes add colours; keep the cache from growing forever.
            if (coloured.size() > 512)
                coloured.clear();

            return (coloured[key] = std::move (copy)).get();
        }
    };

    Cache& cache()
    {
        static Cache c;
        return c;
    }
}

void draw (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> area, juce::Colour colour)
{
    if (auto* d = cache().get (name, colour))
        d->drawWithin (g, area, juce::RectanglePlacement::centred, 1.0f);
}

bool exists (const juce::String& name)
{
    return cache().getPlain (name) != nullptr;
}

std::unique_ptr<juce::Drawable> createAppIcon()
{
    int size = 0;

    if (auto* data = TuneBinaryData::getNamedResource ("AppIcon_svg", size))
        return juce::Drawable::createFromSVGString (juce::String::fromUTF8 (data, size));

    jassertfalse;
    return {};
}

} // namespace tune::ui::icons
