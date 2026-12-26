// SPDX-License-Identifier: MIT
#include "app/Printing.hpp"

#include <sstream>
#include <stdexcept>

#if defined(__unix__) || defined(__APPLE__)
#include <array>
#include <cerrno>
#include <csignal>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ; // NOLINT(readability-redundant-declaration): not everywhere declared
#endif

namespace sketch::app::printing
{
    namespace
    {
        struct Outcome
        {
            bool isThere = false;
            int code = -1;
            std::string words; ///< what it has written
        };

#if defined(__unix__) || defined(__APPLE__)
        /// Runs a program without a shell, so that names are only names.
        Outcome run(std::vector<std::string> words)
        {
            Outcome outcome;
            std::array<int, 2> ends{};
            if (pipe(ends.data()) != 0)
                return outcome;
            posix_spawn_file_actions_t actions;
            posix_spawn_file_actions_init(&actions);
            posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
            posix_spawn_file_actions_adddup2(&actions, ends[1], STDERR_FILENO);
            posix_spawn_file_actions_addclose(&actions, ends[0]);
            posix_spawn_file_actions_addclose(&actions, ends[1]);
            std::vector<char*> arguments;
            for (std::string& word : words)
                arguments.push_back(word.data());
            arguments.push_back(nullptr);
            pid_t child = 0;
            outcome.isThere = posix_spawnp(&child, arguments[0], &actions, nullptr, arguments.data(), environ) == 0;
            posix_spawn_file_actions_destroy(&actions);
            close(ends[1]);
            if (outcome.isThere)
            {
                std::array<char, 512> part{};
                for (ssize_t n = 0; (n = read(ends[0], part.data(), part.size())) > 0 || (n < 0 && errno == EINTR);)
                    if (n > 0)
                        outcome.words.append(part.data(), static_cast<std::size_t>(n));
                int status = 0;
                while (waitpid(child, &status, 0) < 0 && errno == EINTR)
                {
                }
                outcome.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
            }
            close(ends[0]);
            return outcome;
        }
#else
        Outcome run(const std::vector<std::string>&) { return {}; }
#endif
    }

    std::vector<std::string> printers()
    {
        std::vector<std::string> names;
        const Outcome told = run({"lpstat", "-e"});
        if (told.code != 0)
            return names;
        std::istringstream lines(told.words);
        for (std::string name; std::getline(lines, name);)
            if (!name.empty())
                names.push_back(name);
        return names;
    }

    void send(const std::filesystem::path& file, const std::string& printer, const std::string& paper, const std::string& title, int copies)
    {
        std::vector<std::string> words{"lp", "-t", title, "-n", std::to_string(copies), "-o", "media=" + paper, "-o", "print-scaling=none"};
        if (!printer.empty())
            words.insert(words.end(), {"-d", printer});
        words.insert(words.end(), {"--", file.string()});
        const Outcome told = run(words);
        if (!told.isThere || told.code == 127)
            throw std::runtime_error("The printing system (CUPS, with its program \"lp\") was not found. Export a PDF instead and print it with another program.");
        if (told.code != 0)
            throw std::runtime_error(told.words.empty() ? "The printing system has refused it." : told.words);
    }
}
