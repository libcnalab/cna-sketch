// SPDX-License-Identifier: MIT
#include "tools/Instructions.hpp"

#include <map>

namespace sketch
{
    namespace
    {
        using Pairs = std::vector<std::pair<std::string, std::string>>;
        const std::pair<std::string, std::string> AXES{"Arrow keys", "Right, Left, Up: only along the red, green or blue axis. Down: free again."};
        const std::pair<std::string, std::string> PLANES{"Arrow keys", "Right, Left, Up: it faces along the red, green or blue axis."};
        const std::pair<std::string, std::string> HOLD{"Shift", "Keeps the direction that the mouse has just found."};
        const std::pair<std::string, std::string> LENGTH{"2500 or 2.5m", "a length; without a unit, in that of the model"};

        std::map<ToolKind, Instructions> all()
        {
            const auto solid = [](const std::string& what, const std::string& first, const std::string& second) { return Instructions{what + " Both have to be solid groups or components; Entity Info tells whether one is.", {first, second}, {{"Esc", "Begins again."}}, {}}; };
            return {
                {ToolKind::Select, {"Chooses what the next command is about.", {"Click an edge, a face or a group.", "Double-click a face to take its edges with it, or an edge to take its faces.", "Click three times to take everything connected.", "Drag to the right for all that is wholly inside, to the left for all that is touched.", "Double-click a group to work in it, and click beside it to leave it."},
                                    {{"Ctrl", "Adds."}, {"Shift", "Adds or takes away."}, {"Ctrl+Shift", "Takes away."}, {"Esc", "Leaves the open group, or selects nothing."}}, {}}},
                {ToolKind::Eraser, {"Takes edges away, and with them the faces they bound.", {"Drag over the edges.", "What is marked goes when you let go."}, {{"Shift", "Hides them instead."}, {"Ctrl", "Softens them: the faces look like one curved surface."}, {"Ctrl+Shift", "Makes soft edges hard again."}, {"Esc", "While dragging: leaves everything as it was."}}, {}}},
                {ToolKind::Line, {"Draws edges. Where they close in one plane, there is a face.", {"Click where the line begins.", "Click where it ends. The next one begins there.", "Go back to the beginning to close the outline."}, {AXES, HOLD, {"Esc", "Ends the line."}}, {LENGTH, {"[0, 0, 500]", "a place in the model"}, {"<100, 0, 0>", "a place seen from the beginning"}}}},
                {ToolKind::Rectangle, {"Draws a rectangle with a face.", {"Click a corner.", "Click the opposite one. A dashed diagonal says that it is a square or a golden section."}, {PLANES}, {{"3000, 2000", "width and height, also right after it is drawn"}}}},
                {ToolKind::PushPull, {"Gives a face depth: makes a body of it, longer or shorter, or a hole through it.", {"Click a face. A face that is selected alone is taken wherever you click.", "Move, and click where it is to stop.", "Double-click another face for the same distance once more."}, {{"Ctrl", "Leaves the first face where it is and begins a new part."}, {"Esc", "Lets the face go back."}}, {{"250", "how far, also right after it is done"}}}},
                {ToolKind::Orbit, {"Goes around the model.", {"Drag. What is under the mouse stays in the middle of the movement.", "With any other tool the middle button does the same.", "Double-click brings what is there to the middle of the view."}, {{"Shift", "Moves the view instead."}, {"Ctrl", "Lets the horizon lean, too."}}, {}}},
                {ToolKind::Pan, {"Moves the view up, down and sideways.", {"Drag.", "With any other tool: Shift and the middle button."}, {}, {}}},
                {ToolKind::Zoom, {"Comes nearer or goes away.", {"Drag up or down.", "The wheel does the same with every tool, towards the mouse."}, {{"Shift", "Changes the field of view, as another lens would."}}, {{"45 deg", "the field of view"}, {"35mm", "the lens of a camera for small film"}}}},
                {ToolKind::ZoomWindow, {"Shows a part as large as possible.", {"Drag a window around it."}, {}, {}}},
                {ToolKind::Circle, {"Draws a circle with a face. It consists of straight pieces and is known as a circle.", {"Click the center.", "Click a place on the edge."}, {PLANES, {"Shift", "Before the first click: keeps the plane."}}, {{"500", "the radius, also right after it is drawn"}, {"48s", "the number of sides"}}}},
                {ToolKind::Polygon, {"Draws a regular polygon with a face.", {"Click the center.", "Click a corner."}, {PLANES, {"Shift", "Before the first click: keeps the plane."}}, {{"500", "the distance to the corners"}, {"8s", "the number of sides"}}}},
                {ToolKind::Arc, {"Draws a part of a circle.", {"Click where it begins.", "Click where it ends.", "Move away from the middle and click."}, {AXES}, {{"2000", "after the first click: from end to end; after the second: how far it bulges"}, {"800r", "the radius"}, {"12s", "the number of pieces"}}}},
                {ToolKind::Freehand, {"Draws as a pencil does.", {"Drag.", "Come back to where you began to get a face."}, {}, {}}},
                {ToolKind::Move, {"Moves or copies, and stretches what hangs on it.", {"Select something, or point at it.", "Click the point to take it by, best a corner.", "Click where that point goes.", "A corner by itself is moved when nothing is selected; at a quarter of a circle that changes the radius, at the end or the middle of an arc its shape.", "A group shows crosses on its sides: they turn it."}, {{"Ctrl", "Moves a copy."}, {"Alt", "Lets the faces around it fold. Without it they stay flat as long as there is a way."}, AXES, HOLD}, {LENGTH, {"5x", "after a copy: five of them in a row"}, {"/5", "after a copy: five of them up to there"}}}},
                {ToolKind::Rotate, {"Turns or copies around a point.", {"Select something, or point at it.", "Click the center. The protractor lies on the face under the mouse; drag from the center instead to give the axis.", "Click where the angle begins, then where it ends."}, {{"Ctrl", "Turns a copy."}, PLANES, {"Shift", "Keeps the protractor as it is."}}, {{"30", "the angle"}, {"3:12", "a slope"}, {"6x", "after a copy: six of them"}}}},
                {ToolKind::Scale, {"Makes larger, smaller or longer.", {"Select something.", "Click one of the grips: at a corner everything grows, in the middle of a side only one direction.", "Move and click."}, {{"Ctrl", "The middle stays, not the opposite side."}, {"Shift", "Keeps the proportions, or lets them go."}}, {{"1.5", "a factor"}, {"3m", "the size it is to have"}, {"-1", "mirrors it"}}}},
                {ToolKind::Offset, {"Draws the outline of a face once more, inside or outside.", {"Click a face, or select edges that follow one another first.", "Move and click.", "Double-click another face for the same distance."}, {}, {{"100", "the distance, also right after it is done"}}}},
                {ToolKind::FollowMe, {"Carries a face along a path: for mouldings, pipes and what a lathe makes.", {"Draw the face across the path. For a path that is ready, select its edges or a face first.", "Click the face.", "Without a path: move along the edges, and click where to end."}, {{"Alt", "All around the face under the mouse."}}, {}}},
                {ToolKind::TapeMeasure, {"Measures, draws guides and changes the size of the model.", {"Click where to measure from.", "Click where to. From an edge you get a guide beside it, from a point a guide point.", "From one point of the model to another it only measures."}, {{"Ctrl", "With or without guides."}, AXES}, {{"600", "how far away the guide is"}, {"2000", "right after measuring: the model is resized so that this distance is so long"}}}},
                {ToolKind::Protractor, {"Measures angles and draws guides at an angle.", {"Click the corner of the angle, or drag from it along the axis.", "Click its first side, then the second one."}, {{"Ctrl", "With or without guides."}, PLANES, {"Shift", "Keeps the protractor as it is."}}, {{"34.5", "the angle"}, {"1:6", "a slope"}}}},
                {ToolKind::PaintBucket, {"Paints faces, edges and groups with the material of the Materials window.", {"Choose a material.", "Click what to paint.", "What is selected is painted all at once when you click a part of it."}, {{"Alt", "Takes the material from what you click."}, {"Ctrl", "Everything connected that has the same material."}, {"Shift", "Everything that has the same material."}, {"Ctrl+Shift", "All parts of this body that have the same material."}}, {}}},
                {ToolKind::Dimension, {"Shows a length that goes on being right when the model changes.", {"Click an edge, or two points.", "Move away and click.", "Of a circle or an arc it shows the diameter or the radius."}, {}, {}}},
                {ToolKind::Text, {"Writes a note, with or without a line to what it is about.", {"Click what it is about, then where the text goes.", "Click beside the model for a text that stays at its place on the screen.", "Write. Enter begins a new line, in an empty line it ends the text; so does a click beside it. Double-click a text to change it."}, {{"Esc", "Leaves the text as it was."}}, {}}},
                {ToolKind::SectionPlane, {"Cuts the model open to show what is inside. Nothing is changed by it.", {"Click where to cut. The plane lies on the face under the mouse.", "Move it with the Move tool; its menu turns it round or lines the view up with it."}, {PLANES, {"Shift", "Keeps the direction."}}, {}}},
                {ToolKind::Walk, {"Walks through the model, up and down stairs. Walls stop you.", {"Hold the button and move the mouse to where you want to go: farther is faster."}, {{"Ctrl", "Runs."}, {"Shift", "Goes up, down and sideways."}, {"Alt", "Goes through walls."}}, {{"1650", "the height of the eyes"}}}},
                {ToolKind::LookAround, {"Turns the head and stays where you are.", {"Drag."}, {}, {{"1650", "the height of the eyes"}}}},
                {ToolKind::PositionCamera, {"Puts you at a place in the model.", {"Click where to stand.", "Or drag from the very place of the eye to what it is to look at.", "Then look around."}, {}, {{"1650", "the height of the eyes"}}}},
                {ToolKind::Axes, {"Puts the axes elsewhere, for drawing along a wall that stands askew.", {"Click where they begin.", "Click where the red one goes.", "Click to which side the green one goes."}, {{"Esc", "Leaves them where they are."}}, {{"[1000, 0, 0]", "a place"}}}},
                {ToolKind::OuterShell, solid("Joins two bodies and takes away what is hidden inside.", "Click the first one.", "Click the second one. Go on clicking for more.")},
                {ToolKind::Intersect, solid("Leaves only what two bodies have in common.", "Click the first one.", "Click the second one.")},
                {ToolKind::Union, solid("Joins two bodies to one; hollows inside stay.", "Click the first one.", "Click the second one.")},
                {ToolKind::Subtract, solid("Takes one body away from another.", "Click the one that is taken away. It is gone afterwards.", "Click the one from which it is taken.")},
                {ToolKind::Trim, solid("Takes one body away from another and keeps both.", "Click the one that cuts.", "Click the one that is cut.")},
                {ToolKind::Split, solid("Divides two bodies where they meet.", "Click the first one.", "Click the second one. There are three groups then.")},
                {ToolKind::FromScratch, {"Makes flat ground out of squares, to be shaped afterwards.", {"Type the size of the squares.", "Click the first corner, the end of one side and the end of the other."}, {}, {{"500", "the size of the squares, then the length of a side"}}}},
                {ToolKind::Smoove, {"Raises or lowers ground softly.", {"Open the group of the ground first: double-click it with Select.", "Type the radius, then click the middle of the hill.", "Move up or down and click.", "Edges or faces that are selected are the top of it."}, {}, {{"3000", "the radius; while moving: the height"}}}},
                {ToolKind::Stamp, {"Presses the outline of something into the ground, as for a house.", {"Click what stands above the ground.", "Click the ground, move up or down and click."}, {{"Esc", "Takes something else."}}, {{"1000", "how far around it the ground may change"}}}},
                {ToolKind::Drape, {"Draws lines down onto the ground, as for a road.", {"Put the lines above the ground, and select or click them.", "Click the ground."}, {{"Esc", "Takes something else."}}, {}}},
                {ToolKind::AddDetail, {"Makes ground finer where it needs more shape.", {"Click a face to put a point onto it, or select faces first to divide all of them.", "Move up or down and click."}, {}, {{"200", "how far up"}}}},
                {ToolKind::FlipEdge, {"Lets a fold between two triangles of the ground go the other way.", {"Click the edge."}, {}, {}}},
                {ToolKind::Divide, {"Divides an edge, an arc or a circle into parts.", {"Click where the first part ends."}, {}, {{"5", "the number of parts"}}}},
            };
        }
    }

    const Instructions& instructionsFor(ToolKind kind)
    {
        static const std::map<ToolKind, Instructions> known = all();
        return known.at(kind);
    }
}
