// SPDX-License-Identifier: MIT
#include "core/Library.hpp"

#include <algorithm>
#include <cstdio>
#include <map>

#include "core/Colors.hpp"
#include "core/Textures.hpp"

namespace sketch::library
{
    namespace
    {
        constexpr int SIZE = 256;

        struct Plain
        {
            const char* name;
            Color color;
        };
        constexpr Color rgb(std::uint32_t c, std::uint8_t a = 255) { return {static_cast<std::uint8_t>(c >> 16U), static_cast<std::uint8_t>(c >> 8U), static_cast<std::uint8_t>(c), a}; }

        // The usual colours of every day.
        constexpr Plain BASIC[] = {{"White", rgb(0xffffff)}, {"Light Gray", rgb(0xcccccc)}, {"Gray", rgb(0x8c8c8c)}, {"Dark Gray", rgb(0x505050)}, {"Black", rgb(0x181818)}, {"Red", rgb(0xc82c28)}, {"Orange", rgb(0xe88228)},
                                   {"Yellow", rgb(0xf2d03e)}, {"Lime", rgb(0xa0c63c)}, {"Green", rgb(0x3e8e4a)}, {"Teal", rgb(0x2a8c8c)}, {"Sky Blue", rgb(0x78b2de)}, {"Blue", rgb(0x305cb4)}, {"Navy", rgb(0x22305c)},
                                   {"Violet", rgb(0x7a52a4)}, {"Pink", rgb(0xe28ca8)}, {"Brown", rgb(0x7a5234)}, {"Beige", rgb(0xdeccac)}, {"Cream", rgb(0xf4ecd4)}, {"Terracotta", rgb(0xbe684a)}};
        constexpr Plain GLASS[] = {{"Clear Glass", rgb(0xbedce8, 70)}, {"Blue Glass", rgb(0x6096ce, 110)}, {"Green Glass", rgb(0x6eb08c, 110)}, {"Gray Glass", rgb(0x6e7278, 130)}, {"Bronze Glass", rgb(0x8c6a48, 130)}, {"Red Glass", rgb(0xc83c3c, 120)},
                                   {"Amber Glass", rgb(0xe8a83c, 120)}, {"Mirror Glass", rgb(0xa8bac8, 215)}};
        // What felt pens look like: strong and light.
        constexpr Plain MARKERS[] = {{"Marker Poppy", rgb(0xe8452f)}, {"Marker Coral", rgb(0xf27a62)}, {"Marker Peach", rgb(0xf8b48e)}, {"Marker Apricot", rgb(0xf9a14a)}, {"Marker Mango", rgb(0xfbbd3b)}, {"Marker Lemon", rgb(0xfbe45a)},
                                     {"Marker Straw", rgb(0xefe09a)}, {"Marker Pear", rgb(0xcfdc52)}, {"Marker Leaf", rgb(0x8fc24a)}, {"Marker Moss", rgb(0x6e8c3e)}, {"Marker Mint", rgb(0x9adcb8)}, {"Marker Jade", rgb(0x35a878)},
                                     {"Marker Lagoon", rgb(0x3bbcc0)}, {"Marker Ice", rgb(0xbfe4ee)}, {"Marker Sky", rgb(0x6fbdec)}, {"Marker Cobalt", rgb(0x2f6fd2)}, {"Marker Ink", rgb(0x2c3a78)}, {"Marker Iris", rgb(0x7b74cf)},
                                     {"Marker Lilac", rgb(0xc3a8e0)}, {"Marker Plum", rgb(0x8c4a94)}, {"Marker Orchid", rgb(0xd674bc)}, {"Marker Rose", rgb(0xf2a0b8)}, {"Marker Raspberry", rgb(0xcf3a6c)}, {"Marker Wine", rgb(0x86283c)},
                                     {"Marker Skin", rgb(0xf4cfb2)}, {"Marker Clay", rgb(0xc98a62)}, {"Marker Cocoa", rgb(0x84583c)}, {"Marker Umber", rgb(0x553c2e)}, {"Marker Warm Gray 1", rgb(0xe0dcd6)}, {"Marker Warm Gray 3", rgb(0xb6b0a8)},
                                     {"Marker Warm Gray 5", rgb(0x8a847c)}, {"Marker Warm Gray 7", rgb(0x5e5852)}, {"Marker Cool Gray 1", rgb(0xd8dde2)}, {"Marker Cool Gray 3", rgb(0xaab2ba)}, {"Marker Cool Gray 5", rgb(0x7c858e)}, {"Marker Cool Gray 7", rgb(0x50585f)}};
        // The names that CSS gives to colours.
        constexpr Plain NAMED[] = {
            {"AliceBlue", rgb(0xf0f8ff)}, {"AntiqueWhite", rgb(0xfaebd7)}, {"Aqua", rgb(0x00ffff)}, {"Aquamarine", rgb(0x7fffd4)}, {"Azure", rgb(0xf0ffff)}, {"Bisque", rgb(0xffe4c4)}, {"BlanchedAlmond", rgb(0xffebcd)}, {"BlueViolet", rgb(0x8a2be2)},
            {"BurlyWood", rgb(0xdeb887)}, {"CadetBlue", rgb(0x5f9ea0)}, {"Chartreuse", rgb(0x7fff00)}, {"Chocolate", rgb(0xd2691e)}, {"Coral", rgb(0xff7f50)}, {"CornflowerBlue", rgb(0x6495ed)}, {"Cornsilk", rgb(0xfff8dc)}, {"Crimson", rgb(0xdc143c)},
            {"DarkBlue", rgb(0x00008b)}, {"DarkCyan", rgb(0x008b8b)}, {"DarkGoldenrod", rgb(0xb8860b)}, {"DarkGreen", rgb(0x006400)}, {"DarkKhaki", rgb(0xbdb76b)}, {"DarkMagenta", rgb(0x8b008b)}, {"DarkOliveGreen", rgb(0x556b2f)}, {"DarkOrange", rgb(0xff8c00)},
            {"DarkOrchid", rgb(0x9932cc)}, {"DarkRed", rgb(0x8b0000)}, {"DarkSalmon", rgb(0xe9967a)}, {"DarkSeaGreen", rgb(0x8fbc8f)}, {"DarkSlateBlue", rgb(0x483d8b)}, {"DarkSlateGray", rgb(0x2f4f4f)}, {"DarkTurquoise", rgb(0x00ced1)}, {"DarkViolet", rgb(0x9400d3)},
            {"DeepPink", rgb(0xff1493)}, {"DeepSkyBlue", rgb(0x00bfff)}, {"DimGray", rgb(0x696969)}, {"DodgerBlue", rgb(0x1e90ff)}, {"FireBrick", rgb(0xb22222)}, {"FloralWhite", rgb(0xfffaf0)}, {"ForestGreen", rgb(0x228b22)}, {"Fuchsia", rgb(0xff00ff)},
            {"Gainsboro", rgb(0xdcdcdc)}, {"GhostWhite", rgb(0xf8f8ff)}, {"GoldYellow", rgb(0xffd700)}, {"Goldenrod", rgb(0xdaa520)}, {"GreenYellow", rgb(0xadff2f)}, {"Honeydew", rgb(0xf0fff0)}, {"HotPink", rgb(0xff69b4)}, {"IndianRed", rgb(0xcd5c5c)},
            {"Indigo", rgb(0x4b0082)}, {"Ivory", rgb(0xfffff0)}, {"Khaki", rgb(0xf0e68c)}, {"Lavender", rgb(0xe6e6fa)}, {"LavenderBlush", rgb(0xfff0f5)}, {"LawnGreen", rgb(0x7cfc00)}, {"LemonChiffon", rgb(0xfffacd)}, {"LightBlue", rgb(0xadd8e6)},
            {"LightCoral", rgb(0xf08080)}, {"LightCyan", rgb(0xe0ffff)}, {"LightGoldenrod", rgb(0xfafad2)}, {"LightGreen", rgb(0x90ee90)}, {"LightPink", rgb(0xffb6c1)}, {"LightSalmon", rgb(0xffa07a)}, {"LightSeaGreen", rgb(0x20b2aa)}, {"LightSkyBlue", rgb(0x87cefa)},
            {"LightSlateGray", rgb(0x778899)}, {"LightSteelBlue", rgb(0xb0c4de)}, {"LightYellow", rgb(0xffffe0)}, {"LimeGreen", rgb(0x32cd32)}, {"Linen", rgb(0xfaf0e6)}, {"Maroon", rgb(0x800000)}, {"MediumAquamarine", rgb(0x66cdaa)}, {"MediumBlue", rgb(0x0000cd)},
            {"MediumOrchid", rgb(0xba55d3)}, {"MediumPurple", rgb(0x9370db)}, {"MediumSeaGreen", rgb(0x3cb371)}, {"MediumSlateBlue", rgb(0x7b68ee)}, {"MediumSpringGreen", rgb(0x00fa9a)}, {"MediumTurquoise", rgb(0x48d1cc)}, {"MediumVioletRed", rgb(0xc71585)},
            {"MidnightBlue", rgb(0x191970)}, {"MintCream", rgb(0xf5fffa)}, {"MistyRose", rgb(0xffe4e1)}, {"Moccasin", rgb(0xffe4b5)}, {"NavajoWhite", rgb(0xffdead)}, {"OldLace", rgb(0xfdf5e6)}, {"Olive", rgb(0x808000)}, {"OliveDrab", rgb(0x6b8e23)},
            {"OrangeRed", rgb(0xff4500)}, {"Orchid", rgb(0xda70d6)}, {"PaleGoldenrod", rgb(0xeee8aa)}, {"PaleGreen", rgb(0x98fb98)}, {"PaleTurquoise", rgb(0xafeeee)}, {"PaleVioletRed", rgb(0xdb7093)}, {"PapayaWhip", rgb(0xffefd5)}, {"PeachPuff", rgb(0xffdab9)},
            {"Peru", rgb(0xcd853f)}, {"Plum", rgb(0xdda0dd)}, {"PowderBlue", rgb(0xb0e0e6)}, {"Purple", rgb(0x800080)}, {"RosyBrown", rgb(0xbc8f8f)}, {"RoyalBlue", rgb(0x4169e1)}, {"SaddleBrown", rgb(0x8b4513)}, {"Salmon", rgb(0xfa8072)},
            {"SandyBrown", rgb(0xf4a460)}, {"SeaGreen", rgb(0x2e8b57)}, {"Seashell", rgb(0xfff5ee)}, {"Sienna", rgb(0xa0522d)}, {"Silver", rgb(0xc0c0c0)}, {"SlateBlue", rgb(0x6a5acd)}, {"SlateGray", rgb(0x708090)}, {"SnowWhite", rgb(0xfffafa)},
            {"SpringGreen", rgb(0x00ff7f)}, {"SteelBlue", rgb(0x4682b4)}, {"Tan", rgb(0xd2b48c)}, {"Thistle", rgb(0xd8bfd8)}, {"Tomato", rgb(0xff6347)}, {"Turquoise", rgb(0x40e0d0)}, {"VioletPink", rgb(0xee82ee)}, {"Wheat", rgb(0xf5deb3)},
            {"WhiteSmoke", rgb(0xf5f5f5)}, {"YellowGreen", rgb(0x9acd32)}};

        const textures::Recipe* recipeOf(const std::string& texture)
        {
            static const std::map<std::string, const textures::Recipe*> all = [] {
                std::map<std::string, const textures::Recipe*> known;
                for (const auto& recipe : textures::recipes())
                    known.emplace(std::string(recipe.name) + ".png", &recipe);
                return known;
            }();
            const auto at = all.find(texture);
            return at == all.end() ? nullptr : at->second;
        }
    }

    const std::vector<Entry>& materials()
    {
        static const std::vector<Entry> all = [] {
            std::vector<Entry> entries;
            const auto plain = [&](const char* group, const Plain& one) { entries.push_back({group, {one.name, one.color, "", 1000, 1000}}); };
            for (const Plain& one : BASIC)
                plain("Colors", one);
            // A chart: grays, then every hue in rows from light to dark, full and dull.
            for (int i = 0; i < 12; ++i)
            {
                const auto part = static_cast<std::uint8_t>(255 - i * 255 / 11);
                char name[24];
                (void)std::snprintf(name, sizeof name, "Chart Gray %02d", i + 1);
                plain("Color Chart", {name, {part, part, part, 255}});
            }
            static constexpr const char* hues[] = {"Red", "Vermilion", "Orange", "Amber", "Yellow", "Lime", "Green", "Emerald", "Cyan", "Azure", "Blue", "Violet", "Magenta", "Rose"};
            static constexpr double angles[] = {0, 14, 28, 42, 54, 78, 120, 155, 185, 207, 228, 266, 302, 335};
            for (std::size_t h = 0; h < std::size(hues); ++h)
                for (int i = 0; i < 12; ++i)
                {
                    const bool dull = i >= 6;
                    char name[32];
                    (void)std::snprintf(name, sizeof name, "Chart %s %02d", hues[h], i + 1);
                    plain("Color Chart", {name, fromHls({angles[h], 0.88 - (i % 6) * 0.135, dull ? 0.32 : 0.82})});
                }
            for (const Plain& one : NAMED)
                plain("Named Colors", one);
            for (const Plain& one : MARKERS)
                plain("Markers", one);
            for (const Plain& one : GLASS)
                plain("Glass", one);
            for (const textures::Recipe& recipe : textures::recipes())
            {
                Color mean = textures::meanOf(recipe.painter);
                mean.a = recipe.alpha;
                entries.push_back({recipe.group, {recipe.name, mean, std::string(recipe.name) + ".png", recipe.width, recipe.height}});
            }
            return entries;
        }();
        return all;
    }

    const std::vector<std::string>& materialGroups()
    {
        static const std::vector<std::string> all{"Colors", "Color Chart", "Named Colors", "Markers", "Brick and Siding", "Concrete and Asphalt", "Stone", "Tiles", "Wood", "Roofs", "Metal", "Ground", "Plants", "Water", "Glass", "Carpet and Fabric",
                                                  "Blinds and Screens", "Fences", "Paper and Hatching"};
        return all;
    }

    const Bytes& pictureOf(const Material& material)
    {
        static const Bytes none;
        static std::map<std::string, Bytes> made;
        const auto* recipe = recipeOf(material.texture);
        if (recipe == nullptr)
            return none;
        Bytes& picture = made[material.texture];
        if (picture.empty())
            picture = encodePng(textures::paint(recipe->painter, SIZE));
        return picture;
    }

    Image thumbnailOf(const Material& material, int size)
    {
        if (const auto* recipe = recipeOf(material.texture))
        {
            Image image = textures::paint(recipe->painter, size, size < 100 ? 2 : 1);
            tint(image, material);
            return image;
        }
        Image image{size, size, {}};
        for (int i = 0; i < size * size; ++i)
            image.rgba.insert(image.rgba.end(), {material.color.r, material.color.g, material.color.b, 255});
        return image;
    }

    const std::vector<StyleEntry>& styles()
    {
        static const std::vector<StyleEntry> all = [] {
            std::vector<StyleEntry> some;
            const char *usual = "Default Styles", *assorted = "Assorted Styles", *colors = "Color Sets", *straight = "Straight Lines", *sketchy = "Sketchy Edges";
            const auto add = [&](const char* group, const char* name, const char* description, const Style& style) { some.push_back({group, name, description, style}); };

            const Style base;
            add(usual, "Default", "White faces, light gray backs and a sky", base);
            Style s = base;
            s.sky = {118, 192, 244, 255};
            s.background = {222, 236, 247, 255};
            s.ground = {155, 188, 146, 255};
            s.showGround = true;
            s.profiles = false;
            s.back = {172, 178, 208, 255};
            add(usual, "Outdoors", "White faces with bluish backs, thin edges, a sky and a green ground", s);
            Style plain = base;
            plain.showSky = false;
            add(usual, "Plain White", "Like Default, on white", plain);
            s = base;
            s.showGround = true;
            s.sky = {142, 184, 226, 255};
            s.ground = {168, 176, 148, 255};
            s.background = {232, 240, 246, 255};
            add(usual, "Sky and Ground", "A blue sky over a green ground", s);
            s = plain;
            s.faces = Style::Faces::Shaded;
            add(usual, "Shaded", "Materials as plain colors", s);
            Style hidden = plain;
            hidden.faces = Style::Faces::HiddenLine;
            hidden.profileWidth = 3;
            add(usual, "Hidden Line", "Edges only, without what is behind", hidden);
            Style mono = plain;
            mono.faces = Style::Faces::Monochrome;
            add(usual, "Monochrome", "Front and back colors, for finding turned faces", mono);
            Style wire = plain;
            wire.faces = Style::Faces::Wireframe;
            wire.profiles = false;
            add(usual, "Wireframe", "Edges without faces", wire);
            Style glass = plain;
            glass.xray = true;
            add(usual, "X-ray", "One sees through every face", glass);
            s = plain;
            s.edges = false;
            s.profiles = false;
            add(usual, "No Edges", "Faces with their materials alone", s);

            Style blueprint = hidden;
            blueprint.background = {24, 62, 122, 255};
            blueprint.edge = {232, 240, 255, 255};
            blueprint.sectionCut = blueprint.edge;
            blueprint.guides = {150, 180, 220, 255};
            blueprint.extension = true;
            add(assorted, "Blueprint", "White lines on blue", blueprint);
            s = blueprint;
            s.background = {38, 52, 46, 255};
            s.edge = {236, 238, 228, 255};
            s.sectionCut = s.edge;
            s.jitter = true;
            s.profileWidth = 4;
            add(assorted, "Chalk Board", "White chalk on a dark green board", s);
            s = base;
            s.background = {30, 34, 42, 255};
            s.sky = {54, 62, 78, 255};
            s.edge = {196, 206, 220, 255};
            s.sectionCut = s.edge;
            s.front = {92, 100, 114, 255};
            s.back = {66, 72, 84, 255};
            s.guides = {150, 160, 180, 255};
            add(assorted, "Night", "Light edges on a dark background", s);
            s = mono;
            s.front = {214, 208, 196, 255};
            s.back = {188, 180, 166, 255};
            s.background = {244, 241, 234, 255};
            s.edge = {112, 100, 86, 255};
            add(assorted, "Cardboard Model", "Everything as if cut from cardboard", s);
            s = mono;
            s.edgeColors = Style::EdgeColors::ByAxis;
            add(assorted, "Colors by Axis", "Edges in the color of the axis they are parallel to", s);
            s = plain;
            s.edgeColors = Style::EdgeColors::ByMaterial;
            s.profileWidth = 3;
            add(assorted, "Edges by Material", "Edges in the color of their material", s);
            s = hidden;
            s.background = {247, 240, 222, 255};
            s.edge = {92, 62, 40, 255};
            s.depthCue = true;
            s.depthCueWidth = 5;
            add(assorted, "Sepia", "Brown ink on old paper; what is near has thicker lines", s);
            s = glass;
            s.backEdges = true;
            s.background = {240, 246, 250, 255};
            add(assorted, "X-ray With Back Edges", "Every edge, also those behind", s);
            s = base;
            s.sky = {238, 168, 108, 255};
            s.showGround = true;
            s.ground = {104, 86, 84, 255};
            s.background = {252, 226, 190, 255};
            add(assorted, "Sunset", "A warm sky over a dark ground", s);

            struct Set
            {
                const char* name;
                Color front, back, edge, background, sky, ground;
            };
            for (const Set& set : std::initializer_list<Set>{
                     {"Sand", rgb(0xf6ecd6), rgb(0xcdb892), rgb(0x5a4a32), rgb(0xfcf8ee), rgb(0xd8c8a0), rgb(0xc8b48c)},
                     {"Sage", rgb(0xeef2e4), rgb(0xb4c4a0), rgb(0x3c4a34), rgb(0xf8faf4), rgb(0xb8ccb0), rgb(0x98aa88)},
                     {"Ocean", rgb(0xe8f2f6), rgb(0x90b8c8), rgb(0x1e3c50), rgb(0xf4fafc), rgb(0x7cb4d0), rgb(0x5a8498)},
                     {"Rose", rgb(0xfaeeee), rgb(0xd8a8ac), rgb(0x5a3038), rgb(0xfef8f8), rgb(0xe4bcc0), rgb(0xb89096)},
                     {"Lavender", rgb(0xf2effa), rgb(0xb0a4d0), rgb(0x3a3258), rgb(0xfaf9fe), rgb(0xc4bce4), rgb(0x9a92b4)},
                     {"Graphite", rgb(0xd8dade), rgb(0x8c929a), rgb(0x1a1c20), rgb(0xeceef0), rgb(0xb0b6be), rgb(0x868c94)},
                     {"Autumn", rgb(0xfaecd8), rgb(0xd49a5c), rgb(0x5c2e1a), rgb(0xfef8ee), rgb(0xe8b47c), rgb(0xa8764a)},
                     {"Mint", rgb(0xeefaf4), rgb(0x94d0b8), rgb(0x1e4a3c), rgb(0xf8fefb), rgb(0xa4dcc8), rgb(0x7cb09c)},
                     {"Contrast", rgb(0xffffff), rgb(0xffd23c), rgb(0x000000), rgb(0xffffff), rgb(0x50a0ff), rgb(0x707070)},
                 })
            {
                s = base;
                s.front = set.front;
                s.back = set.back;
                s.edge = s.sectionCut = set.edge;
                s.background = set.background;
                s.sky = set.sky;
                s.ground = set.ground;
                s.showGround = true;
                add(colors, set.name, "A set of colors for faces, edges and background", s);
            }

            for (int width = 1; width <= 7; ++width)
            {
                s = plain;
                s.profiles = width > 1;
                s.profileWidth = width;
                const std::string name = width == 1 ? "Thin Lines" : "Outlines " + std::to_string(width) + " px";
                some.push_back({straight, name, width == 1 ? "One pixel everywhere" : "Thicker lines around what stands before something else", s});
            }
            s = plain;
            s.profiles = false;
            s.depthCue = true;
            s.depthCueWidth = 6;
            add(straight, "Depth Cue", "What is near has thicker lines", s);
            s = plain;
            s.endpoints = true;
            s.endpointLength = 12;
            add(straight, "Endpoints", "Lines are thick at their ends", s);

            Style draft = hidden;
            draft.extension = true;
            draft.extensionLength = 8;
            draft.endpoints = true;
            draft.depthCue = true;
            add(sketchy, "Drawing Board", "Lines cross at the corners, as with a ruler", draft);
            Style pencil = hidden;
            pencil.jitter = true;
            pencil.extension = true;
            pencil.edge = {70, 70, 76, 255};
            pencil.background = {250, 248, 240, 255};
            add(sketchy, "Pencil", "Shaken gray lines on cream paper", pencil);
            s = pencil;
            s.faces = Style::Faces::Textured;
            s.background = {255, 255, 255, 255};
            add(sketchy, "Pencil on Color", "Shaken lines around faces with materials", s);
            s = pencil;
            s.edge = {24, 24, 28, 255};
            s.profileWidth = 5;
            s.extensionLength = 12;
            s.background = {255, 255, 255, 255};
            add(sketchy, "Thick Marker", "Broad shaken outlines", s);
            s = pencil;
            s.edge = {38, 66, 140, 255};
            s.profileWidth = 2;
            s.background = {252, 252, 255, 255};
            add(sketchy, "Ball Pen", "Thin blue lines", s);
            s = pencil;
            s.edge = {150, 58, 40, 255};
            s.extensionLength = 16;
            s.background = {246, 236, 220, 255};
            add(sketchy, "Red Chalk", "Red-brown lines on warm paper", s);
            s = pencil;
            s.edge = {52, 50, 48, 255};
            s.profileWidth = 7;
            s.endpoints = true;
            s.endpointLength = 14;
            s.depthCue = true;
            add(sketchy, "Charcoal", "Broad dark lines with heavy ends", s);
            s = pencil;
            s.faces = Style::Faces::Shaded;
            s.edge = {90, 90, 96, 255};
            s.extensionLength = 20;
            s.background = {255, 255, 255, 255};
            add(sketchy, "Quick Sketch", "Long crossing lines over plain colors", s);
            return some;
        }();
        return all;
    }
}
