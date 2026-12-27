// SPDX-License-Identifier: MIT
#pragma once

#include <compare>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "core/Model.hpp"

namespace sketch
{
    /// Something that can be selected, in the group that is open.
    struct Entity
    {
        enum class Kind : std::uint8_t { Edge, Face, Instance, Guide, Note, Dimension, Section };
        Kind kind = Kind::Edge;
        Id id = NONE;
        friend auto operator<=>(const Entity&, const Entity&) = default;
    };
    using Selection = std::set<Entity>;

    /// A model that is being worked on: its history, which group is open and what is selected.
    ///
    /// Every change is an operation with a name:
    ///
    ///     document.begin("Push/Pull");
    ///     document.mesh().pushPull(face, 100);
    ///     document.commit();
    class Document
    {
    public:
        [[nodiscard]] const Model& model() const { return model_; }

        /// @name Operations
        /// @{
        void begin(std::string name);
        /// Takes back what the running operation has done, and goes on with it: for previews that change with the mouse.
        void restart();
        void commit();
        void abort();
        [[nodiscard]] bool isRunning() const { return running_; }
        /// For changing; only while an operation runs.
        [[nodiscard]] Model& change();
        [[nodiscard]] Definition& edit(Id definition);
        /// What the user works in: the open group, or the model.
        [[nodiscard]] Definition& active() { return edit(activeDefinition()); }
        [[nodiscard]] Mesh& mesh() { return active().mesh; }
        /// @}

        [[nodiscard]] bool canUndo() const { return !undo_.empty() && !running_; }
        [[nodiscard]] bool canRedo() const { return !redo_.empty() && !running_; }
        [[nodiscard]] std::string undoName() const { return undo_.empty() ? "" : undo_.back().name; }
        [[nodiscard]] std::string redoName() const { return redo_.empty() ? "" : redo_.back().name; }
        void undo();
        void redo();

        /// @name The open group
        /// @{
        [[nodiscard]] const std::vector<Id>& path() const { return path_; } ///< instances, from the model inwards
        [[nodiscard]] Id activeDefinition() const;
        [[nodiscard]] const Definition& activeContent() const { return model_.definition(activeDefinition()); }
        /// From the coordinates of the open group to those of the model.
        [[nodiscard]] Transform activeTransform() const;
        void open(Id instance);
        void close();
        void closeAll();
        /// @}

        [[nodiscard]] const Selection& selection() const { return selection_; }
        void select(Selection selection);
        void clearSelection() { select({}); }
        [[nodiscard]] bool isSelected(Entity entity) const { return selection_.contains(entity); }
        [[nodiscard]] std::set<Id> selected(Entity::Kind kind) const;
        [[nodiscard]] bool exists(Entity entity) const;

        /// Another number whenever the model is another one.
        [[nodiscard]] std::uint64_t revision() const { return revision_; }
        /// Another number whenever the selection or the open group is another one.
        [[nodiscard]] std::uint64_t selectionRevision() const { return selectionRevision_; }
        [[nodiscard]] bool isModified() const { return savedRevision_ != contentRevision_; }
        void markSaved() { savedRevision_ = contentRevision_; }
        /// Another model in the place of this one, without history.
        void replace(Model model);
        /// Changes how the model is looked at, without a step in the history. @param counts whether it is worth saving
        void adjust(const std::function<void(Model&)>& change, bool counts = false);

        /// Called after the model or the selection has changed.
        std::function<void()> onChange;

    private:
        struct Step
        {
            std::string name;
            Model model;
            std::uint64_t content;
        };
        void changed();
        void keepValid();
        /// What of the selection is in another state of the model, too.
        [[nodiscard]] Selection stillThere(const Model& other) const;

        Model model_, before_;
        std::vector<Step> undo_, redo_;
        std::string name_;
        bool running_ = false;
        std::set<Id> own_; ///< definitions that the running operation has copied already
        std::vector<Id> path_;
        Selection selection_, selectionBefore_;
        std::uint64_t revision_ = 1, selectionRevision_ = 1, contentRevision_ = 1, lastContent_ = 1, savedRevision_ = 1;
    };
}
