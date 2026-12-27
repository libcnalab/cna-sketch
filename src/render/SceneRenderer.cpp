// SPDX-License-Identifier: MIT
#include "render/SceneRenderer.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <numbers>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

#include "CNA/ShaderDialectEXT.hpp"
#include "Microsoft/Xna/Framework/Color.hpp"
#include "Microsoft/Xna/Framework/Graphics/BlendState.hpp"
#include "Microsoft/Xna/Framework/Graphics/DepthStencilState.hpp"
#include "Microsoft/Xna/Framework/Graphics/EffectPass.hpp"
#include "Microsoft/Xna/Framework/Graphics/EffectTechnique.hpp"
#include "Microsoft/Xna/Framework/Graphics/GraphicsDevice.hpp"
#include "Microsoft/Xna/Framework/Graphics/IndexBuffer.hpp"
#include "Microsoft/Xna/Framework/Graphics/RasterizerState.hpp"
#include "Microsoft/Xna/Framework/Graphics/RenderTarget2D.hpp"
#include "Microsoft/Xna/Framework/Graphics/SamplerState.hpp"
#include "Microsoft/Xna/Framework/Graphics/ShaderEffect.hpp"
#include "Microsoft/Xna/Framework/Graphics/VertexBuffer.hpp"
#include "core/Colors.hpp"
#include "core/Smooth.hpp"
#include "core/Sun.hpp"
#include "render/Shaders.hpp"

namespace sketch
{
    namespace xna = Microsoft::Xna::Framework;
    namespace gfx = Microsoft::Xna::Framework::Graphics;

    namespace
    {
        struct FaceVertex
        {
            float position[3], normal[3], flat[3], place[4], depth[2]; ///< the places still have to be divided by the depths
        };
        struct EdgeVertex
        {
            float from[3], to[3], first[3], second[3], info[4], color[4];
        };
        struct FlatVertex
        {
            float position[3], color[4];
        };
        struct SkyVertex
        {
            float position[2], ray[3];
        };

        gfx::VertexElement element(std::size_t offset, gfx::VertexElementFormat format, gfx::VertexElementUsage usage, int index)
        {
            return {static_cast<int>(offset), format, usage, index};
        }
        using Format = gfx::VertexElementFormat;
        using Usage = gfx::VertexElementUsage;
        gfx::VertexDeclaration faceLayout()
        {
            return {static_cast<int>(sizeof(FaceVertex)),
                    {element(offsetof(FaceVertex, position), Format::Vector3, Usage::Position, 0), element(offsetof(FaceVertex, normal), Format::Vector3, Usage::Normal, 0),
                     element(offsetof(FaceVertex, flat), Format::Vector3, Usage::Normal, 1), element(offsetof(FaceVertex, place), Format::Vector4, Usage::TextureCoordinate, 0),
                     element(offsetof(FaceVertex, depth), Format::Vector2, Usage::TextureCoordinate, 1)}};
        }
        gfx::VertexDeclaration edgeLayout()
        {
            return {static_cast<int>(sizeof(EdgeVertex)),
                    {element(offsetof(EdgeVertex, from), Format::Vector3, Usage::Position, 0), element(offsetof(EdgeVertex, to), Format::Vector3, Usage::Position, 1),
                     element(offsetof(EdgeVertex, first), Format::Vector3, Usage::Normal, 0), element(offsetof(EdgeVertex, second), Format::Vector3, Usage::Normal, 1),
                     element(offsetof(EdgeVertex, info), Format::Vector4, Usage::TextureCoordinate, 0), element(offsetof(EdgeVertex, color), Format::Vector4, Usage::Color, 0)}};
        }
        gfx::VertexDeclaration flatLayout()
        {
            return {static_cast<int>(sizeof(FlatVertex)),
                    {element(offsetof(FlatVertex, position), Format::Vector3, Usage::Position, 0), element(offsetof(FlatVertex, color), Format::Vector4, Usage::Color, 0)}};
        }
        gfx::VertexDeclaration skyLayout()
        {
            return {static_cast<int>(sizeof(SkyVertex)),
                    {element(offsetof(SkyVertex, position), Format::Vector2, Usage::Position, 0), element(offsetof(SkyVertex, ray), Format::Vector3, Usage::Normal, 0)}};
        }

        void put(float (&to)[3], Vec3 v)
        {
            to[0] = static_cast<float>(v.x);
            to[1] = static_cast<float>(v.y);
            to[2] = static_cast<float>(v.z);
        }
        void put(float (&to)[4], Color c)
        {
            to[0] = static_cast<float>(c.r) / 255.0F;
            to[1] = static_cast<float>(c.g) / 255.0F;
            to[2] = static_cast<float>(c.b) / 255.0F;
            to[3] = static_cast<float>(c.a) / 255.0F;
        }
        using Matrix = std::array<double, 16>; ///< rows for row vectors, as XNA has them
        Matrix matrixOf(const Transform& t) { return {t.x.x, t.x.y, t.x.z, 0, t.y.x, t.y.y, t.y.z, 0, t.z.x, t.z.y, t.z.z, 0, t.t.x, t.t.y, t.t.z, 1}; }
        Matrix operator*(const Matrix& a, const Matrix& b)
        {
            Matrix c{};
            for (std::size_t i = 0; i < 4; ++i)
                for (std::size_t k = 0; k < 4; ++k)
                    for (std::size_t j = 0; j < 4; ++j)
                        c[i * 4 + j] += a[i * 4 + k] * b[k * 4 + j];
            return c;
        }

        /// A layer has its number in the picture's colours only if the style says so.
        std::uint64_t visibilityOf(const Model& model)
        {
            std::uint64_t hash = model.style.showHidden ? 3 : 1;
            for (const Id l : model.layers.ids())
                hash = hash * 1099511628211ULL + (model.layers[l].visible ? 2 * l + 1 : 0);
            return hash;
        }
    }

    // ---- what belongs to a device ------------------------------------------------------------------

    struct SceneRenderer::Device
    {
        /// The buffers of one definition.
        struct Solid
        {
            struct Batch
            {
                Id front, back, layer;
                bool casts, receives; ///< shadows
                int first, triangles;
                /// One face of it. What one can see through is drawn face by face, the farthest first.
                struct Part
                {
                    Vec3 center;
                    int first, triangles;
                };
                std::vector<Part> parts;
            };
            std::vector<Batch> batches;
            std::unique_ptr<gfx::VertexBuffer> faces, edges;
            std::unique_ptr<gfx::VertexBuffer> strays; ///< lines that belong to no face, for their shadows
            int edgeCount = 0, strayCount = 0;
            std::uint64_t visibility = 0;
        };
        struct Texture
        {
            std::unique_ptr<gfx::Texture2D> texture;
            std::weak_ptr<const Bytes> source;
            /// A picture with holes is as solid as any other beside them; through a pale one everything is seen.
            enum class Kind { Solid, Holes, Pale };
            Kind kind = Kind::Solid;
            int width = 1, height = 1;
            Material shown; ///< the colour it was made with
            bool used = false;
        };

        explicit Device(gfx::GraphicsDevice& graphics) : device(graphics), isEs(graphics.GetShaderDialectEXT() == CNA::ShaderDialectEXT::GlslEs)
        {
            if (!graphics.ExecutesShaderEffectSourceEXT() || (!isEs && graphics.GetShaderDialectEXT() != CNA::ShaderDialectEXT::GlslDesktop))
                throw std::runtime_error("The 3D view needs OpenGL or OpenGL ES.");
            faces = compile(shaders::faces(isEs));
            edges = compile(shaders::edges(isEs));
            depth = compile(shaders::depth(isEs));
            flat = compile(shaders::flat(isEs));
            sky = compile(shaders::sky(isEs));
            sheet = compile(shaders::sheet(isEs));
            white = std::make_unique<gfx::Texture2D>(device, 1, 1);
            const std::uint32_t pixel = 0xffffffffU;
            white->SetData(reinterpret_cast<const std::uint8_t*>(&pixel), 4);

            // What is drawn over covers by its alpha, but the picture itself stays opaque.
            over.setColorSourceBlendProperty(gfx::Blend::SourceAlpha);
            over.setColorDestinationBlendProperty(gfx::Blend::InverseSourceAlpha);
            over.setAlphaSourceBlendProperty(gfx::Blend::One);
            over.setAlphaDestinationBlendProperty(gfx::Blend::InverseSourceAlpha);
            behind.setCullModeProperty(gfx::CullMode::None);
            behind.setSlopeScaleDepthBiasProperty(1.5F);
            behind.setDepthBiasProperty(0.000002F);
            // Farther back than half the width of a line, what lies behind a face would show along its border.
            closeBehind.setCullModeProperty(gfx::CullMode::None);
            closeBehind.setSlopeScaleDepthBiasProperty(0.6F);
            closeBehind.setDepthBiasProperty(0.000002F);
            repeat.setAddressUProperty(gfx::TextureAddressMode::Wrap);
            repeat.setAddressVProperty(gfx::TextureAddressMode::Wrap);
            repeat.setFilterProperty(gfx::TextureFilter::Anisotropic);
            repeat.setMaxAnisotropyProperty(8);
        }

        std::unique_ptr<gfx::ShaderEffect> compile(const shaders::Program& program)
        {
            auto effect = std::make_unique<gfx::ShaderEffect>(device, program.vertex, program.fragment);
            if (!effect->IsEffectValid())
                throw std::runtime_error("The 3D view cannot be drawn on this device: " + effect->GetCompileErrorEXT());
            return effect;
        }
        static void apply(gfx::ShaderEffect& effect) { effect.getCurrentTechniqueProperty()->getPassesProperty()[0]->Apply(); }
        static void set(gfx::ShaderEffect& effect, const char* name, const Matrix& m)
        {
            float values[16];
            for (std::size_t i = 0; i < 16; ++i)
                values[i] = static_cast<float>(m[i]);
            effect.SetUniformMat4(name, values);
        }
        static void set(gfx::ShaderEffect& effect, const char* name, Color c)
        {
            float v[4];
            put(v, c);
            effect.SetUniformVec4(name, v[0], v[1], v[2], v[3]);
        }
        static void set(gfx::ShaderEffect& effect, const char* name, double value) { effect.SetUniformFloat(name, static_cast<float>(value)); }
        static void set(gfx::ShaderEffect& effect, const char* name, int value) { effect.SetUniformInt(name, value); }
        static void set(gfx::ShaderEffect& effect, const char* name, Vec3 v)
        {
            effect.SetUniformVec3(name, static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z));
        }

        const Solid& solid(const Model& model, const Definition& definition, const Shape& shape, std::uint64_t visibility);
        /// The picture of a material in its colour, or nothing.
        const Texture* texture(const Model& model, Id material);
        const Texture* texture(const Model& model, const std::string& name) { return texture(model, name, name, {}); }
        const Texture* texture(const Model& model, const std::string& key, const std::string& name, const Material& shown);
        void needQuads(int count);
        void drawEdges(int count, const gfx::VertexBuffer& buffer)
        {
            // Pieces small enough for the largest buffer of indices.
            for (int first = 0; first < count; first += QUADS)
            {
                const int some = std::min(QUADS, count - first);
                needQuads(some);
                device.SetVertexBuffer(&buffer);
                device.setIndicesProperty(quads.get());
                device.DrawIndexedPrimitives(gfx::PrimitiveType::TriangleList, first * 4, 0, some * 4, 0, some * 2);
            }
        }

        static constexpr int QUADS = 100000, SHADOW_SIZE = 4096;
        gfx::GraphicsDevice& device;
        bool isEs;
        std::unique_ptr<gfx::ShaderEffect> faces, edges, depth, flat, sky, sheet;
        std::unique_ptr<gfx::Texture2D> white;
        std::unique_ptr<gfx::RenderTarget2D> shadow;
        std::unique_ptr<gfx::IndexBuffer> quads;
        int quadCount = 0;
        std::unordered_map<std::uint64_t, Solid> solids;
        std::map<std::string, Texture> textures;
        gfx::BlendState over;
        gfx::RasterizerState behind, closeBehind; ///< for faces: their edges lie before them, thick or thin ones
        gfx::SamplerState repeat;
    };

    void SceneRenderer::Device::needQuads(int count)
    {
        if (count <= quadCount)
            return;
        quadCount = std::min(QUADS, std::max(count, quadCount * 2));
        std::vector<std::uint32_t> indices;
        indices.reserve(static_cast<std::size_t>(quadCount) * 6);
        for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(quadCount); ++i)
            for (const std::uint32_t k : {0U, 1U, 2U, 1U, 3U, 2U})
                indices.push_back(i * 4 + k);
        quads = std::make_unique<gfx::IndexBuffer>(device, gfx::IndexElementSize::ThirtyTwoBits, static_cast<int>(indices.size()), gfx::BufferUsage::WriteOnly);
        quads->SetData(indices.data(), static_cast<int>(indices.size()));
    }

    const SceneRenderer::Device::Texture* SceneRenderer::Device::texture(const Model& model, Id material)
    {
        if (!model.materials.has(material) || model.materials[material].texture.empty())
            return nullptr;
        const Material& one = model.materials[material];
        // Materials with the colours of the picture itself have one in common.
        return one.isTinted() ? texture(model, one.texture + "/" + std::to_string(material), one.texture, one) : texture(model, one.texture);
    }

    const SceneRenderer::Device::Texture* SceneRenderer::Device::texture(const Model& model, const std::string& key, const std::string& name, const Material& shown)
    {
        const auto source = model.textures.find(name);
        if (source == model.textures.end())
            return nullptr;
        Texture& entry = textures[key];
        entry.used = true;
        const auto rgb = [](const Material& m) { return std::tuple{m.color.r, m.color.g, m.color.b, m.colorize, m.base.value_or(Color{}).r, m.base.value_or(Color{}).g, m.base.value_or(Color{}).b}; };
        if (entry.source.lock() == source->second && rgb(entry.shown) == rgb(shown))
            return entry.texture ? &entry : nullptr;
        entry.source = source->second;
        entry.shown = shown;
        entry.texture.reset();
        auto image = decodeImage(*source->second);
        if (!image)
            return nullptr;
        tint(*image, shown);
        std::size_t clear = 0, half = 0;
        for (std::size_t i = 3; i < image->rgba.size(); i += 4)
        {
            clear += image->rgba[i] < 26 ? 1 : 0;
            half += image->rgba[i] >= 26 && image->rgba[i] < 230 ? 1 : 0;
        }
        const std::size_t all = image->rgba.size() / 4;
        entry.kind = half * 5 > all ? Texture::Kind::Pale : clear + half > all / 1000 ? Texture::Kind::Holes : Texture::Kind::Solid;
        entry.width = image->width;
        entry.height = image->height;
        auto& [width, height, rgba] = *image;
        int levels = 1;
        for (int size = std::max(width, height); size > 1; size /= 2)
            ++levels;
        entry.texture = std::make_unique<gfx::Texture2D>(device, width, height, true, gfx::SurfaceFormat::Color);
        // Smaller and smaller pictures for what is far away.
        for (int level = 0; level < std::min(levels, entry.texture->getLevelCountProperty()); ++level)
        {
            entry.texture->SetData(level, nullptr, rgba.data(), 0, static_cast<int>(rgba.size()));
            const int w = std::max(1, width / 2), h = std::max(1, height / 2);
            std::vector<std::uint8_t> smaller(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
            const auto at = [&](int x, int y, int c) { return static_cast<int>(rgba[(static_cast<std::size_t>(std::min(y, height - 1)) * static_cast<std::size_t>(width) + static_cast<std::size_t>(std::min(x, width - 1))) * 4 + static_cast<std::size_t>(c)]); };
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    for (int c = 0; c < 4; ++c)
                        smaller[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)] =
                            static_cast<std::uint8_t>((at(2 * x, 2 * y, c) + at(2 * x + 1, 2 * y, c) + at(2 * x, 2 * y + 1, c) + at(2 * x + 1, 2 * y + 1, c) + 2) / 4);
            rgba = std::move(smaller);
            width = w;
            height = h;
        }
        return &entry;
    }

    const SceneRenderer::Device::Solid& SceneRenderer::Device::solid(const Model& model, const Definition& definition, const Shape& shape, std::uint64_t visibility)
    {
        Solid& solid = solids[stampWithOpenings(model, definition)];
        if (solid.visibility == visibility)
            return solid;
        solid = {};
        solid.visibility = visibility;
        const Mesh& mesh = definition.mesh;

        // Faces with one look together.
        std::map<std::tuple<Id, Id, Id, bool, bool>, std::vector<Id>> groups;
        for (const Id f : mesh.faces.ids())
            if (isShown(model, mesh.faces[f]))
            {
                const FaceLook& look = mesh.faces[f].look;
                groups[{look.front, look.back, look.layer, look.castsShadows, look.receivesShadows}].push_back(f);
            }
        SmoothNormals smooth(mesh);
        std::vector<FaceVertex> corners;
        for (const auto& [look, some] : groups)
        {
            Solid::Batch batch{std::get<0>(look), std::get<1>(look), std::get<2>(look), std::get<3>(look), std::get<4>(look), static_cast<int>(corners.size()), 0, {}};
            for (const Id f : some)
            {
                const auto begin = corners.size();
                Box around;
                const Face& face = mesh.faces[f];
                const PlaneFrame frame(face.plane);
                const Placement onFront = mesh.shownPlacement(face, false), onBack = mesh.shownPlacement(face, true);
                const auto add = [&](Vec3 p, Vec3 normal) {
                    around.add(p);
                    FaceVertex& corner = corners.emplace_back();
                    const Vec2 at = onPlane(frame, p);
                    const Vec3 front = onFront.raw(at), back = onBack.raw(at);
                    put(corner.position, p);
                    put(corner.normal, normal);
                    put(corner.flat, face.plane.normal);
                    corner.place[0] = static_cast<float>(front.x);
                    corner.place[1] = static_cast<float>(-front.y); // rows of a picture go down
                    corner.place[2] = static_cast<float>(-back.x);
                    corner.place[3] = static_cast<float>(-back.y);
                    corner.depth[0] = static_cast<float>(front.z);
                    corner.depth[1] = static_cast<float>(back.z);
                };
                if (const Shape::FaceShape& cut = shape.face(f); cut.cut)
                    for (const Vec3 p : cut.corners)
                        add(p, face.plane.normal);
                else
                    for (const Id v : mesh.triangleVertices(f))
                        add(mesh.position(v), smooth.at(f, v));
                if (corners.size() > begin)
                    batch.parts.push_back({around.center(), static_cast<int>(begin), static_cast<int>(corners.size() - begin) / 3});
            }
            batch.triangles = (static_cast<int>(corners.size()) - batch.first) / 3;
            if (batch.triangles > 0)
                solid.batches.push_back(batch);
        }
        if (!corners.empty())
        {
            solid.faces = std::make_unique<gfx::VertexBuffer>(device, faceLayout(), static_cast<int>(corners.size()), gfx::BufferUsage::WriteOnly);
            solid.faces->SetData(corners.data(), static_cast<int>(corners.size()));
        }

        std::vector<EdgeVertex> lines;
        std::vector<FaceVertex> strays;
        for (const Id e : mesh.edges.ids())
        {
            const Edge& edge = mesh.edges[e];
            if (!isShown(model, edge))
                continue;
            const auto [a, b] = mesh.ends(e);
            if (edge.faces.empty() && !edge.hidden)
                for (const Vec3 p : {a, b})
                    put(strays.emplace_back().position, p);
            Vec3 into[2];
            for (std::size_t i = 0; i < std::min<std::size_t>(2, edge.faces.size()); ++i)
            {
                // From the edge into the face: to the left of the way the face goes along it.
                const Face& face = mesh.faces[edge.faces[i]];
                bool forward = false;
                const auto along = [&](const Loop& loop) {
                    for (std::size_t k = 0; k < loop.size(); ++k)
                        forward = forward || (loop[k] == edge.a && loop[(k + 1) % loop.size()] == edge.b);
                };
                along(face.outer);
                for (const auto& hole : face.holes)
                    along(hole);
                into[i] = normalized(cross(face.plane.normal, b - a)) * (forward ? 1.0 : -1.0);
            }
            const bool ghost = edge.hidden || (edge.soft && model.style.showHidden);
            const float kind = ghost ? 0.0F : edge.soft ? 2.0F : edge.faces.size() == 2 ? 0.0F : 1.0F;
            Color color{0, 0, 0, 0};
            if (model.style.edgeColors == Style::EdgeColors::ByMaterial && model.materials.has(edge.material))
                color = model.materials[edge.material].color;
            for (int k = 0; k < 4; ++k)
            {
                EdgeVertex& v = lines.emplace_back();
                put(v.from, a);
                put(v.to, b);
                put(v.first, into[0]);
                put(v.second, into[1]);
                v.info[0] = static_cast<float>(k / 2);
                v.info[1] = k % 2 == 0 ? -1.0F : 1.0F;
                v.info[2] = kind;
                v.info[3] = ghost ? -1.0F : 0.0F;
                put(v.color, color);
            }
        }
        solid.strayCount = static_cast<int>(strays.size()) / 2;
        if (!strays.empty())
        {
            solid.strays = std::make_unique<gfx::VertexBuffer>(device, faceLayout(), static_cast<int>(strays.size()), gfx::BufferUsage::WriteOnly);
            solid.strays->SetData(strays.data(), static_cast<int>(strays.size()));
        }
        solid.edgeCount = static_cast<int>(lines.size()) / 4;
        if (!lines.empty())
        {
            solid.edges = std::make_unique<gfx::VertexBuffer>(device, edgeLayout(), static_cast<int>(lines.size()), gfx::BufferUsage::WriteOnly);
            solid.edges->SetData(lines.data(), static_cast<int>(lines.size()));
        }
        return solid;
    }

    // ---- one picture -------------------------------------------------------------------------------

    namespace
    {
        constexpr Color GROUP_BOX{120, 120, 120, 255};

        /// Lines and triangles that are made anew for every picture, relative to the eye.
        struct Loose
        {
            Vec3 eye;
            std::vector<EdgeVertex> lines;
            std::vector<FlatVertex> triangles;

            void line(Vec3 a, Vec3 b, Color color, double width, bool dashed = false, bool dotted = false)
            {
                a -= eye;
                b -= eye;
                for (int k = 0; k < 4; ++k)
                {
                    EdgeVertex& v = lines.emplace_back();
                    put(v.from, a);
                    put(v.to, b);
                    put(v.first, {});
                    put(v.second, {});
                    v.info[0] = static_cast<float>(k / 2);
                    v.info[1] = k % 2 == 0 ? -1.0F : 1.0F;
                    v.info[2] = dotted ? -1.0F : 1.0F;
                    v.info[3] = static_cast<float>(dashed || dotted ? -width : width);
                    put(v.color, color);
                }
            }
            void triangle(Vec3 a, Vec3 b, Vec3 c, Color color)
            {
                for (const Vec3 p : {a, b, c})
                {
                    FlatVertex& v = triangles.emplace_back();
                    put(v.position, p - eye);
                    put(v.color, color);
                }
            }
            void box(const Box& box, const Transform& at, Color color, double width, bool dashed = false)
            {
                const auto c = box.corners();
                for (std::size_t i = 0; i < 8; ++i)
                    for (const std::size_t bit : {1U, 2U, 4U})
                        if ((i & bit) == 0)
                            line(at.point(c[i]), at.point(c[i | bit]), color, width, dashed);
            }
        };

        /// Where a section cuts a definition, in its own coordinates.
        void cutLines(const Shape& shape, const Plane& cut, const std::function<void(Vec3, Vec3)>& tell)
        {
            for (const auto& face : shape.faces)
                for (std::size_t i = 0; i < face.corners.size(); i += 3)
                {
                    const Vec3 p[3] = {face.corners[i], face.corners[i + 1], face.corners[i + 2]};
                    double d[3];
                    for (int k = 0; k < 3; ++k)
                        d[k] = cut.distance(p[k]);
                    std::vector<Vec3> ends;
                    for (int k = 0; k < 3; ++k)
                    {
                        const int next = (k + 1) % 3;
                        if ((d[k] < 0) != (d[next] < 0))
                            ends.push_back(lerp(p[k], p[next], d[k] / (d[k] - d[next])));
                    }
                    if (ends.size() == 2 && !same(ends[0], ends[1]))
                        tell(ends[0], ends[1]);
                }
        }
    }

    SceneRenderer::SceneRenderer() = default;
    SceneRenderer::~SceneRenderer() = default;
    void SceneRenderer::release() { device_.reset(); }

    void SceneRenderer::draw(gfx::GraphicsDevice& graphics, int width, int height, const Picture& picture)
    {
        if (!device_ || &device_->device != &graphics)
            device_ = std::make_unique<Device>(graphics);
        Device& d = *device_;
        const Document& document = picture.document;
        const Model& model = document.model();
        const Style& style = model.style;
        const Projection projection(picture.camera, width, height);
        const Camera& camera = projection.camera();
        // From the whole picture to the part of it that is drawn.
        const Picture::Part part = picture.part.value_or(Picture::Part{0, 0, width, height});
        const double partX = static_cast<double>(width) / part.width, partY = static_cast<double>(height) / part.height;
        const double moveX = (width - 2.0 * part.x) / part.width - 1, moveY = 1 - (height - 2.0 * part.y) / part.height;
        const auto cropped = [&](const Matrix& clip) {
            Matrix crop{};
            crop[0] = partX;
            crop[5] = partY;
            crop[10] = crop[15] = 1;
            crop[12] = moveX;
            crop[13] = moveY;
            return clip * crop;
        };
        const Color selected = style.selected, selectedDots{selected.r, selected.g, selected.b, 200};
        for (auto& [key, texture] : d.textures)
            texture.used = false;
        const Vec3 eye = camera.eye, forward = camera.forward();
        const double scale = picture.scale;
        const auto fromEye = [&](Transform t) {
            t.t -= eye;
            return t;
        };

        // What is under the mouse of a tool that would take it looks as if it were selected.
        static const Selection NOTHING;
        Selection both;
        const Selection& hovered = picture.overlay != nullptr ? picture.overlay->hovered : NOTHING;
        if (picture.selection && !hovered.empty() && !document.selection().empty())
        {
            both = document.selection();
            both.insert(hovered.begin(), hovered.end());
        }
        const Selection& marked = !picture.selection ? NOTHING : !both.empty() ? both : hovered.empty() ? document.selection() : hovered;

        std::vector<Place> places;
        if (picture.model)
            walk(document, camera, picture.surroundings, [&](const Place& place) { places.push_back(place); });
        const std::uint64_t visibility = visibilityOf(model) * 7 + static_cast<std::uint64_t>(style.edgeColors);
        std::unordered_set<std::uint64_t> used;

        // How far away the nearest and the farthest of it are, and where all of it is.
        double nearest = std::numeric_limits<double>::infinity(), farthest = 0;
        Box extent;
        const auto reach = [&](Vec3 p) {
            const double away = projection.depth(p);
            nearest = std::min(nearest, away);
            farthest = std::max(farthest, away);
        };
        for (const Place& place : places)
        {
            const Shape& shape = picture.shapes.of(model, model.definition(place.definition));
            if (!shape.box.isEmpty())
                for (const Vec3 corner : shape.box.corners())
                {
                    const Vec3 p = place.world.point(corner);
                    reach(p);
                    extent.add(p);
                }
        }
        // The same as the sun sees it: there, some things are turned another way.
        Box casters;
        for (const Place& place : places)
            if (const Shape& shape = picture.shapes.of(model, model.definition(place.definition)); !shape.box.isEmpty())
                for (const Vec3 corner : shape.box.corners())
                    casters.add(place.shadow.point(corner));
        const Vec3 sun = sunDirection(model.shadows);
        const bool shadows = model.shadows.shown && sun.z > 0.02 && !extent.isEmpty() && style.faces != Style::Faces::Wireframe;
        // The ground on which shadows can fall. It may go on far behind everything else.
        std::array<Vec3, 4> ground{};
        const bool onGround = shadows && model.shadows.onGround && eye.z > 0;
        if (onGround)
        {
            const Vec3 fall = sun * (-std::max(0.0, casters.high.z) / sun.z);
            Box all;
            for (const Vec3 c : casters.corners())
            {
                all.add(Vec3{c.x, c.y, 0});
                all.add(Vec3{c.x + fall.x, c.y + fall.y, 0});
            }
            ground = {all.low, Vec3{all.high.x, all.low.y, 0}, all.high, Vec3{all.low.x, all.high.y, 0}};
            // The rectangle may reach behind the eye. Of a plane, the nearest that is seen is in a corner of the picture; the depth
            // is to begin no nearer than that, or it would be too coarse to tell an edge from the face before it.
            double from = std::numeric_limits<double>::infinity(), seen = from;
            for (const Vec3 corner : ground)
            {
                from = std::min(from, projection.depth(corner));
                farthest = std::max(farthest, projection.depth(corner));
            }
            if (camera.perspective)
            {
                for (const Vec2 pixel : {Vec2{0, 0}, Vec2{projection.width(), 0}, Vec2{0, projection.height()}, Vec2{projection.width(), projection.height()}})
                    if (const Vec3 way = projection.ray(pixel).direction; way.z < 0)
                        seen = std::min(seen, eye.z * dot(way, forward) / -way.z);
                from = std::max(from, seen);
            }
            nearest = std::min(nearest, from);
        }
        if (picture.overlay != nullptr)
        {
            for (const auto& line : picture.overlay->lines)
            {
                reach(line.a);
                if (!line.endless)
                    reach(line.b);
            }
            for (const auto& fill : picture.overlay->fills)
                for (const Vec3 p : fill.first)
                    reach(p);
        }
        if (!camera.perspective || projection.depth({}) > 0) // the axes behind the eye are cut off
            reach({});
        farthest = std::max(farthest * 1.02, 1.0) + 10;
        if (camera.perspective)
            nearest = std::max(nearest * 0.98 - 10, std::max(1.0, farthest * 2e-5));
        else
            nearest = std::min(nearest * 1.02, 0.0) - 1000;
        Matrix toClip = projection.viewMatrix();
        toClip[12] = toClip[13] = toClip[14] = 0; // positions are relative to the eye already
        const Matrix turn = toClip;
        toClip = cropped(toClip * projection.projectionMatrix(nearest, farthest));

        // The ground is a plane: 1 if its upper side is seen, -1 if its lower one, 0 if none is.
        const int groundSide = !camera.perspective || model.fog.shown || !style.showGround || picture.behind || picture.photo != nullptr ? 0 : eye.z >= 0 ? 1 : style.groundFromBelow ? -1 : 0;
        const Color mist = model.fog.useBackground ? style.background : model.fog.color;
        const auto fadeOf = [&](const Place& place) {
            if (place.where == Place::Where::Outside && !document.path().empty())
                return place.similar ? picture.surroundings.fadeSimilar : picture.surroundings.fadeRest;
            return place.hiddenShown ? 0.4 : 0.0;
        };
        bool veils = groundSide != 0;
        // The sky changes evenly from the horizon to the upper border of the picture.
        double skyTop = 1e-3;
        for (const double x : {0.0, static_cast<double>(width)})
            for (const double y : {0.0, static_cast<double>(height)})
                if (const Vec3 way = projection.ray({x, y}).direction; dot(way, forward) > 1e-6)
                    skyTop = std::max(skyTop, way.z / dot(way, forward));
        // What is seen through that which is faded, below the horizon.
        Color backdrop = model.fog.shown ? mist : style.background;
        if (groundSide == 1)
        {
            const auto through = [&](std::uint8_t back, std::uint8_t over) { return static_cast<std::uint8_t>(std::lround(std::lerp(double(back), double(over), style.ground.a / 255.0))); };
            backdrop = {through(backdrop.r, style.ground.r), through(backdrop.g, style.ground.g), through(backdrop.b, style.ground.b), 255};
        }
        const auto common = [&](gfx::ShaderEffect& effect) {
            Device::set(effect, "Veil", veils ? style.ground : Color{0, 0, 0, 0});
            Device::set(effect, "EyeHeight", eye.z);
            Device::set(effect, "ToClip", toClip);
            effect.SetUniformVec4("Forward", static_cast<float>(forward.x), static_cast<float>(forward.y), static_cast<float>(forward.z), camera.perspective ? 0.0F : 1.0F);
            const double size = extent.isEmpty() ? 1000 : extent.diagonal();
            const double begin = extent.isEmpty() ? 0 : std::max(0.0, projection.depth(extent.center()) - size / 2);
            Device::set(effect, "FogOn", model.fog.shown ? 1 : 0);
            effect.SetUniformVec2("FogRange", static_cast<float>(begin + size * model.fog.from), static_cast<float>(begin + size * model.fog.to));
            Device::set(effect, "FogColor", mist);
            Device::set(effect, "Behind", backdrop);
            Device::set(effect, "SkyTop", skyTop);
            Device::set(effect, "Above", style.showSky && !model.fog.shown ? style.sky : Color{0, 0, 0, 0});
        };
        // What lies in the plane of a cut is cut away: numbers of single precision could not decide it.
        const double inPlane = 0.02 + farthest * 2e-6;
        const auto cutBy = [&](gfx::ShaderEffect& effect, const std::vector<Plane>& cuts) {
            static constexpr const char* names[] = {"Cut0", "Cut1", "Cut2", "Cut3"};
            const auto count = std::min<std::size_t>(4, cuts.size());
            Device::set(effect, "CutCount", static_cast<int>(count));
            for (std::size_t i = 0; i < count; ++i)
                effect.SetUniformVec4(names[i], static_cast<float>(cuts[i].normal.x), static_cast<float>(cuts[i].normal.y), static_cast<float>(cuts[i].normal.z),
                                      static_cast<float>(cuts[i].distance(eye) + inPlane));
        };

        // ---- the shadows first: they are drawn into a target of their own ----
        Matrix toShadow{};
        if (shadows)
        {
            const Vec3 back = -sun, right = normalized(cross(back, std::abs(back.z) > 0.99 ? Y_AXIS : Z_AXIS)), up = cross(right, back);
            Vec3 low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
            for (const Place& place : places)
                if (const Shape& shape = picture.shapes.of(model, model.definition(place.definition)); !shape.box.isEmpty())
                    for (const Vec3 corner : shape.box.corners())
                    {
                        const Vec3 p = place.shadow.point(corner) - eye, s{dot(p, right), dot(p, up), dot(p, back)};
                        low = {std::min(low.x, s.x), std::min(low.y, s.y), std::min(low.z, s.z)};
                        high = {std::max(high.x, s.x), std::max(high.y, s.y), std::max(high.z, s.z)};
                    }
            const Vec3 room = (high - low) * 0.01 + Vec3{1, 1, 1};
            low -= room;
            high += room;
            const Vec3 size = high - low;
            toShadow = {2 * right.x / size.x, 2 * up.x / size.y, back.x / size.z, 0, 2 * right.y / size.x, 2 * up.y / size.y, back.y / size.z, 0,
                        2 * right.z / size.x, 2 * up.z / size.y, back.z / size.z, 0, -(high.x + low.x) / size.x, -(high.y + low.y) / size.y, -low.z / size.z, 1};
            const auto bound = graphics.GetRenderTargets();
            const auto viewport = graphics.getViewportProperty();
            if (!d.shadow)
                d.shadow = std::make_unique<gfx::RenderTarget2D>(graphics, Device::SHADOW_SIZE, Device::SHADOW_SIZE, false, gfx::SurfaceFormat::Color, gfx::DepthFormat::Depth24);
            graphics.SetRenderTarget(d.shadow.get());
            graphics.Clear(gfx::ClearOptions::Target | gfx::ClearOptions::DepthBuffer, xna::Color::White, 1.0F, 0);
            graphics.setBlendStateProperty(gfx::BlendState::Opaque);
            graphics.setDepthStencilStateProperty(gfx::DepthStencilState::Default);
            graphics.setRasterizerStateProperty(gfx::RasterizerState::CullNone);
            Device::apply(*d.depth);
            Device::set(*d.depth, "ToShadow", toShadow);
            for (const Place& place : places)
            {
                const auto& solid = d.solid(model, model.definition(place.definition), picture.shapes.of(model, model.definition(place.definition)), visibility);
                const bool strays = model.shadows.fromEdges && solid.strays;
                if (!place.castsShadows || (!solid.faces && !strays))
                    continue;
                Device::set(*d.depth, "ToEye", matrixOf(fromEye(place.shadow)));
                cutBy(*d.depth, place.cuts);
                if (strays)
                {
                    graphics.SetVertexBuffer(solid.strays.get());
                    // As thick as the soft border of a shadow, or only dots of it would be left.
                    for (int i = 0; i < 9; ++i)
                    {
                        Matrix moved = toShadow;
                        moved[12] += (i % 3 - 1) * 2.0 / Device::SHADOW_SIZE;
                        moved[13] += (i / 3 - 1) * 2.0 / Device::SHADOW_SIZE;
                        Device::set(*d.depth, "ToShadow", moved);
                        graphics.DrawPrimitives(gfx::PrimitiveType::LineList, 0, solid.strayCount);
                    }
                    Device::set(*d.depth, "ToShadow", toShadow);
                }
                if (!solid.faces)
                    continue;
                graphics.SetVertexBuffer(solid.faces.get());
                for (const auto& batch : solid.batches)
                {
                    if (!batch.casts)
                        continue;
                    const Id m = batch.front != NONE ? batch.front : place.material;
                    if (model.materials.has(m) && model.materials[m].color.a < 128)
                        continue; // glass
                    graphics.DrawPrimitives(gfx::PrimitiveType::TriangleList, batch.first, batch.triangles);
                }
            }
            if (bound.empty())
                graphics.SetRenderTarget(nullptr);
            else
                graphics.SetRenderTargets(bound);
            graphics.setViewportProperty(viewport);
        }

        // ---- behind everything ----
        const Color clear = picture.behind.value_or(model.fog.shown ? mist : style.background); // the sky is in the fog, too
        graphics.Clear(gfx::ClearOptions::Target | gfx::ClearOptions::DepthBuffer, xna::Color(clear.r, clear.g, clear.b), 1.0F, 0);
        graphics.setBlendStateProperty(gfx::BlendState::Opaque);
        graphics.setDepthStencilStateProperty(gfx::DepthStencilState::None);
        graphics.setRasterizerStateProperty(gfx::RasterizerState::CullNone);
        if (!picture.behind && camera.perspective && !model.fog.shown && (style.showSky || style.showGround))
        {
            SkyVertex corners[4];
            for (int i = 0; i < 4; ++i)
            {
                const double x = i % 2, y = i / 2;
                corners[i].position[0] = static_cast<float>(x * 2 - 1);
                corners[i].position[1] = static_cast<float>(1 - y * 2);
                // Not of length one: these change evenly over the picture.
                const Ray ray = projection.ray({part.x + x * part.width, part.y + y * part.height});
                put(corners[i].ray, ray.direction / dot(ray.direction, forward));
            }
            const SkyVertex strip[] = {corners[0], corners[1], corners[2], corners[1], corners[3], corners[2]};
            gfx::VertexBuffer buffer(graphics, skyLayout(), 6, gfx::BufferUsage::WriteOnly);
            buffer.SetData(strip, 6);
            Device::apply(*d.sky);
            Device::set(*d.sky, "Background", style.background);
            Device::set(*d.sky, "Sky", style.sky);
            Device::set(*d.sky, "Ground", style.ground);
            Device::set(*d.sky, "SkyTop", skyTop);
            Device::set(*d.sky, "ShowSky", style.showSky ? 1 : 0);
            Device::set(*d.sky, "ShowGround", groundSide);
            graphics.SetVertexBuffer(&buffer);
            graphics.DrawPrimitives(gfx::PrimitiveType::TriangleList, 0, 2);
            graphics.SetVertexBuffer(nullptr);
        }

        const auto drawSheet = [&](const auto& sheet, double left, double top, double w, double h, double across, double down, double opacity, bool repeats) {
            SkyVertex corners[6]{};
            for (int i = 0; i < 6; ++i)
            {
                const double x = i == 1 || i == 3 || i == 4 ? 1 : 0, y = i == 2 || i >= 4 ? 1 : 0;
                corners[i].position[0] = static_cast<float>(((left + x * w) / width * 2 - 1) * partX + moveX);
                corners[i].position[1] = static_cast<float>((1 - (top + y * h) / height * 2) * partY + moveY);
                put(corners[i].ray, {x * across, y * down, 0});
            }
            gfx::VertexBuffer buffer(graphics, skyLayout(), 6, gfx::BufferUsage::WriteOnly);
            buffer.SetData(corners, 6);
            graphics.setBlendStateProperty(d.over);
            graphics.setDepthStencilStateProperty(gfx::DepthStencilState::None);
            graphics.setRasterizerStateProperty(gfx::RasterizerState::CullNone);
            Device::apply(*d.sheet);
            Device::set(*d.sheet, "Map", 0);
            Device::set(*d.sheet, "Opacity", opacity);
            d.sheet->SetTexture(0, *sheet.texture);
            graphics.getSamplerStatesProperty()[0] = repeats ? d.repeat : gfx::SamplerState::LinearClamp;
            graphics.SetVertexBuffer(&buffer);
            graphics.DrawPrimitives(gfx::PrimitiveType::TriangleList, 0, 2);
            graphics.SetVertexBuffer(nullptr);
        };
        const auto drawWatermarks = [&](bool inFront) {
            if (!style.showWatermarks)
                return;
            for (const Watermark& mark : style.watermarks)
            {
                const auto* sheet = mark.inFront == inFront ? d.texture(model, mark.texture) : nullptr;
                if (sheet == nullptr)
                    continue;
                const double aspect = static_cast<double>(sheet->width) / sheet->height;
                double w = width, h = height, left = 0, top = 0, across = 1, down = 1;
                if (mark.fit == Watermark::Fit::Whole)
                {
                    h = std::min<double>(height, width / aspect);
                    w = h * aspect;
                    left = (width - w) / 2;
                    top = (height - h) / 2;
                }
                else if (mark.fit == Watermark::Fit::Tile)
                {
                    down = 1 / mark.scale;
                    across = width / (height * mark.scale * aspect);
                }
                else if (mark.fit == Watermark::Fit::Place)
                {
                    h = height * mark.scale;
                    w = h * aspect;
                    left = (width - w) * mark.x;
                    top = (height - h) * mark.y;
                }
                drawSheet(*sheet, left, top, w, h, across, down, mark.opacity / 100.0, mark.fit == Watermark::Fit::Tile);
            }
        };
        const auto drawPhoto = [&](double opacity) {
            const auto* sheet = picture.photo != nullptr && opacity > 0 ? d.texture(model, picture.photo->texture) : nullptr;
            if (sheet == nullptr)
                return;
            const double h = projection.photoHeight(), w = h * picture.photo->aspect;
            const Vec2 corner = projection.fromPhoto({-picture.photo->aspect / 2, 0.5});
            drawSheet(*sheet, corner.x, corner.y, w, h, 1, 1, opacity, false);
        };
        if (!picture.behind)
            drawWatermarks(false);
        drawPhoto(1);

        const auto drawLoose = [&](const Loose& loose, const Matrix& clip, double pull, bool dotted = false, bool inFog = false) {
            const Matrix still = matrixOf({});
            graphics.setBlendStateProperty(d.over);
            graphics.setRasterizerStateProperty(gfx::RasterizerState::CullNone);
            if (!loose.triangles.empty())
            {
                gfx::VertexBuffer buffer(graphics, flatLayout(), static_cast<int>(loose.triangles.size()), gfx::BufferUsage::WriteOnly);
                buffer.SetData(loose.triangles.data(), static_cast<int>(loose.triangles.size()));
                Device::apply(*d.flat);
                common(*d.flat);
                Device::set(*d.flat, "ToClip", clip);
                Device::set(*d.flat, "ToEye", still);
                Device::set(*d.flat, "Pull", pull);
                Device::set(*d.flat, "Dotted", dotted ? 1 : 0);
                Device::set(*d.flat, "DotSize", std::max(1.0, std::round(scale)));
                cutBy(*d.flat, {});
                graphics.SetVertexBuffer(&buffer);
                graphics.DrawPrimitives(gfx::PrimitiveType::TriangleList, 0, static_cast<int>(loose.triangles.size() / 3));
                graphics.SetVertexBuffer(nullptr);
            }
            if (!loose.lines.empty())
            {
                gfx::VertexBuffer buffer(graphics, edgeLayout(), static_cast<int>(loose.lines.size()), gfx::BufferUsage::WriteOnly);
                buffer.SetData(loose.lines.data(), static_cast<int>(loose.lines.size()));
                Device::apply(*d.edges);
                common(*d.edges);
                Device::set(*d.edges, "ToClip", clip);
                Device::set(*d.edges, "ToEye", still);
                d.edges->SetUniformVec2("Viewport", static_cast<float>(part.width), static_cast<float>(part.height));
                Device::set(*d.edges, "EdgeColors", 0);
                Device::set(*d.edges, "ProfileWidth", 0.0);
                Device::set(*d.edges, "Extension", 0.0);
                Device::set(*d.edges, "DepthCue", Vec3{});
                if (!inFog)
                    Device::set(*d.edges, "FogOn", 0);
                Device::set(*d.edges, "Fade", 0.0);
                Device::set(*d.edges, "DashLength", 7 * scale);
                Device::set(*d.edges, "Stub", 0.0);
                Device::set(*d.edges, "Shake", 0.0);
                Device::set(*d.edges, "Pull", pull);
                cutBy(*d.edges, {});
                d.drawEdges(static_cast<int>(loose.lines.size() / 4), buffer);
                graphics.SetVertexBuffer(nullptr);
            }
        };

        // What is nearer or farther than the depth buffer counts is put at its beginning or end. A line that goes through there
        // would get a wrong depth all along, so it is drawn in pieces.
        const auto longLine = [&](Loose& to, Vec3 a, Vec3 b, Color color, double lineWidth, bool dashed) {
            const double from = dot(a - eye, forward), until = dot(b - eye, forward);
            std::vector<double> at{0, 1};
            for (const double border : {nearest, farthest})
                if ((from - border) * (until - border) < 0)
                    at.push_back((border - from) / (until - from));
            std::ranges::sort(at);
            for (std::size_t i = 0; i + 1 < at.size(); ++i)
                to.line(a + (b - a) * at[i], a + (b - a) * at[i + 1], color, lineWidth, dashed);
        };
        const Transform world = document.activeTransform();
        const auto length3 = [](Vec3 v) { return normalized(v); };
        const Transform frame = document.path().empty() ? model.axes : world;
        const auto drawAxes = [&](const Matrix& clip, double far, double pull) {
            Loose axes{eye, {}, {}};
            const Vec3 o = frame.t;
            const double l = far * 0.4 + distance(o, eye);
            const Vec3 directions[] = {length3(frame.x), length3(frame.y), length3(frame.z)};
            static constexpr Color shades[] = {{214, 40, 40, 255}, {30, 150, 50, 255}, {40, 80, 220, 255}};
            for (int i = 0; i < 3; ++i)
            {
                longLine(axes, o, o + directions[i] * l, shades[i], scale, false);
                longLine(axes, o, o - directions[i] * l, shades[i], scale, true);
            }
            drawLoose(axes, clip, pull, false, true);
        };
        // The dashes begin at the point of a guide, so that they are at the same places however far it goes.
        const auto drawGuides = [&](const Matrix& clip, double far, double pull) {
            if (!style.showGuides)
                return;
            Loose guides{eye, {}, {}};
            for (const Place& place : places)
                for (const Definition& definition = model.definition(place.definition); const Id g : definition.guides.ids())
                {
                    const Guide& guide = definition.guides[g];
                    if (!guide.isLine() || !isShown(model, guide))
                        continue;
                    const bool chosen = place.where == Place::Where::Active && marked.contains({Entity::Kind::Guide, g});
                    const Vec3 p = place.world.point(guide.point), way = normalized(place.world.vector(guide.direction)) * (far * 0.4 + distance(p, eye));
                    for (const Vec3 half : {way, -way})
                        longLine(guides, p, p + half, chosen ? selected : style.guides, scale, true);
                }
            drawLoose(guides, clip, pull, false, true);
        };
        // Axes and guides go on beyond everything. What of them is behind the model it covers afterwards.
        const double beyondAll = std::max(1e7, farthest * 50);
        const Matrix toHorizon = cropped(turn * projection.projectionMatrix(camera.perspective ? 1.0 : -beyondAll, beyondAll));
        const auto drawEndless = [&] {
            if (style.showAxes)
                drawAxes(toHorizon, beyondAll, 0);
            drawGuides(toHorizon, beyondAll, 0);
        };
        drawEndless();

        // ---- faces ----
        struct Draw
        {
            const Place* place;
            const Device::Solid* solid;
            const Device::Solid::Batch* batch;
            double depth;
            int first, triangles;
        };
        std::vector<Draw> opaque, transparent;
        const bool materials = style.faces == Style::Faces::Shaded || style.faces == Style::Faces::Textured;
        const auto isClear = [&](Id material) {
            if (!model.materials.has(material))
                return false;
            if (model.materials[material].color.a < 255)
                return true;
            const auto* map = style.faces == Style::Faces::Textured ? d.texture(model, material) : nullptr;
            return map != nullptr && map->kind == Device::Texture::Kind::Pale;
        };
        for (const Place& place : places)
        {
            const Definition& definition = model.definition(place.definition);
            used.insert(stampWithOpenings(model, definition));
            const auto& solid = d.solid(model, definition, picture.shapes.of(model, definition), visibility);
            const Shape& shape = picture.shapes.of(model, definition);
            const double depth = shape.box.isEmpty() ? 0 : projection.depth(place.world.point(shape.box.center()));
            for (const auto& batch : solid.batches)
            {
                const bool clearly = style.xray || (materials && !style.colorByLayer && style.transparency &&
                                                    (isClear(batch.front != NONE ? batch.front : place.material) || isClear(batch.back != NONE ? batch.back : place.material)));
                (clearly ? transparent : opaque).push_back({&place, &solid, &batch, depth, batch.first, batch.triangles});
            }
        }
        // One by one, unless there are so many that it would take too long.
        std::size_t count = 0;
        for (const Draw& one : transparent)
            count += one.batch->parts.size();
        if (count <= 5000)
        {
            std::vector<Draw> single;
            single.reserve(count);
            for (const Draw& one : transparent)
                for (const auto& face : one.batch->parts)
                {
                    const Vec3 center = one.place->world.point(face.center);
                    single.push_back({one.place, one.solid, one.batch, camera.perspective ? distance(center, eye) : projection.depth(center), face.first, face.triangles});
                }
            transparent = std::move(single);
        }
        std::ranges::stable_sort(transparent, std::greater{}, &Draw::depth);

        const bool ownSun = model.shadows.shown || model.shadows.useSunForShading;
        // Without the sun the light comes from the viewer, a little from the left.
        const Vec3 light = ownSun ? (sun.z > 0 ? sun : Vec3{0, 0, 1}) : normalized(-camera.withThreePoints().forward() + camera.upward() * 0.05 - camera.right() * 0.1);
        // At night next to nothing is left of the light, whatever is set.
        const bool night = ownSun && sun.z <= 0;
        const double ambient = night ? 0.2 : ownSun ? 0.2 + model.shadows.dark / 100.0 : 0.42, diffuse = night ? 0 : ownSun ? model.shadows.light / 100.0 : 0.75;
        const gfx::RasterizerState& facesBehind = (style.profiles && style.profileWidth > 1) || style.depthCue ? d.behind : d.closeBehind;
        const auto drawFaces = [&](const std::vector<Draw>& draws) {
            if (draws.empty() || style.faces == Style::Faces::Wireframe)
                return;
            gfx::ShaderEffect& effect = *d.faces;
            Device::apply(effect);
            common(effect);
            Device::set(effect, "Light", light);
            Device::set(effect, "Ambient", style.faces == Style::Faces::HiddenLine ? 1.0 : ambient);
            Device::set(effect, "Diffuse", style.faces == Style::Faces::HiddenLine ? 0.0 : diffuse);
            Device::set(effect, "GroundShadow", 0);
            Device::set(effect, "ShadowTexel", 1.0 / Device::SHADOW_SIZE);
            Device::set(effect, "ToShadow", toShadow);
            Device::set(effect, "FrontMap", 0);
            Device::set(effect, "BackMap", 1);
            Device::set(effect, "ShadowMap", 2);
            const Place* last = nullptr;
            const Device::Solid::Batch* like = nullptr;
            for (const Draw& one : draws)
            {
                if (one.place == last && one.batch == like)
                {
                    graphics.DrawPrimitives(gfx::PrimitiveType::TriangleList, one.first, one.triangles);
                    continue;
                }
                like = one.batch;
                const Place& place = *one.place;
                if (&place != last)
                {
                    last = &place;
                    const Transform t = fromEye(place.world), back = place.world.inverse();
                    Device::set(effect, "ToEye", matrixOf(t));
                    // Normals go by the transposed inverse.
                    Device::set(effect, "ToNormal", matrixOf({{back.x.x, back.y.x, back.z.x}, {back.x.y, back.y.y, back.z.y}, {back.x.z, back.y.z, back.z.z}, {}}));
                    cutBy(effect, place.cuts);
                    Device::set(effect, "Fade", fadeOf(place));
                    // A picture is seen before the face it lies on, which is moved back.
                    graphics.setRasterizerStateProperty(model.definition(place.definition).isPicture ? gfx::RasterizerState::CullNone : facesBehind);
                    graphics.SetVertexBuffer(one.solid->faces.get());
                }
                // What casts its shadow in another position than it is seen in would lie half in a shadow of its own.
                Device::set(effect, "ShadowOn", shadows && model.shadows.onFaces && !place.turnedToSun && place.receivesShadows && one.batch->receives ? 1 : 0);
                const auto side = [&](Id own, Color usual, const char* color, const char* textured, const char* holes, const char* tile, int unit) {
                    const Id m = own != NONE ? own : place.material;
                    Color shade = usual;
                    const Device::Texture* map = nullptr;
                    if (style.colorByLayer && materials)
                        shade = model.layers.has(one.batch->layer) ? model.layers[one.batch->layer].color : usual;
                    else if (materials && model.materials.has(m))
                    {
                        const Material& material = model.materials[m];
                        shade = material.color;
                        if (style.faces == Style::Faces::Textured && !material.texture.empty())
                            map = d.texture(model, m);
                        effect.SetUniformVec2(tile, static_cast<float>(material.width), static_cast<float>(material.height));
                    }
                    else if (style.faces == Style::Faces::HiddenLine)
                        shade = style.background;
                    if (!style.transparency)
                        shade.a = 255;
                    if (style.xray)
                        shade.a = static_cast<std::uint8_t>(shade.a / 2);
                    Device::set(effect, color, shade);
                    Device::set(effect, textured, map != nullptr ? 1 : 0);
                    Device::set(effect, holes, map != nullptr && style.transparency && map->kind == Device::Texture::Kind::Holes ? 1 : 0);
                    effect.SetTexture(unit, map != nullptr ? *map->texture : *d.white);
                };
                side(one.batch->front, style.front, "FrontColor", "FrontTextured", "FrontHoles", "FrontTile", 0);
                side(one.batch->back, style.back, "BackColor", "BackTextured", "BackHoles", "BackTile", 1);
                effect.SetTexture(2, shadows ? static_cast<gfx::Texture2D&>(*d.shadow) : *d.white);
                graphics.getSamplerStatesProperty()[0] = d.repeat;
                graphics.getSamplerStatesProperty()[1] = d.repeat;
                graphics.getSamplerStatesProperty()[2] = gfx::SamplerState::PointClamp;
                graphics.DrawPrimitives(gfx::PrimitiveType::TriangleList, one.first, one.triangles);
            }
            graphics.SetVertexBuffer(nullptr);
        };
        gfx::DepthStencilState reading;
        reading.setDepthBufferWriteEnableProperty(false);

        if (onGround)
        {
            // Under the model, as far as the shadows go.
            graphics.setBlendStateProperty(d.over);
            graphics.setDepthStencilStateProperty(gfx::DepthStencilState::None);
            graphics.setRasterizerStateProperty(gfx::RasterizerState::CullNone);
            const Vec3 corners[] = {ground[0], ground[1], ground[2], ground[0], ground[2], ground[3]};
            FaceVertex vertices[6]{};
            for (int i = 0; i < 6; ++i)
                put(vertices[i].position, corners[i] - eye);
            gfx::VertexBuffer buffer(graphics, faceLayout(), 6, gfx::BufferUsage::WriteOnly);
            buffer.SetData(vertices, 6);
            gfx::ShaderEffect& effect = *d.faces;
            Device::apply(effect);
            common(effect);
            Device::set(effect, "ToEye", matrixOf({}));
            Device::set(effect, "ToNormal", matrixOf({}));
            Device::set(effect, "GroundShadow", 1);
            Device::set(effect, "Ambient", 0.2 + 0.8 * model.shadows.dark / 100.0);
            Device::set(effect, "ShadowTexel", 1.0 / Device::SHADOW_SIZE);
            Device::set(effect, "ToShadow", toShadow);
            Device::set(effect, "FrontMap", 0);
            Device::set(effect, "BackMap", 1);
            Device::set(effect, "ShadowMap", 2);
            effect.SetTexture(0, *d.white);
            effect.SetTexture(1, *d.white);
            effect.SetTexture(2, *d.shadow);
            graphics.getSamplerStatesProperty()[2] = gfx::SamplerState::PointClamp;
            cutBy(effect, {});
            graphics.SetVertexBuffer(&buffer);
            graphics.DrawPrimitives(gfx::PrimitiveType::TriangleList, 0, 2);
            graphics.SetVertexBuffer(nullptr);
        }

        graphics.setBlendStateProperty(gfx::BlendState::Opaque);
        graphics.setDepthStencilStateProperty(gfx::DepthStencilState::Default);
        graphics.setRasterizerStateProperty(facesBehind);
        drawFaces(opaque);
        // The faces can still hide lines, but the photograph is seen through them.
        if (picture.photo != nullptr && picture.model && picture.photo->cover > 0)
        {
            drawPhoto(picture.photo->cover / 100.0);
            drawEndless();
        }

        // ---- edges ----
        const auto drawEdges = [&](bool behind, double stub = 0, double shake = 0) {
            gfx::ShaderEffect& effect = *d.edges;
            graphics.setBlendStateProperty(d.over);
            graphics.setRasterizerStateProperty(gfx::RasterizerState::CullNone);
            Device::apply(effect);
            common(effect);
            effect.SetUniformVec2("Viewport", static_cast<float>(part.width), static_cast<float>(part.height));
            Device::set(effect, "Width", scale);
            Device::set(effect, "ProfileWidth", style.profiles && !behind ? style.profileWidth * scale : 0.0);
            Device::set(effect, "Extension", style.extension && !behind ? style.extensionLength * scale : 0.0);
            Device::set(effect, "DepthCue", style.depthCue && !behind ? Vec3{std::max(0.0, extent.isEmpty() ? 0 : nearest), farthest, style.depthCueWidth * scale} : Vec3{});
            Device::set(effect, "DashLength", 7 * scale);
            Device::set(effect, "Stub", stub * scale);
            Device::set(effect, "Shake", shake);
            Device::set(effect, "Pull", 0.000004);
            for (const Place& place : places)
            {
                const auto& solid = d.solid(model, model.definition(place.definition), picture.shapes.of(model, model.definition(place.definition)), visibility);
                if (!solid.edges)
                    continue;
                // The lines of what is selected have its color, too.
                const bool chosen = place.where == Place::Where::Inside && !picture.boxesOnly && marked.contains({Entity::Kind::Instance, place.instance});
                const Color line = !chosen ? style.edge : document.activeContent().instances[place.instance].locked ? style.locked : selected;
                Device::set(effect, "EdgeColor", behind ? Color{line.r, line.g, line.b, 90} : line);
                Device::set(effect, "EdgeColors", !chosen && style.edgeColors == Style::EdgeColors::ByAxis ? 2 : 0);
                Device::set(effect, "ToEye", matrixOf(fromEye(place.world)));
                Device::set(effect, "Fade", fadeOf(place));
                cutBy(effect, place.cuts);
                d.drawEdges(solid.edgeCount, *solid.edges);
            }
            graphics.SetVertexBuffer(nullptr);
        };
        const bool edges = style.edges || style.faces == Style::Faces::Wireframe;
        if (edges && style.backEdges && style.faces != Style::Faces::Wireframe)
        {
            graphics.setDepthStencilStateProperty(gfx::DepthStencilState::None);
            drawEdges(true);
        }
        if (edges)
        {
            graphics.setDepthStencilStateProperty(gfx::DepthStencilState::Default);
            drawEdges(false, 0, style.jitter ? 1 : 0);
            if (style.jitter)
                drawEdges(false, 0, 2);
            if (style.endpoints)
                drawEdges(false, style.endpointLength);
        }
        // ---- the selection ----
        Loose chosenLines{eye, {}, {}}, dots{eye, {}, {}};
        if (!marked.empty())
        {
            const Definition& active = document.activeContent();
            for (const Entity& entity : marked)
            {
                if (!document.exists(entity))
                    continue;
                if (entity.kind == Entity::Kind::Edge)
                {
                    // What is not to be seen otherwise shows that it is selected, too.
                    const Edge& edge = active.mesh.edges[entity.id];
                    const auto [a, b] = active.mesh.ends(entity.id);
                    chosenLines.line(world.point(a), world.point(b), selected, 3 * scale, edge.soft || edge.hidden);
                }
                else if (entity.kind == Entity::Kind::Face)
                {
                    const auto& corners = picture.shapes.corners(model, active, entity.id);
                    for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                        dots.triangle(world.point(corners[i]), world.point(corners[i + 1]), world.point(corners[i + 2]), selectedDots);
                }
                else if (entity.kind == Entity::Kind::Instance)
                {
                    const Instance& instance = active.instances[entity.id];
                    const Box box = model.bounds(instance.definition);
                    if (!box.isEmpty())
                        chosenLines.box(box, placeOf(instance, model.definition(instance.definition), world, camera), instance.locked ? style.locked : selected, 1.6 * scale);
                }
            }
        }

        // What lies behind faces that one can see through is paler: it is there before them.
        graphics.setDepthStencilStateProperty(gfx::DepthStencilState::Default);
        if (style.showAxes)
            drawAxes(toClip, farthest, 0);
        if (!transparent.empty())
        {
            drawLoose(chosenLines, toClip, 0.00005);
            graphics.setBlendStateProperty(d.over);
            graphics.setDepthStencilStateProperty(reading);
            graphics.setRasterizerStateProperty(facesBehind);
            drawFaces(transparent);
        }

        // ---- what is neither edge nor face ----
        Loose loose{eye, {}, {}};
        for (const Place& place : places)
        {
            const Definition& definition = model.definition(place.definition);
            if (style.showGuides)
                for (const Id g : definition.guides.ids())
                {
                    const Guide& guide = definition.guides[g];
                    if (!isShown(model, guide))
                        continue;
                    const Vec3 p = place.world.point(guide.point);
                    const bool chosen = place.where == Place::Where::Active && marked.contains({Entity::Kind::Guide, g});
                    const Color color = chosen ? selected : style.guides;
                    if (!guide.isLine())
                    {
                        const Vec3 u = camera.right() * (5 * projection.pixelSize(p) * scale), v = camera.upward() * (5 * projection.pixelSize(p) * scale);
                        loose.line(p - u - v, p + u + v, color, scale);
                        loose.line(p - u + v, p + u - v, color, scale);
                        if (guide.from)
                            loose.line(place.world.point(*guide.from), p, color, scale, true);
                    }
                }
            const Notation& notation = model.notation;
            // The mark at the end of a line, which comes there in the given direction; nearer to the viewer by the lift.
            // A slash keeps away from the other line that ends there.
            const auto end = [&](Notation::End kind, Vec3 tip, Vec3 way, Color color, double lift, Vec3 other = {}) {
                const Vec3 toEye = normalized(camera.perspective ? eye - tip : -forward);
                const double pixel = projection.pixelSize(tip) * scale;
                const Vec3 side = normalized(cross(way, toEye));
                const auto at = [&](double along, double across) { return tip + way * (along * pixel) + side * (across * pixel) + toEye * (lift * (std::abs(along) + std::abs(across)) * pixel); };
                switch (kind)
                {
                case Notation::End::None: break;
                case Notation::End::Slash:
                {
                    const auto seenFrom = [&](Vec3 v) { return normalized(v - toEye * dot(v, toEye)); };
                    const Vec3 along = seenFrom(way);
                    Vec3 slash = normalized(along - side);
                    if (length(other) > 0 && std::abs(dot(slash, seenFrom(other))) > 0.9)
                        slash = normalized(along + side);
                    loose.line(tip - slash * (7 * pixel), tip + slash * (7 * pixel), color, 2 * scale);
                    break;
                }
                case Notation::End::Dot:
                    for (int k = 0; k < 10; ++k)
                    {
                        const Vec3 up = cross(toEye, side);
                        const auto rim = [&](int i) { return tip + (side * std::cos(i * 0.2 * std::numbers::pi) + up * std::sin(i * 0.2 * std::numbers::pi)) * (3.5 * pixel) + toEye * ((1 + lift * 3.5) * pixel); };
                        loose.triangle(tip + toEye * ((1 + lift * 3.5) * pixel), rim(k), rim(k + 1), color);
                    }
                    break;
                case Notation::End::Arrow: loose.triangle(tip, at(-10, 3), at(-10, -3), color); break;
                case Notation::End::OpenArrow:
                    loose.line(tip, at(-9, 4), color, scale);
                    loose.line(tip, at(-9, -4), color, scale);
                    break;
                }
            };
            for (const Id n : definition.notes.ids())
            {
                const Note& note = definition.notes[n];
                const auto textEnd = textEndOf(note, place.world, projection, scale);
                if (note.onScreen || note.leader == Note::Leader::None || !textEnd || !isShown(model, note))
                    continue;
                const Vec3 a = place.world.point(note.anchor), text = *textEnd;
                if (distance(a, text) < TOLERANCE)
                    continue;
                // The end at the text comes nearer to the viewer, which is not seen, so that the line does not run into
                // the face it points at.
                const Vec3 back = camera.perspective ? eye - text : -forward;
                const double near = 3 * distance(a, text);
                const Vec3 b = text + normalized(back) * (camera.perspective ? std::min(near, 0.7 * length(back)) : near);
                const bool chosen = place.where == Place::Where::Active && marked.contains({Entity::Kind::Note, n});
                const Color color = chosen ? selected : note.writing(notation).color.value_or(inkOn(style.background));
                loose.line(a, b, color, scale);
                loose.line(b, b + camera.right() * (levelPartOf(note, place.world, projection, scale) * projection.pixelSize(b) * scale), color, scale);
                end(note.end.value_or(notation.textEnd), a, normalized(a - text), color, 3);
            }
            for (const Id n : definition.dimensions.ids())
            {
                const Dimension& one = definition.dimensions[n];
                const Projection seen(camera, width / scale, height / scale);
                if (!isShown(model, one) || !isLegible(one, place.world, seen, notation))
                    continue;
                const bool chosen = place.where == Place::Where::Active && marked.contains({Entity::Kind::Dimension, n});
                const Color color = chosen ? selected : one.writing(notation).color.value_or(inkOn(style.background));
                const auto [p, q] = lineOf(one, place.world);
                const double pixel = projection.pixelSize(lerp(p, q, 0.5)) * scale;
                const Vec3 a = place.world.point(one.a), b = place.world.point(one.b), o = place.world.vector(one.offset), along = normalized(q - p);
                const bool isLinear = one.kind == Dimension::Kind::Linear;
                if (isLinear)
                {
                    const Vec3 out = normalized(o) * (6 * pixel);
                    loose.line(a, p + out, color, scale);
                    loose.line(b, q + out, color, scale);
                }
                // The line has a gap for the number where it crosses it.
                const auto label = labelOf(one, place.world, seen, model);
                const auto pp = projection.toPixel(p), qq = projection.toPixel(q);
                double from = 1, to = 1;
                if (label && pp && qq)
                {
                    const Vec2 u = label->turnedBack(*pp * (1 / scale)), v = label->turnedBack(*qq * (1 / scale));
                    double enter = 0, leave = 1;
                    const auto clip = [&](double x, double way, double low, double high) {
                        if (std::abs(way) < 1e-9)
                        {
                            if (x <= low || x >= high)
                                leave = -1;
                            return;
                        }
                        const double s = (low - x) / way, t = (high - x) / way;
                        enter = std::max(enter, std::min(s, t));
                        leave = std::min(leave, std::max(s, t));
                    };
                    clip(u.x, v.x - u.x, label->at.x, label->at.x + label->size.x);
                    clip(u.y, v.y - u.y, label->at.y, label->at.y + label->size.y);
                    if (enter < leave)
                    {
                        // From the picture back into the model, where the farther half of a line looks shorter.
                        const double near = camera.perspective ? std::max(1e-6, dot(p - eye, forward)) : 1, far = camera.perspective ? std::max(1e-6, dot(q - eye, forward)) : 1;
                        const auto inModel = [&](double t) { return t * near / (t * near + (1 - t) * far); };
                        from = inModel(enter);
                        to = inModel(leave);
                    }
                }
                if (from > 1e-6)
                    loose.line(p, lerp(p, q, from), color, scale);
                if (to < 1 - 1e-6)
                    loose.line(lerp(p, q, to), q, color, scale);
                const Notation::End mark = one.end.value_or(notation.dimensionEnd);
                const bool isArrow = mark == Notation::End::Arrow || mark == Notation::End::OpenArrow;
                if (!isLinear && dot(o, b - a) >= 0)
                    end(mark, b, isArrow ? -along : along, color, 0);
                else if (!isLinear)
                {
                    end(mark, q, along, color, 0);
                    if (one.kind == Dimension::Kind::Diameter)
                        end(mark, p, -along, color, 0);
                }
                else if (isArrow && distance(p, q) < 30 * pixel)
                {
                    // Where the arrows have no room they come from outside.
                    end(mark, p, along, color, 0);
                    end(mark, q, -along, color, 0);
                    loose.line(p - along * (20 * pixel), p, color, scale);
                    loose.line(q, q + along * (20 * pixel), color, scale);
                }
                else
                {
                    end(mark, p, -along, color, 0, o);
                    end(mark, q, along, color, 0, o);
                }
            }
            if (style.showSections)
                for (const Id s : definition.sections.ids())
                {
                    const Section& section = definition.sections[s];
                    if (!isShown(model, section))
                        continue;
                    const bool chosen = place.where == Place::Where::Active && marked.contains({Entity::Kind::Section, s});
                    const Color color = chosen ? selected : section.active ? style.activeSection : style.inactiveSection;
                    auto corners = cornersOf(section);
                    for (Vec3& c : corners)
                        c = place.world.point(c);
                    const Vec3 way = normalized(place.world.vector(section.plane.normal)) * -0.09 * distance(corners[0], corners[1]); // where one looks
                    for (std::size_t i = 0; i < 4; ++i)
                    {
                        const Vec3 a = corners[i], b = corners[(i + 1) % 4];
                        loose.line(a, b, color, 2 * scale);
                        loose.line(a, a + way * 0.5, color, 2 * scale);
                        const auto head = arrowHead(a, way);
                        for (std::size_t k = 0; k < head.size(); k += 3)
                            loose.triangle(head[k], head[k + 1], head[k + 2], color);
                    }
                    const Color film{128, 128, 128, 26};
                    loose.triangle(corners[0], corners[1], corners[2], film);
                    loose.triangle(corners[0], corners[2], corners[3], film);
                }
            // Where the model is cut, a thick line.
            if (style.sectionCuts && style.faces != Style::Faces::Wireframe)
                for (const Plane& cut : place.cuts)
                    cutLines(picture.shapes.of(model, definition), place.world.inverse().plane(cut), [&](Vec3 a, Vec3 b) {
                        a = place.world.point(a);
                        b = place.world.point(b);
                        for (const Plane& other : place.cuts)
                            if (other.distance(lerp(a, b, 0.5)) > TOLERANCE)
                                return;
                        loose.line(a, b, style.sectionCut, style.sectionCutWidth * scale);
                    });
        }
        // The group that is open.
        if (!document.path().empty())
            if (Box box = model.bounds(document.activeDefinition()); !box.isEmpty())
            {
                // As far around it on the screen however large it is.
                const double pixel = 40 * scale * projection.pixelSize(world.point(box.center()));
                const Vec3 room{pixel / std::max(1e-9, length(world.x)), pixel / std::max(1e-9, length(world.y)), pixel / std::max(1e-9, length(world.z))};
                box.low -= room;
                box.high += room;
                loose.box(box, world, GROUP_BOX, scale, true);
            }
        graphics.setDepthStencilStateProperty(reading);
        drawGuides(toClip, farthest * 2.5, 0.00001);
        drawLoose(loose, toClip, 0.00001);

        // ---- the selection ----
        drawLoose(dots, toClip, 0.00002, true);
        if (transparent.empty())
            drawLoose(chosenLines, toClip, 0.00005);

        // ---- over everything ----
        veils = false;
        drawWatermarks(true);
        if (picture.overlay != nullptr)
        {
            Loose over{eye, {}, {}};
            for (const auto& [triangles, color] : picture.overlay->fills)
                for (std::size_t i = 0; i + 2 < triangles.size(); i += 3)
                    over.triangle(triangles[i], triangles[i + 1], triangles[i + 2], color);
            Loose endless{eye, {}, {}}, within{eye, {}, {}};
            for (const auto& line : picture.overlay->lines)
                if (const Vec3 way = normalized(line.b - line.a) * (beyondAll * 0.4 + distance(line.a, eye)); line.endless)
                    endless.line(line.a - way, line.a + way, line.color, line.width * scale, line.dashed);
                else
                    (line.isCovered ? within : over).line(line.a, line.b, line.color, line.width * scale, line.dashed, line.dotted);
            drawLoose(within, toClip, 0.00006);
            graphics.setDepthStencilStateProperty(gfx::DepthStencilState::None);
            drawLoose(endless, toHorizon, 0);
            drawLoose(over, toClip, 0);
            if (!picture.overlay->cubes.empty())
            {
                auto cubes = picture.overlay->cubes;
                std::ranges::stable_sort(cubes, std::greater{}, [&](const Overlay::Cube& c) { return projection.depth(c.at); });
                Loose solid{eye, {}, {}};
                for (const Overlay::Cube& cube : cubes)
                {
                    const double half = cube.size * projection.pixelSize(cube.at) * scale / 2;
                    const Vec3 toEye = camera.perspective ? eye - cube.at : -forward;
                    for (std::size_t i = 0; i < 3; ++i)
                    {
                        const Vec3 out = cube.axes[i] * (dot(cube.axes[i], toEye) < 0 ? -half : half), u = cube.axes[(i + 1) % 3] * half, v = cube.axes[(i + 2) % 3] * half;
                        const double shade = i == 2 ? 1 : i == 1 ? 0.8 : 0.62;
                        const auto dim = [&](std::uint8_t c) { return static_cast<std::uint8_t>(c * shade); };
                        const Color color{dim(cube.color.r), dim(cube.color.g), dim(cube.color.b), cube.color.a};
                        const Vec3 c = cube.at + out;
                        solid.triangle(c - u - v, c + u - v, c + u + v, color);
                        solid.triangle(c - u - v, c + u + v, c - u + v, color);
                    }
                }
                drawLoose(solid, toClip, 0);
            }
        }
        std::erase_if(d.solids, [&](const auto& item) { return !used.contains(item.first); });
        std::erase_if(d.textures, [](const auto& item) { return !item.second.used; });
    }

    Image SceneRenderer::snapshot(gfx::GraphicsDevice& graphics, int width, int height, const Picture& picture)
    {
        const auto bound = graphics.GetRenderTargets();
        const auto viewport = graphics.getViewportProperty();
        // More than this no target of CNA may have.
        constexpr int LARGEST = 4096;
        Image image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)};
        const auto back = [&] {
            if (bound.empty())
                graphics.SetRenderTarget(nullptr);
            else
                graphics.SetRenderTargets(bound);
            graphics.setViewportProperty(viewport);
        };
        for (int top = 0; top < height; top += LARGEST)
            for (int left = 0; left < width; left += LARGEST)
            {
                const int w = std::min(LARGEST, width - left), h = std::min(LARGEST, height - top);
                gfx::RenderTarget2D target(graphics, w, h, false, gfx::SurfaceFormat::Color, gfx::DepthFormat::Depth24Stencil8, 0, gfx::RenderTargetUsage::DiscardContents);
                graphics.SetRenderTarget(&target);
                graphics.setViewportProperty(gfx::Viewport(0, 0, w, h));
                Picture piece = picture;
                piece.part = Picture::Part{left, top, w, h};
                try
                {
                    draw(graphics, width, height, piece);
                }
                catch (...)
                {
                    back();
                    throw;
                }
                back();
                if (w == width && h == height)
                {
                    target.GetData(image.rgba.data(), static_cast<int>(image.rgba.size()));
                    break;
                }
                std::vector<std::uint8_t> pixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
                target.GetData(pixels.data(), static_cast<int>(pixels.size()));
                const std::size_t row = static_cast<std::size_t>(w) * 4;
                for (int y = 0; y < h; ++y)
                    std::copy_n(&pixels[static_cast<std::size_t>(y) * row], row, &image.rgba[(static_cast<std::size_t>(top + y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(left)) * 4]);
            }
        return image;
    }
}
