// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <random>

#include "core/Recovery.hpp"

using namespace sketch;

namespace
{
    /// A directory that is gone after the test.
    struct Folder
    {
        std::filesystem::path path = std::filesystem::temp_directory_path() / ("cna-sketch-test-" + std::to_string(std::random_device{}()));
        Folder() { std::filesystem::create_directories(path); }
        ~Folder() { std::filesystem::remove_all(path); }
    };
    file::Contents named(const std::string& title)
    {
        file::Contents contents;
        contents.model.title = title;
        return contents;
    }
}

TEST(Backup, TheOldFileStaysBesideTheNewOne)
{
    const Folder folder;
    const auto path = folder.path / "House.csk";
    file::save(path, named("first"), true);
    EXPECT_FALSE(std::filesystem::exists(file::backupOf(path)));
    file::save(path, named("second"), true);
    file::save(path, named("third"), true);
    EXPECT_EQ(file::backupOf(path).filename(), "House.backup.csk");
    EXPECT_EQ(file::load(path).model.title, "third");
    EXPECT_EQ(file::load(file::backupOf(path)).model.title, "second");
    // A backup that is worked on gets none of its own.
    file::save(file::backupOf(path), named("fourth"), true);
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(folder.path), {}), 2);
}

TEST(Recovery, FindsWhatAProgramHasLeft)
{
    const Folder folder;
    const auto directory = folder.path / "recovery";
    EXPECT_TRUE(recovery::find(directory, [](long) { return false; }).empty());
    recovery::keep(directory, 17, named("mine"), folder.path / u8"Dům.csk");
    recovery::keep(directory, 18, named("other"), {});
    const auto left = recovery::find(directory, [](long process) { return process == 18; });
    ASSERT_EQ(left.size(), 1U);
    EXPECT_EQ(left[0].origin, folder.path / u8"Dům.csk");
    EXPECT_EQ(file::load(left[0].file).model.title, "mine");
    recovery::drop(left[0]);
    recovery::drop(directory, 18);
    EXPECT_TRUE(std::filesystem::is_empty(directory));
}
