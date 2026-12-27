// SPDX-License-Identifier: MIT
#pragma once

#include "tools/Editor.hpp"

namespace sketch
{
    /// What Move, Rotate and Scale have in common: they take the selection, or what is clicked, show the result while the
    /// mouse moves, and can do the last thing again with typed values.
    class TransformTool : public PointTool
    {
    public:
        using PointTool::PointTool;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return isRunning_; }

    protected:
        /// Begins with the selection; if there is none, with what is under the mouse. False, with a word to the user, if
        /// there is nothing to take.
        bool take(const std::string& name);
        /// Whether something would be taken, for showing it before the click.
        [[nodiscard]] bool hasSomething();
        void beforeSnap() override;
        /// The transformation in the coordinates of the model; @p times for a row of copies.
        [[nodiscard]] virtual Transform transformation(double times) const = 0;
        /// Shows the state of things.
        void apply();
        void finish();
        /// Takes the last operation back and begins it anew, for typed values. False if something else has happened.
        bool again();
        /// "3x", "*3", "x3" for a row of copies, "3/" or "/3" for copies between; for the last operation.
        bool enterRow(const std::string& text);
        void toggleCopy();
        /// Where the face looks to on which all of what is meant sticks: it stays there.
        [[nodiscard]] std::optional<Vec3> stickingTo(const Selection& what);

        /// The vertex under the mouse that Move would take by itself.
        [[nodiscard]] std::optional<Id> cornerUnderMouse();
        /// What a click takes when nothing is selected: at a corner all edges that meet there if @p corners, otherwise what is under
        /// the mouse.
        [[nodiscard]] Selection underMouse(bool corners);

        std::string name_;
        std::optional<Id> corner_; ///< a vertex that is moved by itself; nothing is taken then
        bool isRunning_ = false, copies_ = false, mayCopy_ = true;
        Selection taken_;
        bool wasSelected_ = false;
        int row_ = 1;         ///< copies
        bool between_ = false; ///< the last copy is at the place, the others are before it

    private:
        std::uint64_t made_ = 0;
        Selection result_;
    };

    class MoveTool final : public TransformTool
    {
    public:
        using TransformTool::TransformTool;
        void cancel() override;
        void draw(Overlay& overlay) const override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return turning_ || hovered_ || (!isRunning_ && lastTurn_) ? "Angle" : "Length"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return turning_ || hovered_ ? Cursor::Rotate : Cursor::Move; }

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return isRunning_ ? std::optional(from_) : std::nullopt; }
        [[nodiscard]] Transform transformation(double times) const override { return turning_ ? Transform::rotation(turning_->center, turning_->normal, angle_ * times) : Transform::translation(by_ * times); }

    private:
        [[nodiscard]] Vec3 along(Vec3 by) const { return on_ ? by - *on_ * dot(by, *on_) : by; }
        Vec3 from_, by_;
        std::optional<Vec3> on_; ///< normal of the face on which it slides
        /// The faces around stay flat, unless Alt says otherwise or an arrow key gives the direction. Where no movement leaves them flat
        /// they fold at once, as they do when a corner is moved by itself.
        [[nodiscard]] bool keepsFlat() const { return !folds_ && !copies_ && lockedAxis_ < 0 && !flat_.empty(); }
        [[nodiscard]] Vec3 keptFlat(Vec3 by) const;
        std::vector<Vec3> flat_; ///< where it must not go for that, at right angles to each other
        bool folds_ = false;

        /// A group or component can be turned, too: around the middle of the side of its box that is under the mouse.
        struct Turn
        {
            Vec3 center, normal, arm;
        };
        /// The four crosses on that side, each with the turn that begins there.
        [[nodiscard]] std::vector<std::pair<Vec3, Turn>> grips(std::optional<Entity> hit);
        bool enterAngle(const std::string& text);
        std::vector<std::pair<Vec3, Turn>> grips_;
        std::optional<Turn> hovered_, turning_, lastTurn_;
        Selection under_; ///< the mouse: what a click would take when nothing is selected
        Id over_ = NONE; ///< the instance to which the crosses belong
        double angle_ = 0;
        /// A text or a dimension by itself goes in a plane: beside its place as it is seen, or on that of the dimension.
        [[nodiscard]] std::optional<Plane> planeOf(const Entity& mark) const;
        std::optional<Plane> sheet_;
        /// A text that has its place on the screen goes by pixels.
        std::optional<Id> pinned_;
        Vec2 pressed_;
    };

    /// A protractor: a centre, a direction to begin with, and an angle. It turns things or makes a guide line.
    class RotateTool final : public TransformTool
    {
    public:
        RotateTool(Editor& editor, bool guides) : TransformTool(editor), guides_(guides) {}
        void up(Vec2 pixel, Modifiers modifiers) override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        void cancel() override;
        [[nodiscard]] bool isBusy() const override { return center_.has_value(); }
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return "Angle"; }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return guides_ ? Cursor::Protractor : Cursor::Rotate; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;
        [[nodiscard]] std::optional<Vec3> basePoint() const override { return center_; }
        [[nodiscard]] Transform transformation(double times) const override { return Transform::rotation(center_.value_or(Vec3{}), normal_, angle_ * times); }

    private:
        void makeGuide();
        std::optional<Vec3> center_, arm_; ///< the arm is a direction
        Vec3 normal_ = Z_AXIS;
        std::optional<Vec3> lockedNormal_;
        int lockedBy_ = -1;
        double angle_ = 0;
        bool guides_;
        bool aiming_ = false; ///< the button is still down after the click on the center: dragging gives the axis
        std::uint64_t guideMade_ = 0;
        std::optional<Vec3> lastCenter_, lastArm_;
        Vec3 lastNormal_ = Z_AXIS;
        double lastAngle_ = 0;
        Selection under_; ///< the mouse: what a click would take when nothing is selected
    };

    class ScaleTool final : public TransformTool
    {
    public:
        explicit ScaleTool(Editor& editor) : TransformTool(editor)
        {
            mayCopy_ = false;
            measureBox(); // the grips are there before the mouse moves
        }
        void move(Vec2 pixel, Modifiers modifiers) override;
        void refresh() override;
        bool key(Key key, bool pressed, Modifiers modifiers) override;
        bool enter(const std::string& text) override;
        void cancel() override;
        [[nodiscard]] std::string status() const override;
        [[nodiscard]] std::string measureLabel() const override { return axesInWords("Scale"); }
        [[nodiscard]] std::string measure() const override;
        [[nodiscard]] Cursor cursor() const override { return Cursor::Scale; }
        void draw(Overlay& overlay) const override;

    protected:
        void clicked() override;
        void moved() override;
        void prepare(Inference::Request& request) const override;
        [[nodiscard]] Transform transformation(double times) const override;

    private:
        /// A handle of the box: -1, 0 or 1 along each of its axes.
        struct Grip
        {
            int x = 0, y = 0, z = 0;
            friend bool operator==(const Grip&, const Grip&) = default;
        };
        void measureBox();
        [[nodiscard]] std::vector<Grip> grips() const;
        [[nodiscard]] Vec3 placeOf(Grip grip) const;
        /// A grip behind the model is not there for the user, unless one can look through the faces.
        [[nodiscard]] bool isInSight(Grip grip) const;
        [[nodiscard]] Vec3 anchor() const;
        /// Whether all axes of the grip get the same factor.
        [[nodiscard]] bool isUniform() const;
        /// The grip that is held or was last, or before that the one under the mouse.
        [[nodiscard]] const std::optional<Grip>& current() const { return isRunning_ || !hovered_ ? held_ : hovered_; }
        /// "Red, Green Scale" for the axes that the grip changes; only the last word for all of them alike.
        [[nodiscard]] std::string axesInWords(const char* what) const;
        [[nodiscard]] Vec3 filled(const std::vector<double>& factors) const;
        bool enterFactors(const std::vector<std::string>& parts);
        [[nodiscard]] static int axesOf(Grip grip) { return (grip.x != 0 ? 1 : 0) + (grip.y != 0 ? 1 : 0) + (grip.z != 0 ? 1 : 0); }
        Box box_;       ///< in the coordinates of frame_
        Transform frame_; ///< of the box in the model, without scale
        std::pair<Box, Transform> before_; ///< both when the grip was taken, for a factor that is typed afterwards
        std::optional<Grip> hovered_, held_;
        Vec3 factors_{1, 1, 1};
        std::uint64_t boxOf_ = 0, boxSelection_ = 0;
    };
}
