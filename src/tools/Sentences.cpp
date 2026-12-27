// SPDX-License-Identifier: MIT
#include "tools/Sentences.hpp"

#include <map>

#include "tools/Instructions.hpp"

namespace sketch
{
    namespace
    {
        const std::map<std::string, std::string>& table()
        {
            static const std::map<std::string, std::string> all{
                // File
                {"New", "Begins an empty model."},
                {"Open...", "Opens a model from a file."},
                {"Open Recent", "Models that were open lately."},
                {"Save", "Writes the model to its file."},
                {"File/Save As...", "Writes the model to another file and goes on with that one."},
                {"Save A Copy As...", "Writes a copy to another file and goes on with this one."},
                {"Save As Template...", "Keeps the model as what new ones can begin with."},
                {"Revert", "Goes back to the model as it was saved last."},
                {"Import...", "Puts a model or a picture from a file into this model."},
                {"Export", "Writes the model or its picture for other programs."},
                {"Picture (PNG)...", "Writes what the view shows as a picture."},
                {"PDF...", "Writes what the view shows as a page."},
                {"Export/Animation...", "Writes the way from scene to scene as a film."},
                {"COLLADA...", "Writes the model with its components for SketchUp, Blender and other 3D programs."},
                {"Wavefront OBJ...", "Writes faces, materials and textures for other 3D programs."},
                {"glTF...", "Writes the model for the web and for other 3D programs."},
                {"Print...", "Prints what the view shows."},
                {"Exit", "Ends the program. Changes that are not saved are asked about."},
                // Edit
                {"Cut", "Takes what is selected out of the model, to be pasted elsewhere."},
                {"Copy", "Remembers what is selected, to be pasted elsewhere."},
                {"Paste", "Puts down what was cut or copied where you click."},
                {"Paste In Place", "Puts what was cut or copied where it was."},
                {"Delete", "Takes what is selected out of the model."},
                {"Delete Guides", "Takes all guides out of the model."},
                {"Select All", "Selects everything that can be seen in the open group."},
                {"Select None", "Selects nothing."},
                {"Hide", "Makes what is selected invisible."},
                {"Unhide", "Shows again what was hidden."},
                {"Unhide/Selected", "Shows what is selected again. View > Hidden Geometry makes it possible to select it."},
                {"Unhide/Last", "Shows again what was hidden last."},
                {"Unhide/All", "Shows everything again that was hidden."},
                {"Lock", "Protects the selected groups and components from changes."},
                {"Unlock", "Allows changes again."},
                {"Unlock/Selected", "Allows changes of the selected groups and components."},
                {"Unlock/All", "Allows changes of all groups and components."},
                {"Make Component...", "Makes one thing of what is selected; all its copies change together."},
                {"Make Group", "Makes one thing of what is selected, so that nothing else sticks to it."},
                {"Close Group/Component", "Ends the work inside the open group or component."},
                {"Intersect Faces", "Draws edges where faces go through one another."},
                {"With Model", "Draws edges where the selected faces meet anything in the model."},
                {"With Selection", "Draws edges where the selected faces meet one another."},
                {"With Context", "Draws edges where the selected faces meet others in the open group."},
                // View
                {"Toolbars", "Shows and hides groups of buttons."},
                {"Scene Tabs", "Shows and hides the tabs of the scenes above the view."},
                {"Hidden Geometry", "Shows what is hidden as a grid of dashes, to be selected."},
                {"Section Planes", "Shows and hides the planes that cut the model."},
                {"Section Cuts", "Cuts the model with the active planes, or shows it whole."},
                {"View/Axes", "Shows and hides the red, green and blue axes."},
                {"View/Guides", "Shows and hides guides."},
                {"View/Shadows", "Shows and hides the shadows that the sun casts."},
                {"View/Fog", "Shows and hides fog in the distance."},
                {"Edge Style", "How edges are drawn."},
                {"Edges", "Draws edges."},
                {"Back Edges", "Draws edges behind faces dashed."},
                {"Profiles", "Draws the outlines of bodies thicker."},
                {"Depth Cue", "Draws edges thicker the nearer they are."},
                {"Extension", "Draws edges a little beyond their ends."},
                {"Face Style", "How faces are drawn."},
                {"X-ray", "Makes all faces transparent."},
                {"Wireframe", "Draws edges only."},
                {"Hidden Line", "Draws faces in the color of the background: a drawing in lines."},
                {"Shaded", "Draws faces in the colors of their materials."},
                {"Shaded With Textures", "Draws faces with the pictures of their materials."},
                {"Monochrome", "Draws faces in the two colors for the front and the back."},
                {"Component Edit", "What can be seen while a group is open."},
                {"Hide Rest Of Model", "Hides everything but the open group and other copies of it."},
                {"Hide Similar Components", "Hides the other copies of the component that is open."},
                {"View/Animation", "Goes from scene to scene."},
                {"Add Scene", "Keeps the view as it is now as a new scene."},
                {"Update Scene", "Changes the scene to what the view shows now."},
                {"Delete Scene", "Takes the scene away. The model stays."},
                {"Previous Scene", "Goes to the scene before this one."},
                {"Next Scene", "Goes to the scene after this one."},
                {"Play", "Goes through all scenes, one after the other."},
                {"Stop", "Stays at the scene that is shown."},
                {"Animation/Settings...", "How long scenes stay and how long the way between them takes."},
                // Camera
                {"Camera/Previous", "Goes back to where the camera was."},
                {"Camera/Next", "Goes forward again after going back."},
                {"Standard Views", "Looks along one of the axes, or at an angle."},
                {"Top", "Looks down onto the model."},
                {"Bottom", "Looks up from below."},
                {"Front", "Looks along the green axis."},
                {"Back", "Looks against the green axis."},
                {"Left", "Looks along the red axis."},
                {"Right", "Looks against the red axis."},
                {"Iso", "Looks at the model from above, from the corner that is nearest."},
                {"Parallel Projection", "Draws what is far away as large as what is near."},
                {"Perspective", "Draws what is far away smaller, as the eye sees it."},
                {"Two-Point Perspective", "Keeps upright edges upright, as in drawings of buildings."},
                {"Match New Photo...", "Brings the camera to where a photograph was taken."},
                {"Edit Matched Photo", "Moves the lines that match the camera and the photograph."},
                {"Field of View...", "How wide the camera sees, in degrees."},
                {"Zoom Extents", "Shows the whole model."},
                {"Zoom to Photo", "Shows the whole photograph."},
                {"Zoom Selection", "Shows what is selected as large as possible."},
                // Draw, Tools
                {"Sandbox", "Tools for ground."},
                {"From Contours", "Lays ground over the selected lines."},
                {"Solid Tools", "Makes one body of several closed ones."},
                {"3D Text...", "Makes letters with depth."},
                // Window, Help
                {"Model Info", "Units, texts, dimensions and other things that belong to this model."},
                {"Entity Info", "Shows and changes what is known of the selection: layer, name, size."},
                {"Materials", "Colors and textures, and changing them."},
                {"Components", "Things that are ready to be put into the model."},
                {"Styles", "How edges, faces and the background are drawn."},
                {"Layers", "Shows and hides things by the layer that they are on."},
                {"Outliner", "All groups and components as a tree."},
                {"Scenes", "Keeps views, to come back to them."},
                {"Window/Shadows", "Where the sun stands, by time and day."},
                {"Window/Fog", "Where fog begins and where it is thickest."},
                {"Match Photo", "Photographs that the camera is matched with."},
                {"Soften Edges", "Hides edges between faces that nearly go on in one another."},
                {"Soften Edges...", "Hides edges between faces that nearly go on in one another."},
                {"Instructor", "Tells how to work with the tool in hand."},
                {"Preferences...", "Settings of the program, for all models."},
                {"Hide Dialogs", "Closes these windows."},
                {"About CNA Sketch", "Which version this is, and what it is made of."},
                // Menus of what is under the mouse
                {"Erase", "Takes what is selected out of the model."},
                {"Edit Group", "Opens the group, to change what is in it."},
                {"Edit Component", "Opens the component. All its copies change with it."},
                {"Explode", "Takes the thing apart into what is in it."},
                {"Rename...", "Gives the thing a name of its own."},
                {"Change Axes", "Changes where the thing has its origin and its directions."},
                {"Make Unique", "Makes a component of its own of it: the other copies change no longer with it."},
                {"Unglue", "Frees it from the face that it lies on."},
                {"Glue to Face", "Makes it go with the face that it lies on."},
                {"Reset Scale", "Gives it the size again that it was made in."},
                {"Reset Skew", "Makes its directions square again."},
                {"Scale Definition", "Makes the size that it has now the one that it was made in."},
                {"Reload...", "Puts what is in a file in the place of this component, everywhere in the model."},
                {"Context/Save As...", "Writes the component to a file of its own."},
                {"Export Picture...", "Writes the picture to a file."},
                {"Reload Picture...", "Puts another picture in its place."},
                {"Context/Select", "Selects what belongs to the selection."},
                {"Bounding Edges", "Selects the edges around the faces, too."},
                {"Connected Faces", "Selects the faces at the edges, too."},
                {"All Connected", "Selects everything that hangs together with it."},
                {"All on Same Layer", "Selects everything on its layer."},
                {"All With Same Material", "Selects everything with its material."},
                {"Area", "Adds up the area of faces."},
                {"Area/Selection", "The area of the selected faces."},
                {"Area/Layer", "The area of all faces on the same layer."},
                {"Area/Material", "The area of everything that has the same material."},
                {"Soften", "Hides the edge and makes the faces beside it go on in one another."},
                {"Unsoften", "Shows the edge between the faces again."},
                {"Divide", "Cuts the edge into equal pieces."},
                {"Divide...", "Cuts the edge into equal pieces."},
                {"Explode Curve", "Makes single edges of the pieces of the curve."},
                {"Convert to Polygon", "Makes a polygon of the circle: pulled up, it shows edges between its sides."},
                {"Point at Center", "Puts a guide point at the center."},
                {"Reverse Faces", "Turns the back to the front."},
                {"Orient Faces", "Turns all faces of the body the same way as this one."},
                {"Context/Align View", "Looks straight at it."},
                {"Align Axes", "Puts the axes onto the face."},
                {"Flip Along", "Mirrors what is selected."},
                {"Texture", "Moves and turns the picture on the face."},
                {"Position", "Moves, turns and stretches the picture on the face."},
                {"Make Unique Texture", "Makes a material of its own, with just the picture that this face shows."},
                {"Make Unique Material", "Gives the face a material of its own, to be changed without the others."},
                {"Edit Text", "Changes what is written."},
                {"Place Axes", "Puts the axes elsewhere."},
                {"Reset Axes", "Puts the axes back to where they were at first."},
                {"Hide Axes", "Makes the axes invisible."},
                {"Active Cut", "Cuts the model with this plane, or no longer."},
                {"Reverse", "Cuts away the other side."},
                {"Create Group from Slice", "Makes a group of the lines in which the plane cuts the model."},
                {"Fit to Face", "Makes the picture as large as the face."},
                {"Flip Left/Right", "Mirrors the picture on the face."},
                {"Flip Up/Down", "Turns the picture on the face upside down, mirrored."},
                {"Rotate 90°", "Turns the picture on the face."},
                {"Rotate 180°", "Turns the picture on the face."},
                {"Rotate 270°", "Turns the picture on the face."},
                {"Projected", "Lets the picture be painted onto other faces as if it were thrown onto them."},
                {"Reset Position", "Puts the picture back to where it was without being moved."},
                {"Type", "Whether the radius or the diameter is written."},
                {"Radius", "Writes the radius."},
                {"Diameter", "Writes the diameter."},
                {"Done", "Ends this work and keeps what was done."},
                {"Move Left", "Puts the scene before the one on its left."},
                {"Move Right", "Puts the scene after the one on its right."},
                {"Scenes...", "Shows all scenes with what they keep."},
                // Menus of the windows
                {"Go to Scene", "Shows the model as the scene has kept it."},
                {"Rename Scene", "Gives the scene another name."},
                {"Update the Picture", "Draws the small picture of the scene anew."},
                {"Add Scene with a Photograph...", "Makes a scene in which the camera is matched with a photograph."},
                {"Show Details", "Shows what each scene keeps, or the list alone."},
                {"Expand All", "Shows what is in every group."},
                {"Collapse All", "Shows only what is outermost."},
                {"Purge", "Takes away what is used nowhere."},
                {"Purge Unused", "Takes away what is used nowhere in the model."},
                {"Add to Model", "Keeps it in the model, even before it is used."},
                {"Duplicate", "Makes another one like it, to be changed."},
                {"Export Texture Image...", "Writes the picture of the texture to a file."},
                {"Open Collection...", "Shows what is in a folder."},
                {"New Collection...", "Makes a folder for things to be kept."},
                {"Save as New Collection...", "Writes everything that is shown here to a folder."},
                {"Refresh", "Looks once more what is in the folder."},
                {"Delete File", "Deletes the file from the folder. The model stays as it is."},
                {"Load Component From File...", "Brings a component from a file into the model."},
                {"Select Instances", "Selects all copies of the component in the open group."},
                {"Show Groups, Too", "Lists groups beside the components."},
            };
            return all;
        }
    }

    std::string sentenceFor(const std::string& menu, const std::string& entry)
    {
        const auto& all = table();
        if (menu == "Open Recent")
            return "Opens this model.";
        if (menu == "Toolbars")
            return "Shows and hides these buttons.";
        if (menu == "Flip Along")
            return "Mirrors what is selected along this axis.";
        if (const auto same = all.find(menu + "/" + entry); same != all.end())
            return same->second;
        for (int i = 0; i <= static_cast<int>(ToolKind::Divide); ++i)
            if (const auto kind = static_cast<ToolKind>(i); entry == nameOf(kind))
                return instructionsFor(kind).what;
        if (const auto same = all.find(entry); same != all.end())
            return same->second;
        // "Undo Move": the name tells what.
        if (entry.starts_with("Undo"))
            return "Takes back what was done last.";
        if (entry.starts_with("Redo"))
            return "Does again what was taken back last.";
        return {};
    }
}
