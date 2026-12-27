// SPDX-License-Identifier: MIT
#include "tools/PushPullTool.hpp"

#include "core/Edit.hpp"

namespace sketch
{
    void PushPullTool::prepare(Inference::Request& request) const
    {
        if (isBusy())
            request.lock = Lock{Lock::Kind::Line, from_, direction_, colors::BLACK, ""};
        else
            request.edges = false; // only faces matter
    }

    void PushPullTool::beforeSnap()
    {
        if (isBusy())
            editor_.document.restart();
    }

    void PushPullTool::moved()
    {
        if (!isBusy())
        {
            hovered_ = selected();
            if (hovered_ == NONE)
                hovered_ = snap_.kind == Snap::Kind::Face ? snap_.face : NONE;
            return;
        }
        limited_ = false;
        // Where the mouse has not left the place of the click, a corner nearby means nothing yet.
        by_ = length(pixel_ - pressed_) < 3 && !hasMoved_ ? 0 : rounded(dot(snap_.point - from_, direction_));
        hasMoved_ = hasMoved_ || length(pixel_ - pressed_) >= 3;
        // Pushing cannot go farther than the other side; near it, the other side is meant.
        const double near = 4 * editor_.projection().pixelSize(snap_.point);
        if (limit_ && !keepStart_ && by_ < -*limit_ + (*limit_ > 2 * near ? near : 0))
        {
            by_ = -*limit_;
            limited_ = true;
        }
        preview();
    }

    Id PushPullTool::selected() const
    {
        if (!editor_.habits.pushSelected)
            return NONE;
        const auto faces = editor_.document.selected(Entity::Kind::Face), edges = editor_.document.selected(Entity::Kind::Edge);
        return faces.size() == 1 && faces.size() + edges.size() == editor_.document.selection().size() ? *faces.begin() : NONE;
    }

    void PushPullTool::preview()
    {
        if (std::abs(by_ / scale_) > TOLERANCE)
            moved_ = pushPull(editor_.document, face_, by_ / scale_, keepStart_);
    }

    bool PushPullTool::take(Id face, Vec3 at)
    {
        const Mesh& mesh = editor_.document.activeContent().mesh;
        for (const Id e : mesh.faceEdges(face))
            if (mesh.edges[e].smooth)
            {
                editor_.tell("A piece of a curved surface cannot be pushed or pulled.");
                return false;
            }
        const Vec3 way = editor_.document.activeTransform().vector(mesh.faces[face].plane.normal);
        scale_ = length(way);
        direction_ = normalized(way);
        from_ = at;
        by_ = 0;
        limited_ = hasMoved_ = false;
        const auto limit = mesh.pushLimit(face);
        limit_ = limit ? std::optional(*limit * scale_) : std::nullopt;
        editor_.document.begin("Push/Pull");
        wasSelected_ = editor_.document.selection().contains({Entity::Kind::Face, face});
        editor_.document.clearSelection();
        face_ = face;
        return true;
    }

    void PushPullTool::clicked()
    {
        if (isBusy())
            finish();
        else if (const Id chosen = selected(); chosen != NONE)
            take(chosen, snap_.point);
        else if (snap_.kind == Snap::Kind::Face && snap_.face != NONE)
            take(snap_.face, snap_.point);
        else if (snap_.kind == Snap::Kind::Face)
            editor_.tell("This face is in a group. Double-click the group with the Select tool to work in it.");
    }

    void PushPullTool::finish()
    {
        if (std::abs(by_ / scale_) > TOLERANCE)
        {
            editor_.document.commit();
            last_ = by_;
            made_ = editor_.document.revision();
            madeOf_ = face_;
            if (wasSelected_ && editor_.document.activeContent().mesh.faces.has(moved_))
                editor_.document.select({{Entity::Kind::Face, moved_}});
        }
        else
            editor_.document.abort();
        face_ = hovered_ = NONE;
    }

    void PushPullTool::multiClick(Vec2, int clicks, Modifiers)
    {
        // The two clicks have moved the face by nothing. Once more by as much as the last time.
        if (clicks != 2 || last_ == 0)
            return;
        find();
        if (isBusy() || hovered_ == NONE || !take(hovered_, snap_.point))
            return;
        by_ = last_;
        if (limit_ && !keepStart_)
            by_ = std::max(by_, -*limit_);
        preview();
        finish();
    }

    bool PushPullTool::enter(const std::string& text)
    {
        const auto value = parseLength(text, editor_.units());
        if (!value || std::abs(*value) <= TOLERANCE)
            return false;
        if (!isBusy())
        {
            if (made_ == 0 || made_ != editor_.document.revision() || !editor_.document.canUndo())
                return false;
            editor_.document.undo();
            const double before = last_;
            if (!editor_.document.activeContent().mesh.faces.has(madeOf_) || !take(madeOf_, {}))
                return false;
            by_ = before;
        }
        else
            editor_.document.restart();
        // The number goes the way the face is being moved; without one, towards the viewer.
        const bool inwards = by_ != 0 ? by_ < 0 : limited_ || dot(direction_, editor_.camera().forward()) > 0;
        by_ = inwards ? -*value : *value;
        if (limit_ && !keepStart_ && by_ < -*limit_)
        {
            by_ = -*limit_;
            editor_.tell(*limit_ > 0 ? "Limited to " + formatLength(*limit_, editor_.units()) + ", where another face is." : "This face cannot be pushed in: a face next to it goes back below it.");
        }
        preview();
        finish();
        return true;
    }

    bool PushPullTool::key(Key key, bool pressed, Modifiers modifiers)
    {
        if (key == Key::Ctrl && pressed)
        {
            keepStart_ = !keepStart_;
            if (isBusy())
                find();
            return true;
        }
        if (key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down || key == Key::Shift)
            return false; // the direction is given
        return PointTool::key(key, pressed, modifiers);
    }

    void PushPullTool::cancel()
    {
        PointTool::cancel();
        if (isBusy())
            editor_.document.abort();
        face_ = hovered_ = NONE;
    }

    std::string PushPullTool::status() const
    {
        const std::string mode = keepStart_ ? " (new starting face)" : "";
        return isBusy() ? "Click where the face should stop or type a distance. Ctrl = keep the starting face" + mode + "."
                        : "Click a face to push or pull it. Double-click repeats the last distance. Ctrl = keep the starting face" + mode + ".";
    }
    std::string PushPullTool::measure() const { return isBusy() ? formatLength(std::abs(by_), editor_.units()) : last_ != 0 ? formatLength(std::abs(last_), editor_.units()) : ""; }

    void PushPullTool::draw(Overlay& overlay) const
    {
        if (isBusy())
        {
            overlay.hovered = {{Entity::Kind::Face, std::abs(by_ / scale_) > TOLERANCE ? moved_ : face_}};
            if (!snap_.tip.empty())
            {
                overlay.dots.push_back({from_ + direction_ * by_, snap_.color, Overlay::Dot::Shape::Circle, 9});
                overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, snap_.tip};
            }
            if (limited_)
                overlay.tip = Overlay::Label{{pixel_.x + 18, pixel_.y + 20}, "Offset limited to " + formatLength(std::abs(by_), editor_.units())};
            return;
        }
        if (hovered_ != NONE)
            overlay.hovered = {{Entity::Kind::Face, hovered_}};
    }
}
