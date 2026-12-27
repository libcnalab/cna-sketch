// SPDX-License-Identifier: MIT
#include "core/Xml.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <stdexcept>

namespace sketch
{
    namespace
    {
        constexpr std::size_t DEEPEST = 200;

        void append(std::string& to, std::uint32_t c)
        {
            if (c < 0x80)
                to += static_cast<char>(c);
            else if (c < 0x800)
                to += {static_cast<char>(0xC0 | (c >> 6)), static_cast<char>(0x80 | (c & 0x3F))};
            else if (c < 0x10000)
                to += {static_cast<char>(0xE0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
            else
                to += {static_cast<char>(0xF0 | (c >> 18)), static_cast<char>(0x80 | ((c >> 12) & 0x3F)), static_cast<char>(0x80 | ((c >> 6) & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
        }

        class Parser
        {
        public:
            explicit Parser(std::string_view all) : all_(all) {}

            Xml read()
            {
                if (all_.starts_with("\xEF\xBB\xBF"))
                    at_ = 3;
                Xml top;
                std::vector<Xml*> open{&top};
                while (at_ < all_.size())
                {
                    if (all_[at_] != '<')
                    {
                        const auto end = std::min(all_.find('<', at_), all_.size());
                        if (open.size() > 1)
                            decode(open.back()->text, all_.substr(at_, end - at_));
                        at_ = end;
                    }
                    else if (skip("<!--", "-->") || skip("<?", "?>"))
                        continue;
                    else if (starts("<![CDATA["))
                    {
                        const auto from = at_ + 9, end = all_.find("]]>", from);
                        if (end == std::string_view::npos)
                            damaged();
                        if (open.size() > 1)
                            open.back()->text += all_.substr(from, end - from);
                        at_ = end + 3;
                    }
                    else if (starts("<!"))
                        declaration();
                    else if (starts("</"))
                    {
                        at_ += 2;
                        if (open.size() < 2 || name() != open.back()->name)
                            damaged();
                        blanks();
                        expect('>');
                        open.pop_back();
                        if (open.size() == 1)
                            return std::move(top.children.front());
                    }
                    else
                    {
                        ++at_;
                        Xml one;
                        one.name = name();
                        if (one.name.empty())
                            damaged();
                        const bool closed = attributes(one);
                        // Those that are open stay where they are: only the innermost one gets children.
                        Xml& made = open.back()->children.emplace_back(std::move(one));
                        if (closed && open.size() == 1)
                            return std::move(top.children.front());
                        if (!closed)
                            open.push_back(&made);
                        if (open.size() > DEEPEST)
                            throw std::runtime_error("The file is nested too deeply.");
                    }
                }
                damaged();
            }

        private:
            [[noreturn]] void damaged() const
            {
                throw std::runtime_error("The file is damaged, or it is no XML: line " + std::to_string(1 + std::count(all_.begin(), all_.begin() + static_cast<std::ptrdiff_t>(std::min(at_, all_.size())), '\n')) + ".");
            }
            [[nodiscard]] bool starts(std::string_view with) const { return all_.substr(at_).starts_with(with); }
            bool skip(std::string_view from, std::string_view to)
            {
                if (!starts(from))
                    return false;
                const auto end = all_.find(to, at_ + from.size());
                if (end == std::string_view::npos)
                    damaged();
                at_ = end + to.size();
                return true;
            }
            /// A document type, perhaps with declarations in brackets.
            void declaration()
            {
                int brackets = 0;
                for (; at_ < all_.size(); ++at_)
                {
                    const char c = all_[at_];
                    brackets += c == '[' ? 1 : c == ']' ? -1 : 0;
                    if (c == '>' && brackets <= 0)
                    {
                        ++at_;
                        return;
                    }
                }
                damaged();
            }
            void blanks()
            {
                while (at_ < all_.size() && (all_[at_] == ' ' || all_[at_] == '\t' || all_[at_] == '\r' || all_[at_] == '\n'))
                    ++at_;
            }
            void expect(char c)
            {
                if (at_ >= all_.size() || all_[at_] != c)
                    damaged();
                ++at_;
            }
            std::string name()
            {
                const auto end = std::min(all_.find_first_of(" \t\r\n/>=<\"'", at_), all_.size());
                std::string_view whole = all_.substr(at_, end - at_);
                at_ = end;
                if (const auto colon = whole.rfind(':'); colon != std::string_view::npos)
                    whole.remove_prefix(colon + 1);
                return std::string(whole);
            }
            /// @return whether the element ends with them
            bool attributes(Xml& of)
            {
                for (;;)
                {
                    blanks();
                    if (starts("/>"))
                    {
                        at_ += 2;
                        return true;
                    }
                    if (starts(">"))
                    {
                        ++at_;
                        return false;
                    }
                    std::string called = name();
                    if (called.empty())
                        damaged();
                    blanks();
                    expect('=');
                    blanks();
                    if (at_ >= all_.size() || (all_[at_] != '"' && all_[at_] != '\''))
                        damaged();
                    const auto end = all_.find(all_[at_], at_ + 1);
                    if (end == std::string_view::npos)
                        damaged();
                    std::string value;
                    decode(value, all_.substr(at_ + 1, end - at_ - 1));
                    of.attributes.emplace_back(std::move(called), std::move(value));
                    at_ = end + 1;
                }
            }
            static void decode(std::string& to, std::string_view text)
            {
                while (!text.empty())
                {
                    const auto mark = text.find('&');
                    to += text.substr(0, mark);
                    if (mark == std::string_view::npos)
                        return;
                    text.remove_prefix(mark);
                    const auto end = text.find(';');
                    const std::string_view what = end == std::string_view::npos ? std::string_view{} : text.substr(1, end - 1);
                    std::uint32_t code = 0;
                    if (what == "lt")
                        code = '<';
                    else if (what == "gt")
                        code = '>';
                    else if (what == "amp")
                        code = '&';
                    else if (what == "quot")
                        code = '"';
                    else if (what == "apos")
                        code = '\'';
                    else if (what.starts_with('#'))
                    {
                        const bool hex = what.size() > 1 && (what[1] == 'x' || what[1] == 'X');
                        const std::string_view digits = what.substr(hex ? 2 : 1);
                        const auto [stop, error] = std::from_chars(digits.data(), digits.data() + digits.size(), code, hex ? 16 : 10);
                        if (error != std::errc{} || stop != digits.data() + digits.size() || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000))
                            code = 0;
                    }
                    if (code == 0)
                    {
                        // Unknown: it stays as it is written.
                        to += '&';
                        text.remove_prefix(1);
                        continue;
                    }
                    append(to, code);
                    text.remove_prefix(end + 1);
                }
            }

            std::string_view all_;
            std::size_t at_ = 0;
        };
    }

    const Xml* Xml::child(std::string_view called) const
    {
        const auto at = std::ranges::find(children, called, &Xml::name);
        return at == children.end() ? nullptr : &*at;
    }

    const Xml* Xml::find(std::string_view path) const
    {
        const Xml* at = this;
        while (at != nullptr && !path.empty())
        {
            const auto end = std::min(path.find('/'), path.size());
            at = at->child(path.substr(0, end));
            path.remove_prefix(std::min(end + 1, path.size()));
        }
        return at;
    }

    std::string Xml::attribute(std::string_view called, std::string_view otherwise) const
    {
        const auto at = std::ranges::find(attributes, called, &std::pair<std::string, std::string>::first);
        return at == attributes.end() ? std::string(otherwise) : at->second;
    }

    Xml Xml::parse(std::string_view file) { return Parser(file).read(); }

    std::string Xml::escaped(std::string_view text)
    {
        std::string result;
        for (std::size_t i = 0; i < text.size();)
        {
            const auto c = static_cast<unsigned char>(text[i]);
            const std::size_t more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 9;
            bool good = more < 9 && i + more < text.size();
            for (std::size_t k = 1; good && k <= more; ++k)
                good = (static_cast<unsigned char>(text[i + k]) & 0xC0) == 0x80;
            if (!good || (c < 0x20 && c != '\t' && c != '\n' && c != '\r'))
            {
                result += '?';
                ++i;
                continue;
            }
            switch (c)
            {
            case '<': result += "&lt;"; break;
            case '>': result += "&gt;"; break;
            case '&': result += "&amp;"; break;
            case '"': result += "&quot;"; break;
            default: result += text.substr(i, more + 1);
            }
            i += more + 1;
        }
        return result;
    }
}
