// SPDX-License-Identifier: MIT
#include "app/Programs.hpp"

#include <thread>

#if defined(__unix__) || defined(__APPLE__)
#include <array>
#include <cerrno>
#include <csignal>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ; // NOLINT(readability-redundant-declaration): not everywhere declared
#elif defined(_WIN32)
#include <process.h>
#include <windows.h>
#endif

namespace sketch::app::programs
{
#if defined(__unix__) || defined(__APPLE__)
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

    bool start(std::vector<std::string> words)
    {
        std::vector<char*> arguments;
        for (std::string& word : words)
            arguments.push_back(word.data());
        arguments.push_back(nullptr);
        pid_t child = 0;
        if (posix_spawnp(&child, arguments[0], nullptr, nullptr, arguments.data(), environ) != 0)
            return false;
        // Somebody has to hear that it has ended.
        std::thread([child] {
            while (waitpid(child, nullptr, 0) < 0 && errno == EINTR)
            {
            }
        }).detach();
        return true;
    }

    long ownNumber() { return static_cast<long>(getpid()); }
    bool isRunning(long process) { return process > 0 && (kill(static_cast<pid_t>(process), 0) == 0 || errno == EPERM); }
#else
    Outcome run(std::vector<std::string>) { return {}; }
    bool start(std::vector<std::string>) { return false; }
#if defined(_WIN32)
    long ownNumber() { return _getpid(); }
    bool isRunning(long process)
    {
        const HANDLE one = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(process));
        DWORD code = 0;
        const bool runs = one != nullptr && GetExitCodeProcess(one, &code) != 0 && code == STILL_ACTIVE;
        if (one != nullptr)
            CloseHandle(one);
        return runs;
    }
#else
    long ownNumber() { return 1; }
    bool isRunning(long process) { return process == ownNumber(); }
#endif
#endif
}
