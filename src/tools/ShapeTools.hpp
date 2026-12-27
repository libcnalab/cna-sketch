// SPDX-License-Identifier: MIT
#pragma once

#include "core/Offset.hpp"
#include "tools/Editor.hpp"

namespace sketch
{
    /// Lines beside the border of a face, or beside selected edges.
    class OffsetTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        void multiClick(Vec2 pixel, int clicks, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return path_.has_value(); }
        [[nodiscard]] std::string status() const override { return isBusy() ? "Click where the lines should be, or type a distance." : "Click a face to offset its border, or select edges first. Double-click repeats the last distance."; }
        [[nodiscard]] std::string measureLabel() const override { return "Distance"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Offset; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;

    private:
        /// In the coordinates of the open group.
        struct Path
        {
            Plane plane;
            std::vector<Vec3> points;
            std::vector<Id> curves;    ///< for every piece
            std::vector<double> radii; ///< of these
            bool closed = true;
        };
        [[nodiscard]] std::optional<Path> pathOfSelection() const;
        [[nodiscard]] std::optional<Path> pathAt(const Snap& snap) const;
        [[nodiscard]] std::vector<OffsetPath> result() const;
        [[nodiscard]] Vec3 nearestOn(const Path& path, Vec3 at) const;
        /// @return false if nothing is left at that distance
        bool make();
        [[nodiscard]] double scale() const;
        std::optional<Path> path_, lastPath_;
        Id hovered_ = NONE;
        std::optional<Vec3> start_; ///< on the lines, from where the distance counts
        double by_ = 0, last_ = 0; ///< in the model
        Vec2 begun_;           ///< where the first click was
        bool doubled_ = false; ///< the second click was at the same place
        double repeated_ = 0;  ///< the last distance before it
        std::uint64_t made_ = 0;
    };

    /// Carries a face along edges.
    class FollowMeTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        void up(Vec2 pixel, Modifiers modifiers) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return profile_ != NONE; }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Length"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Follow; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override { request.edges = profile_ != NONE; }

    private:
        struct Way
        {
            std::vector<Vec3> points; ///< in the open group
            std::vector<char> soft;
            bool closed = false;
        };
        /// Edges that follow one another, in whatever order they are given.
        [[nodiscard]] static std::optional<Way> chain(const Mesh& mesh, const std::set<Id>& edges);
        /// Edges one after the other, as the mouse went along them.
        struct Route
        {
            Id start = NONE; ///< a vertex
            std::vector<Id> edges;
        };
        /// The route to an edge: the one until now shortened or continued, or a new one from the profile, whichever leaves out less.
        [[nodiscard]] std::optional<Route> routeTo(Id edge) const;
        /// As far as a place on its last edge.
        [[nodiscard]] static std::optional<Way> wayAlong(const Mesh& mesh, const Route& route, Vec3 upTo);
        void make(const Way& way);
        Id profile_ = NONE, hovered_ = NONE;
        std::optional<Way> way_;
        Route route_;
    };

    /// Measures, and leaves guides behind.
    class TapeMeasureTool final : public PointTool
    {
    public:
        using PointTool::PointTool;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return from_.has_value(); }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Length"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Tape; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return from_; }

    private:
        void makeGuide(double length);
        void resizeTo(double length);
        std::optional<Vec3> from_, along_; ///< along: of the edge that a guide will be parallel to
        Vec3 by_;
        Vec3 lastFrom_, lastBy_;
        std::optional<Vec3> lastAlong_;
        bool guides_ = true, lastWasMeasure_ = false;
        std::uint64_t made_ = 0;
    };
}
