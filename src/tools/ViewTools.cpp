// SPDX-License-Identifier: MIT
#include "tools/ViewTools.hpp"

namespace sketch
{
    // ---- Orbit -------------------------------------------------------------------------------------

    void OrbitTool::down(Vec2 pixel, Modifiers)
    {
        editor_.rememberView();
        at_ = pixel;
        grabbed_ = editor_.pointAt(pixel);
        isDown_ = true;
    }
    void OrbitTool::move(Vec2 pixel, Modifiers modifiers)
    {
        if (!isDown_)
            return;
        const Vec2 from = std::exchange(at_, pixel);
        if (modifiers.shift)
            editor_.pan(from, pixel, grabbed_);
        else
            editor_.orbit(from, pixel, modifiers.ctrl);
    }
    void OrbitTool::multiClick(Vec2 pixel, int, Modifiers)
    {
        isDown_ = false;
        editor_.centerOn(pixel);
    }

    // ---- Pan ---------------------------------------------------------------------------------------

    void PanTool::down(Vec2 pixel, Modifiers)
    {
        editor_.rememberView();
        at_ = pixel;
        grabbed_ = editor_.pointAt(pixel);
        isDown_ = true;
    }
    void PanTool::move(Vec2 pixel, Modifiers)
    {
        if (isDown_)
            editor_.pan(std::exchange(at_, pixel), pixel, grabbed_);
    }
    void PanTool::multiClick(Vec2 pixel, int, Modifiers)
    {
        isDown_ = false;
        editor_.centerOn(pixel);
    }

    // ---- Zoom --------------------------------------------------------------------------------------

    void ZoomTool::down(Vec2 pixel, Modifiers)
    {
        editor_.rememberView();
        at_ = pixel;
        isDown_ = true;
    }
    void ZoomTool::move(Vec2 pixel, Modifiers modifiers)
    {
        if (!isDown_)
            return;
        const double up = std::exchange(at_, pixel).y - pixel.y;
        if (modifiers.shift && editor_.camera().perspective)
        {
            Camera camera = editor_.camera();
            camera.fieldOfView = std::clamp(camera.fieldOfView - up * 0.1, 1.0, 120.0);
            editor_.setCamera(camera);
        }
        else
            editor_.zoom(std::pow(0.995, up), editor_.size() * 0.5);
    }
    void ZoomTool::multiClick(Vec2 pixel, int, Modifiers)
    {
        isDown_ = false;
        editor_.centerOn(pixel);
    }
    bool ZoomTool::enter(const std::string& text)
    {
        // "45 deg" is an angle, "50mm" the focal length of a 35 mm camera.
        std::string number = text;
        double degrees = 0;
        if (const auto mm = number.find("mm"); mm != std::string::npos)
        {
            const auto value = parseNumber(number.substr(0, mm));
            if (!value || *value <= 0)
                return false;
            degrees = 2 * std::atan(24 / (2 * *value)) * 180 / std::numbers::pi;
        }
        else
        {
            if (const auto deg = number.find("deg"); deg != std::string::npos)
                number.resize(deg);
            const auto value = parseNumber(number);
            if (!value)
                return false;
            degrees = *value;
        }
        if (degrees < 1 || degrees > 120)
            return false;
        editor_.setFieldOfView(degrees);
        return true;
    }
    std::string ZoomTool::measure() const { return formatNumber(editor_.camera().fieldOfView, 1) + " deg"; }

    // ---- Zoom Window -------------------------------------------------------------------------------

    void ZoomWindowTool::down(Vec2 pixel, Modifiers)
    {
        from_ = to_ = pixel;
        isDown_ = true;
    }
    void ZoomWindowTool::move(Vec2 pixel, Modifiers) { to_ = pixel; }
    void ZoomWindowTool::up(Vec2 pixel, Modifiers)
    {
        if (!std::exchange(isDown_, false))
            return;
        editor_.zoomWindow(from_, pixel);
    }
    void ZoomWindowTool::draw(Overlay& overlay) const
    {
        if (isDown_)
            overlay.rectangle = {from_, to_};
    }

    // ---- Walk, Look Around, Position Camera --------------------------------------------------------

    namespace
    {
        constexpr double EYE_HEIGHT = 1680; ///< of a standing person, in millimetres

        Camera lookingFrom(const Camera& camera, Vec3 eye, Vec3 direction)
        {
            Camera next = camera;
            next.eye = eye;
            next.target = eye + normalized(direction) * std::max(1.0, distance(camera.eye, camera.target));
            next.up = Z_AXIS;
            next.perspective = true;
            if (std::abs(direction.z) > 1e-9)
            {
                next.twoPoint = false;
                next.shift = 0;
            }
            return next;
        }
        void turnHead(Editor& editor, double right, double up)
        {
            const Camera camera = editor.camera().withThreePoints();
            const Vec3 f = camera.forward();
            const double height = std::clamp(std::asin(std::clamp(f.z, -1.0, 1.0)) + up, -1.55, 1.55);
            const double heading = std::atan2(f.y, f.x) - right;
            editor.setCamera(lookingFrom(camera, camera.eye, {std::cos(height) * std::cos(heading), std::cos(height) * std::sin(heading), std::sin(height)}));
        }
    }

    void LookAroundTool::down(Vec2 pixel, Modifiers)
    {
        editor_.rememberView();
        at_ = pixel;
        isDown_ = true;
    }
    void LookAroundTool::move(Vec2 pixel, Modifiers)
    {
        if (!isDown_)
            return;
        const Vec2 d = pixel - std::exchange(at_, pixel);
        turnHead(editor_, d.x * 0.002, -d.y * 0.002);
    }
    bool LookAroundTool::enter(const std::string& text)
    {
        const auto height = parseLength(text, editor_.units());
        if (!height)
            return false;
        Camera camera = editor_.camera();
        const double by = *height - camera.eye.z;
        camera.eye.z += by;
        camera.target.z += by;
        editor_.setCamera(camera, true);
        return true;
    }
    std::string LookAroundTool::measure() const { return formatLength(editor_.camera().eye.z, editor_.units()); }

    void WalkTool::down(Vec2 pixel, Modifiers modifiers)
    {
        editor_.rememberView();
        from_ = at_ = pixel;
        modifiers_ = modifiers;
        isDown_ = true;
        if (!editor_.camera().perspective)
            editor_.setPerspective(true);
    }
    void WalkTool::move(Vec2 pixel, Modifiers modifiers)
    {
        at_ = pixel;
        modifiers_ = modifiers;
    }
    void WalkTool::step(double seconds)
    {
        if (!isDown_)
            return;
        const Camera& camera = editor_.camera();
        const Vec2 d = at_ - from_;
        const auto pace = [](double pixels) { return std::abs(pixels) < 5 ? 0.0 : (pixels - std::copysign(5.0, pixels)) / 100; };
        const double fast = modifiers_.ctrl ? 4 : 1, speed = 2500 * fast * seconds;
        if (modifiers_.shift)
        {
            // Up, down and sideways.
            const Vec3 by = Z_AXIS * (-pace(d.y) * speed) + camera.right() * (pace(d.x) * speed);
            Camera next = camera;
            next.eye += by;
            next.target += by;
            editor_.setCamera(next);
            return;
        }
        Vec3 ahead = normalized({camera.forward().x, camera.forward().y, 0});
        if (ahead == Vec3{})
            ahead = normalized({camera.up.x, camera.up.y, 0});
        if (const double turn = pace(d.x) * 0.8 * seconds; turn != 0)
        {
            turnHead(editor_, turn, 0);
            ahead = normalized({editor_.camera().forward().x, editor_.camera().forward().y, 0});
        }
        const double forward = -pace(d.y) * speed;
        if (forward == 0 || ahead == Vec3{})
            return;
        Vec3 by = ahead * forward;
        const View view = editor_.view();
        const Vec3 eye = editor_.camera().eye;
        if (!modifiers_.alt)
        {
            // Walls stop, unless Alt says not to look for them.
            const Vec3 direction = normalized(by);
            const auto wall = view.faceAlong({eye, direction});
            const auto low = view.faceAlong({eye - Z_AXIS * (height_ * 0.6), direction});
            if ((wall && wall->distance < length(by) + 300) || (low && low->distance < length(by) + 300))
                return;
        }
        Vec3 to = eye + by;
        // Stairs and slopes: the eye stays at its height above what one stands on.
        const auto floorAt = [&](Vec3 p) -> std::optional<double> {
            const auto face = view.faceAlong({p - Z_AXIS * (height_ * 0.3), -Z_AXIS});
            return face ? std::optional(face->point.z) : std::nullopt;
        };
        if (const auto floor = floorAt(to))
            to.z = *floor + height_;
        else if (const auto before = floorAt(eye); before && to.z > height_)
            to.z = std::max(height_, *before + height_);
        editor_.setCamera(lookingFrom(editor_.camera(), to, editor_.camera().forward()));
    }
    bool WalkTool::enter(const std::string& text)
    {
        const auto height = parseLength(text, editor_.units());
        if (!height || *height <= 0)
            return false;
        const double by = *height - height_;
        height_ = *height;
        Camera camera = editor_.camera();
        camera.eye.z += by;
        camera.target.z += by;
        editor_.setCamera(camera, true);
        return true;
    }
    std::string WalkTool::measure() const { return formatLength(height_, editor_.units()); }
    void WalkTool::draw(Overlay& overlay) const
    {
        if (isDown_)
            overlay.rectangle = {from_ - Vec2{4, 4}, from_ + Vec2{4, 4}};
    }

    void PositionCameraTool::clicked()
    {
        if (!from_)
        {
            from_ = snap_.point;
            return;
        }
        const Vec3 from = *from_, to = snap_.point;
        const bool aims = isAiming();
        from_.reset();
        // A click stands there and looks as before, level; a drag puts the eye at that very point and says where it looks.
        const Vec3 eye = aims ? from : from + Z_AXIS * height_;
        const Vec3 forward = editor_.camera().forward();
        const Vec3 direction = aims ? to - from : Vec3{forward.x, forward.y, 0};
        editor_.setCamera(lookingFrom(editor_.camera(), eye, length(direction) > 1e-9 ? direction : Y_AXIS), true);
        editor_.use(ToolKind::LookAround);
    }
    bool PositionCameraTool::isAiming() const
    {
        const auto at = from_ ? editor_.projection().toPixel(*from_) : std::nullopt;
        return at && length(pixel_ - *at) > DRAG && !same(*from_, snap_.point);
    }
    std::string PositionCameraTool::measure() const { return formatLength(isAiming() ? 0 : height_, editor_.units()); }
    void PositionCameraTool::up(Vec2 pixel, Modifiers modifiers)
    {
        if (!isDown_ || !from_)
            return;
        isDown_ = false;
        move(pixel, modifiers);
        clicked(); // ends the tool: nothing after this
    }
    bool PositionCameraTool::enter(const std::string& text)
    {
        const auto height = parseLength(text, editor_.units());
        if (!height)
            return false;
        height_ = *height;
        return true;
    }
    void PositionCameraTool::draw(Overlay& overlay) const
    {
        PointTool::draw(overlay);
        if (isAiming())
            overlay.lines.push_back({*from_, snap_.point, colors::BLACK, 1, true});
    }
    double PositionCameraTool::standing() { return EYE_HEIGHT; }
}
