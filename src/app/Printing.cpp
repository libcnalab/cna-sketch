// SPDX-License-Identifier: MIT
#include "app/Printing.hpp"

#include <sstream>
#include <stdexcept>

#include "app/Programs.hpp"

namespace sketch::app::printing
{
    using programs::Outcome;
    using programs::run;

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
