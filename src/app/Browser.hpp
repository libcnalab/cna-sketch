// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <map>

#include "CNAUI/scene/image/Image.hpp"
#include "app/Icons.hpp"
#include "app/Panel.hpp"
#include "core/Commands.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "core/Units.hpp"

namespace sketch::app
{
    using PicturePtr = std::shared_ptr<image::Image>;

    [[nodiscard]] std::shared_ptr<VBox> column();
    [[nodiscard]] std::shared_ptr<HBox> line(std::vector<std::shared_ptr<Node>> parts);
    [[nodiscard]] std::shared_ptr<Label> note(const std::string& text);
    /// Asks for a picture. @return its name and bytes; nothing if the user does not want to or it cannot be read
    [[nodiscard]] std::optional<std::pair<std::string, Bytes>> choosePicture(Context& context);

    /// A panel with collections to choose from: what is in the model, what comes with the program, and directories of the
    /// user. Above is what is chosen, below are pages, of which the first shows a collection.
    class Browser : public Panel
    {
    public:
        struct Collection
        {
            enum class Kind { InModel, Library, Directory };
            Kind kind = Kind::InModel;
            std::string name;
            std::filesystem::path path = {};
            friend bool operator==(const Collection&, const Collection&) = default;
        };
        struct Item
        {
            std::string name, description;
            std::function<PicturePtr(int size)> picture;
            bool marked = false; ///< used in the model
            bool chosen = false;
            std::function<void()> click;
            std::function<void(ContextMenu&)> menu;
        };

    protected:
        /// @param directory where collections of the user are, among the settings; @param extension of their files
        Browser(Context& context, const std::string& title, double width, double height, std::string directory, std::string extension, std::vector<std::string> pages, bool wide);

        [[nodiscard]] virtual std::vector<std::string> groups() const = 0;
        [[nodiscard]] virtual std::vector<Item> itemsOf(const Collection& collection) = 0;
        [[nodiscard]] virtual std::shared_ptr<Node> header() = 0;
        /// All but the first.
        [[nodiscard]] virtual std::shared_ptr<Node> page(int number) = 0;
        /// What of the content depends on the model.
        [[nodiscard]] virtual std::string content() const = 0;
        /// More for the menu of a collection.
        virtual void moreDetails(ContextMenu&) {}
        /// Writes one file into a directory for everything in a collection.
        virtual void writeAll(const Collection& from, const std::filesystem::path& directory) = 0;
        /// Something of a collection is chosen; with a second pane open it can be there.
        [[nodiscard]] std::shared_ptr<Node> shelf(std::size_t number);

        [[nodiscard]] std::string state() const final;
        [[nodiscard]] std::shared_ptr<Node> build() final;
        void showPage(int number);
        void showEditing() override { showPage(1); }
        [[nodiscard]] int pageShown() const { return page_; }
        void go(const Collection& collection, std::size_t shelf = 0);

        /// @name Parts
        /// @{
        static void add(ContextMenu& menu, const std::string& text, std::function<void()> action, bool enabled = true);
        [[nodiscard]] std::shared_ptr<Button> tool(Icon icon, const std::string& tip, std::function<void()> action, bool enabled = true);
        /// A picture that is made once for a key.
        [[nodiscard]] PicturePtr kept(const std::string& key, const std::function<sketch::Image()>& make);
        [[nodiscard]] static std::shared_ptr<Node> framed(const PicturePtr& picture, double size);
        /// @}
        /// Adds "Save As..." and the collections of the user to a menu.
        void addSaving(ContextMenu& menu, const std::string& name, std::function<void(const std::filesystem::path&)> write);
        void addDeleting(ContextMenu& menu, const std::filesystem::path& file);
        /// Runs something that may fail with files, and says so.
        void trying(const std::string& what, const std::function<void()>& action);
        [[nodiscard]] const std::string& extension() const { return extension_; }

    private:
        struct Shelf
        {
            std::vector<Collection> visited{{}};
            std::size_t at = 0;
            [[nodiscard]] const Collection& now() const { return visited[at]; }
        };
        [[nodiscard]] std::vector<Collection> collections() const;
        [[nodiscard]] std::shared_ptr<Node> navigation(std::size_t number);
        [[nodiscard]] std::shared_ptr<Node> tile(const Item& item, std::size_t shelf);
        void fillDetails(ContextMenu& menu, std::size_t shelf);
        [[nodiscard]] std::filesystem::path home() const;
        [[nodiscard]] std::filesystem::path listFile() const;

        std::string directory_, extension_;
        std::vector<std::string> pages_;
        bool wide_; ///< large tiles with names
        int page_ = 0, size_ = 1, refreshed_ = 0;
        bool list_ = false, second_ = false;
        Shelf shelves_[2];
        std::map<std::string, PicturePtr> pictures_;
        std::shared_ptr<ContextMenu> menu_;
    };
}
