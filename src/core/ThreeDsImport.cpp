// SPDX-License-Identifier: MIT
#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <numbers>
#include <span>
#include <stdexcept>

#include "core/ImportBuilder.hpp"

namespace sketch::imports
{
    namespace
    {
        /// A file consists of chunks: a number that says what it is, its length with everything in it, its content.
        enum Chunk : std::uint16_t
        {
            Color = 0x0010, Color24 = 0x0011, Linear24 = 0x0012, LinearColor = 0x0013, Percent = 0x0030, PercentFloat = 0x0031,
            Main = 0x4D4D, Editor = 0x3D3D, Object = 0x4000, Triangles = 0x4100, Places = 0x4110, Faces = 0x4120, FaceMaterial = 0x4130, TexturePlaces = 0x4140, Smoothing = 0x4150,
            MaterialEntry = 0xAFFF, MaterialName = 0xA000, Diffuse = 0xA020, Transparency = 0xA050, TextureMap = 0xA200, TextureFile = 0xA300,
            ScaleU = 0xA354, ScaleV = 0xA356, OffsetU = 0xA358, OffsetV = 0xA35A, Turn = 0xA35C
        };

        /// A piece of the file. Reading beyond its end throws.
        class Piece
        {
        public:
            explicit Piece(std::span<const std::uint8_t> data) : data_(data) {}
            [[nodiscard]] bool empty() const { return data_.empty(); }
            [[nodiscard]] std::size_t size() const { return data_.size(); }
            std::span<const std::uint8_t> take(std::size_t count)
            {
                if (count > data_.size())
                    throw std::runtime_error("The file is damaged: it ends too early.");
                const auto first = data_.first(count);
                data_ = data_.subspan(count);
                return first;
            }
            std::uint16_t word()
            {
                const auto b = take(2);
                return static_cast<std::uint16_t>(b[0] | b[1] << 8);
            }
            std::uint32_t number()
            {
                const std::uint32_t low = word();
                return low | static_cast<std::uint32_t>(word()) << 16;
            }
            double real()
            {
                const auto value = std::bit_cast<float>(number());
                return std::isfinite(value) ? static_cast<double>(value) : 0;
            }
            std::string text()
            {
                const auto end = std::ranges::find(data_, std::uint8_t{0});
                if (end == data_.end())
                    throw std::runtime_error("The file is damaged: a name does not end.");
                const auto all = take(static_cast<std::size_t>(end - data_.begin()) + 1);
                return {all.begin(), all.end() - 1};
            }
            /// Calls back with the number and the content of each chunk.
            template <typename What>
            void eachChunk(const What& what)
            {
                while (data_.size() >= 6)
                {
                    const std::uint16_t kind = word();
                    const std::uint32_t length = number();
                    if (length < 6)
                        throw std::runtime_error("The file is damaged: a part of it has no length.");
                    what(kind, Piece(take(std::min<std::size_t>(length - 6, data_.size())))); // some are cut off at the very end
                }
            }

        private:
            std::span<const std::uint8_t> data_;
        };

        /// Names are in the letters of old Windows systems, if they are not in UTF-8 after all.
        std::string readable(const std::string& name)
        {
            std::string result;
            for (std::size_t i = 0; i < name.size(); ++i)
            {
                const auto c = static_cast<unsigned char>(name[i]);
                const std::size_t more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 9;
                bool good = more < 9 && i + more < name.size();
                for (std::size_t k = 1; good && k <= more; ++k)
                    good = (static_cast<unsigned char>(name[i + k]) & 0xC0) == 0x80;
                if (good)
                {
                    result += name.substr(i, more + 1);
                    i += more;
                }
                else
                    result += {static_cast<char>(0xC0 | (c >> 6)), static_cast<char>(0x80 | (c & 0x3F))};
            }
            return result;
        }

        class Reader final : Builder
        {
        public:
            Reader(const ObjOptions& options, const std::function<std::optional<Bytes>(const std::string&)>& beside) : Builder(options.merge, beside), options_(options) { manySmoothings_ = true; }

            Imported read(const Bytes& data)
            {
                Piece all{std::span<const std::uint8_t>(data)};
                if (all.size() < 6 || all.word() != Main)
                    throw std::runtime_error("This is no 3DS file.");
                (void)all.number();
                all.eachChunk([&](std::uint16_t kind, Piece piece) {
                    if (kind != Editor)
                        return;
                    // The materials may come after what they are used for.
                    Piece once = piece;
                    once.eachChunk([&](std::uint16_t inner, Piece one) {
                        if (inner == MaterialEntry)
                            material(one);
                    });
                    piece.eachChunk([&](std::uint16_t inner, Piece one) {
                        if (inner != Object)
                            return;
                        const std::string name = readable(one.text());
                        one.eachChunk([&](std::uint16_t shape, Piece mesh) {
                            if (shape == Triangles)
                            {
                                parts_.emplace_back().name = name;
                                triangles(mesh);
                            }
                        });
                    });
                });
                groups();
                return std::move(result_);
            }

        private:
            /// How often the texture is on what the coordinates call one piece, and where: all of it about the middle of the picture.
            struct Lies
            {
                Vec2 scale{1, 1}, offset{};
                double turn = 0;
                [[nodiscard]] bool isSound() const
                {
                    const auto fine = [](double v) { return std::isfinite(v) && std::abs(v) < 1e6; };
                    return fine(scale.x) && fine(scale.y) && fine(offset.x) && fine(offset.y) && fine(turn) && std::abs(scale.x) > 1e-6 && std::abs(scale.y) > 1e-6;
                }
                [[nodiscard]] Vec2 operator()(Vec2 p) const
                {
                    const double u = p.x - 0.5 - offset.x, v = p.y - 0.5 - offset.y, c = std::cos(turn), s = std::sin(turn);
                    return {(u * c + v * s) * scale.x + 0.5, (v * c - u * s) * scale.y + 0.5};
                }
            };
            std::map<Id, Lies> lies_;

            void material(Piece piece)
            {
                Material read;
                read.color = {200, 200, 200, 255};
                std::string name, picture;
                Lies lies;
                const auto part = [](double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
                piece.eachChunk([&](std::uint16_t kind, Piece one) {
                    if (kind == MaterialName)
                        name = readable(one.text());
                    else if (kind == Diffuse)
                        one.eachChunk([&](std::uint16_t how, Piece color) {
                            // There may be a second one, corrected for the screen; the first is what somebody chose.
                            if (how == Color24)
                            {
                                const auto c = color.take(3);
                                read.color = {c[0], c[1], c[2], read.color.a};
                            }
                            else if (how == Color)
                            {
                                const double r = color.real(), g = color.real();
                                read.color = {part(r), part(g), part(color.real()), read.color.a};
                            }
                        });
                    else if (kind == Transparency)
                        one.eachChunk([&](std::uint16_t how, Piece amount) {
                            if (how == Percent)
                                read.color.a = part(1 - amount.word() / 100.0);
                            else if (how == PercentFloat)
                                read.color.a = part(1 - amount.real());
                        });
                    else if (kind == TextureMap)
                        one.eachChunk([&](std::uint16_t how, Piece file) {
                            if (how == TextureFile)
                                picture = readable(file.text());
                            else if (how == ScaleU)
                                lies.scale.x = file.real();
                            else if (how == ScaleV)
                                lies.scale.y = file.real();
                            else if (how == OffsetU)
                                lies.offset.x = file.real();
                            else if (how == OffsetV)
                                lies.offset.y = file.real();
                            else if (how == Turn)
                                lies.turn = file.real() * std::numbers::pi / 180;
                        });
                });
                const Id id = materialOf(name);
                Material& to = result_.model.materials[id];
                to.color = read.color;
                std::ranges::replace(picture, '\\', '/');
                if (!picture.empty())
                    texture(to, picture);
                if (!to.texture.empty() && lies.isSound())
                    lies_[id] = lies;
            }

            void triangles(Piece piece)
            {
                const int places = static_cast<int>(places_.size()), textured = static_cast<int>(textured_.size());
                int placeCount = 0, textureCount = 0;
                struct Triangle
                {
                    std::array<int, 3> corners;
                    Id material = NONE;
                    std::uint32_t smoothing = 0;
                };
                std::vector<Triangle> all;
                piece.eachChunk([&](std::uint16_t kind, Piece one) {
                    if (kind == Places && placeCount == 0)
                    {
                        placeCount = one.word();
                        for (int i = 0; i < placeCount; ++i)
                        {
                            const double x = one.real(), y = one.real();
                            const Vec3 p = Vec3{x, y, one.real()} * options_.unit;
                            place(options_.yUp ? Vec3{p.x, -p.z, p.y} : p);
                        }
                    }
                    else if (kind == TexturePlaces && textureCount == 0)
                    {
                        textureCount = one.word();
                        for (int i = 0; i < textureCount; ++i)
                        {
                            const double u = one.real();
                            textured_.push_back({u, one.real()});
                        }
                    }
                    else if (kind == Faces && all.empty())
                    {
                        const std::size_t count = one.word();
                        for (std::size_t i = 0; i < count; ++i)
                        {
                            const int a = one.word(), b = one.word(), c = one.word();
                            (void)one.word(); // which edges are seen
                            all.push_back({{a, b, c}});
                        }
                        one.eachChunk([&](std::uint16_t inner, Piece more) {
                            if (inner == FaceMaterial)
                            {
                                const Id used = materialOf(readable(more.text()));
                                for (int n = more.word(); n > 0; --n)
                                    if (const std::size_t at = more.word(); at < all.size())
                                        all[at].material = used;
                            }
                            else if (inner == Smoothing)
                                for (std::size_t i = 0; i < all.size() && more.size() >= 4; ++i)
                                    all[i].smoothing = more.number();
                        });
                    }
                });
                // The same point may be there in several materials, each with its own way to lie.
                std::map<std::pair<Id, int>, int> laid;
                const auto coordinates = [&](Id used, int at) {
                    if (at >= textureCount)
                        return -1;
                    const auto lies = lies_.find(used);
                    if (lies == lies_.end())
                        return textured + at;
                    const auto [there, fresh] = laid.try_emplace({used, at}, static_cast<int>(textured_.size()));
                    if (fresh)
                        textured_.push_back(lies->second(textured_[static_cast<std::size_t>(textured + at)]));
                    return there->second;
                };
                for (const Triangle& one : all)
                {
                    std::vector<Corner> corners;
                    for (const int at : one.corners)
                        corners.push_back({at < placeCount ? places + at : -1, coordinates(one.material, at), -1});
                    material_ = one.material;
                    smoothing_ = static_cast<int>(one.smoothing);
                    addPolygon(corners);
                }
            }

            const ObjOptions options_;
        };
    }

    Imported from3ds(const Bytes& data, const ObjOptions& options, const std::function<std::optional<Bytes>(const std::string& name)>& beside)
    {
        if (!(options.unit > 0))
            throw std::runtime_error("The unit has to be larger than nothing.");
        return Reader(options, beside).read(data);
    }
}
