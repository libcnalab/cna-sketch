// SPDX-License-Identifier: MIT
// A user who tries everything in no order. Whatever happens, the model stays sound, can be saved, and can be undone.
// SKETCH_RANDOM="first,count,steps" looks at other seeds than the usual ones.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <set>

#include "Hand.hpp"
#include "core/Commands.hpp"
#include "core/Export.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "core/ObjImport.hpp"

using namespace sketch;

namespace
{
    class Child
    {
    public:
        explicit Child(unsigned seed) : seed_(seed), random_(seed)
        {
            hand_.editor.askText = [](const std::string&, const std::string&, std::function<void(std::string)> done) { done("Words"); };
            hand_.editor.confirm = [](const std::string&, std::function<void()> done) { done(); };
        }

        /// @return what went wrong; empty if nothing did
        std::string play(int steps)
        {
            const std::size_t faces = hand_.mesh().faces.size(), definitions = hand_.editor.document.model().definitions.size();
            hand_.box(100, 80, 60);
            const bool watched = std::getenv("SKETCH_RANDOM") != nullptr;
            for (int i = 0; i < steps; ++i)
            {
                const auto begun = std::chrono::steady_clock::now();
                step();
                if (const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(); watched && seconds > 2)
                {
                    std::printf("slow: seed %u, step %d, %.1f s, %zu edges, tool %d: %s\n", seed_, i + 1, seconds, hand_.mesh().edges.size(), static_cast<int>(hand_.editor.toolKind()), told_.back().c_str());
                    std::fflush(stdout);
                }
                if (const std::string wrong = problem(); !wrong.empty())
                    return "after " + std::to_string(i + 1) + " steps: " + wrong + "; by \"" + hand_.editor.document.undoName() + "\"" + (hand_.editor.document.isRunning() ? ", still going on" : "") + ", tool " + std::to_string(static_cast<int>(hand_.editor.toolKind())) + "\n" + tellLast();
            }
            hand_.press(Key::Escape);
            hand_.use(ToolKind::Select);
            Document& document = hand_.editor.document;
            const file::Contents saved{document.model(), hand_.editor.camera(), {}};
            const file::Contents back = file::read(file::write(saved));
            if (back.damaged != 0 || back.model.root().mesh.faces.size() != document.model().root().mesh.faces.size())
                return "it is not read as it was saved: " + std::to_string(back.damaged) + " damaged, " + std::to_string(back.model.root().mesh.faces.size()) + " faces for " + std::to_string(document.model().root().mesh.faces.size()) + "\n" + tellLast();
            if (const std::string wrong = elsewhere(document.model()); !wrong.empty())
                return wrong + "\n" + tellLast();
            while (document.canUndo())
            {
                hand_.editor.undo();
                if (const std::string wrong = problem(); !wrong.empty())
                    return "after undoing: " + wrong + "\n" + tellLast();
            }
            if (document.model().root().mesh.faces.size() != faces || document.model().definitions.size() != definitions)
                return "undoing everything does not lead back\n" + tellLast();
            return {};
        }

    private:
        int upTo(int n) { return static_cast<int>(random_() % static_cast<unsigned>(n)); }
        double between(double a, double b) { return a + (b - a) * (random_() % 10001) / 10000.0; }

        std::string problem() const
        {
            const Model& model = hand_.editor.document.model();
            for (const Id d : model.definitions.ids())
                if (const auto wrong = model.definition(d).mesh.problems(); !wrong.empty())
                    return "definition " + std::to_string(d) + ": " + wrong.front();
            return {};
        }
        /// Whether the middle of the second triangle lies within the first.
        static bool covers(const std::array<Vec3, 3>& a, const std::array<Vec3, 3>& b)
        {
            const Vec3 middle = (b[0] + b[1] + b[2]) / 3, normal = normalized(cross(a[1] - a[0], a[2] - a[0]));
            if (std::abs(dot(middle - a[0], normal)) > 1e-3 || length(cross(normal, normalized(cross(b[1] - b[0], b[2] - b[0])))) > 1e-3)
                return false;
            for (std::size_t i = 0; i < 3; ++i)
                if (dot(cross(a[(i + 1) % 3] - a[i], middle - a[i]), normal) < 0)
                    return false;
            return true;
        }
        /// Whether faces lie partly upon each other: looked at only if something is wrong, as it takes long.
        static bool overlaps(const Mesh& mesh)
        {
            std::vector<std::array<Vec3, 3>> all;
            for (const Id f : mesh.faces.ids())
            {
                const auto corners = mesh.triangles(f);
                const std::size_t others = all.size();
                for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                {
                    const std::array<Vec3, 3> now{corners[i], corners[i + 1], corners[i + 2]};
                    if (std::any_of(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(others), [&](const auto& one) { return covers(one, now) || covers(now, one); }))
                        return true;
                    all.push_back(now);
                }
            }
            return false;
        }
        /// Of all faces that can be seen, as large as they are in the model.
        /// @return not a number if two lie upon each other or an outline crosses itself, as then nobody can say how large it is
        static double seenArea(const Model& model, Id definition, const Transform& at)
        {
            const Definition& d = model.definition(definition);
            double sum = 0;
            std::set<std::vector<Id>> known;
            for (const Id f : d.mesh.faces.ids())
                if (!d.mesh.faces[f].look.hidden)
                {
                    std::vector<Id> outline = d.mesh.faces[f].outer;
                    std::ranges::sort(outline);
                    if (!known.insert(outline).second)
                        return std::numeric_limits<double>::quiet_NaN();
                    const auto corners = d.mesh.triangles(f);
                    double own = 0;
                    for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                        own += length(cross(corners[i + 1] - corners[i], corners[i + 2] - corners[i])) / 2;
                    if (std::abs(own - d.mesh.area(f)) > 1e-6 * own + 1e-6)
                        return std::numeric_limits<double>::quiet_NaN();
                    for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                        sum += length(cross(at.vector(corners[i + 1] - corners[i]), at.vector(corners[i + 2] - corners[i]))) / 2;
                }
            for (const Id i : d.instances.ids())
                if (!d.instances[i].hidden)
                    sum += seenArea(model, d.instances[i].definition, at * d.instances[i].at);
            return sum;
        }
        /// Writes the model for other programs and reads that again.
        static std::string elsewhere(const Model& model)
        {
            const double area = seenArea(model, Model::ROOT, {});
            if (!(area >= 1))
                return {};
            const auto files = exports::toCollada(model, "model");
            const auto back = imports::fromCollada(files.front().data, true, [&](const std::string& name) -> std::optional<Bytes> {
                for (const auto& file : files)
                    if (file.name == name)
                        return file.data;
                return std::nullopt;
            });
            for (const Id d : back.model.definitions.ids())
                if (const auto wrong = back.model.definition(d).mesh.problems(); !wrong.empty())
                    return "from COLLADA, definition " + std::to_string(d) + ": " + wrong.front();
            if (const double is = seenArea(back.model, Model::ROOT, {}); std::abs(is - area) > 0.001 * area + 1 && std::ranges::none_of(model.definitions.ids().list(), [&](Id d) { return overlaps(model.definition(d).mesh); }))
                return "from COLLADA there are " + std::to_string(is) + " instead of " + std::to_string(area) + " square millimetres";
            return {};
        }
        std::string tellLast() const
        {
            std::string all;
            for (const auto& one : told_)
                all += one + "\n";
            return all;
        }

        /// Mostly where something is that catches.
        Vec2 pixel()
        {
            const Document& document = hand_.editor.document;
            const Mesh& mesh = document.activeContent().mesh;
            const Transform world = document.activeTransform();
            std::optional<Vec3> at;
            if (const int kind = upTo(10); kind < 4 && !mesh.vertices.empty())
            {
                const auto all = mesh.vertices.ids().list();
                at = mesh.position(all[static_cast<std::size_t>(upTo(static_cast<int>(all.size())))]);
            }
            else if (kind < 7 && !mesh.edges.empty())
            {
                const auto all = mesh.edges.ids().list();
                const auto [a, b] = mesh.ends(all[static_cast<std::size_t>(upTo(static_cast<int>(all.size())))]);
                at = lerp(a, b, upTo(2) == 0 ? 0.5 : between(0.1, 0.9));
            }
            else if (kind < 9 && !mesh.faces.empty())
            {
                const auto all = mesh.faces.ids().list();
                const auto corners = mesh.triangles(all[static_cast<std::size_t>(upTo(static_cast<int>(all.size())))]);
                if (corners.size() >= 3)
                    at = (corners[0] + corners[1] + corners[2]) / 3;
            }
            if (at)
                if (const auto p = hand_.editor.projection().toPixel(world.point(*at)); p && p->x > 0 && p->y > 0 && p->x < 1000 && p->y < 800)
                    return *p;
            return {between(150, 850), between(150, 650)};
        }
        Modifiers modifiers()
        {
            Modifiers m;
            if (upTo(8) == 0)
                m.shift = true;
            if (upTo(8) == 0)
                m.ctrl = true;
            return m;
        }

        void step()
        {
            Editor& editor = hand_.editor;
            Document& document = editor.document;
            char text[200];
            const auto tell = [&](const char* what) { told_.emplace_back(what); };
            switch (const int what = upTo(100); true)
            {
            default:
                if (what < 22)
                {
                    static constexpr ToolKind tools[] = {ToolKind::Line,     ToolKind::Rectangle, ToolKind::PushPull, ToolKind::PushPull,    ToolKind::Circle,     ToolKind::Arc,       ToolKind::Polygon, ToolKind::Move,
                                                         ToolKind::Move,     ToolKind::Rotate,    ToolKind::Scale,    ToolKind::Offset,      ToolKind::FollowMe,   ToolKind::Eraser,    ToolKind::Select,  ToolKind::TapeMeasure,
                                                         ToolKind::Freehand, ToolKind::Dimension, ToolKind::Text,     ToolKind::SectionPlane, ToolKind::Protractor, ToolKind::Smoove,    ToolKind::Stamp,   ToolKind::Drape,
                                                         ToolKind::AddDetail, ToolKind::FlipEdge, ToolKind::Intersect, ToolKind::Union,       ToolKind::Subtract,   ToolKind::OuterShell, ToolKind::Split,   ToolKind::Trim, ToolKind::Axes, ToolKind::FromScratch};
                    const ToolKind kind = tools[upTo(static_cast<int>(std::size(tools)))];
                    std::snprintf(text, sizeof text, "tool %d", static_cast<int>(kind));
                    tell(text);
                    editor.use(kind);
                }
                else if (what < 62)
                {
                    const Vec2 p = pixel();
                    const Modifiers m = modifiers();
                    std::snprintf(text, sizeof text, "click %.1f %.1f%s%s", p.x, p.y, m.shift ? " shift" : "", m.ctrl ? " ctrl" : "");
                    tell(text);
                    editor.mouseMove(p, m);
                    editor.mouseDown(p, m);
                    editor.mouseUp(p, m);
                    if (upTo(12) == 0)
                    {
                        tell("double");
                        editor.mouseDown(p, m);
                        editor.mouseUp(p, m);
                        editor.multiClick(p, 2, m);
                    }
                }
                else if (what < 72)
                {
                    const Vec2 a = pixel(), b = pixel();
                    const Modifiers m = modifiers();
                    std::snprintf(text, sizeof text, "drag %.1f %.1f to %.1f %.1f%s%s", a.x, a.y, b.x, b.y, m.shift ? " shift" : "", m.ctrl ? " ctrl" : "");
                    tell(text);
                    editor.mouseMove(a, m);
                    editor.mouseDown(a, m);
                    for (int i = 1; i <= 5; ++i)
                        editor.mouseMove(a + (b - a) * (i / 5.0), m);
                    editor.mouseUp(b, m);
                }
                else if (what < 80)
                {
                    static constexpr const char* words[] = {"30", "12.5", "-20", "50,40", "100", "0", "8s", "15", "2x", "3/", "45", "1.5", "0.5", "-1", "20r"};
                    const char* word = words[upTo(static_cast<int>(std::size(words)))];
                    std::snprintf(text, sizeof text, "type %s", word);
                    tell(text);
                    (void)editor.enter(word);
                }
                else if (what < 85)
                {
                    static constexpr Key keys[] = {Key::Escape, Key::Left, Key::Right, Key::Up, Key::Ctrl, Key::Alt, Key::Enter, Key::Delete};
                    const Key key = keys[upTo(static_cast<int>(std::size(keys)))];
                    std::snprintf(text, sizeof text, "key %d", static_cast<int>(key));
                    tell(text);
                    hand_.press(key);
                }
                else if (what < 90)
                {
                    const bool back = upTo(3) != 0;
                    tell(back ? "undo" : "redo");
                    back ? editor.undo() : editor.redo();
                }
                else
                    command(document, editor);
            }
            // As the window does after everything.
            (void)editor.overlay();
        }

        void command(Document& document, Editor& editor)
        {
            const int which = upTo(18);
            told_.push_back("command " + std::to_string(which));
            editor.tool().cancel();
            switch (which)
            {
            case 0: editor.selectAll(); break;
            case 1: editor.deleteSelection(); break;
            case 2: (void)commands::makeInstance(document, Definition::Kind::Group); break;
            case 3: (void)commands::makeInstance(document, Definition::Kind::Component, "Thing"); break;
            case 4: commands::explode(document); break;
            case 5: commands::flip(document, upTo(3), editor.axes()); break;
            case 6: editor.copySelection(); break;
            case 7: editor.pasteInPlace(); break;
            case 8: commands::reverseFaces(document); break;
            case 9: commands::soften(document, between(0, 3), true, upTo(2) == 0); break;
            case 10: commands::setHidden(document, upTo(2) == 0); break;
            case 11: upTo(2) == 0 ? commands::makeUnique(document) : commands::scaleDefinition(document); break;
            case 12: document.path().empty() ? void() : document.close(); break;
            case 13: commands::explodeCurves(document); break;
            case 14: commands::orientFaces(document); break;
            case 15: editor.cutSelection(); break;
            case 16:
            case 17:
            {
                editor.placePicture("small.png", encodePng({3, 2, Bytes(24, 200)}), which == 17);
                for (int i = upTo(4); i > 0; --i)
                {
                    const Vec2 at = pixel();
                    editor.mouseMove(at, modifiers());
                    editor.mouseDown(at, {});
                    editor.mouseUp(at, {});
                }
                break;
            }
            default: break;
            }
        }

        unsigned seed_;
        std::mt19937 random_;
        Hand hand_;
        std::vector<std::string> told_;
    };
}

TEST(Random, AUserWhoTriesEverything)
{
    unsigned first = 1, count = 24;
    int steps = 60;
    if (const char* wanted = std::getenv("SKETCH_RANDOM"))
        (void)std::sscanf(wanted, "%u,%u,%d", &first, &count, &steps);
    int wrong = 0;
    for (unsigned seed = first; seed < first + count && wrong < 5; ++seed)
    {
        std::string what;
        try
        {
            what = Child(seed).play(steps);
        }
        catch (const std::exception& error)
        {
            what = std::string("exception: ") + error.what();
        }
        if (what.empty())
            continue;
        ++wrong;
        ADD_FAILURE() << "seed " << seed << ": " << what;
    }
}
