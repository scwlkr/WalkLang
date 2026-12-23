#include "docs/sitegen.h"

#include "docs/api_docs.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace walk::docs {
namespace {

struct DocPage {
    std::string source;
    std::string output;
    std::string title;
    std::string nav_title;
    std::string group;
    bool hide_from_nav = false;
};

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream text;
    text << input.rdbuf();
    return text.str();
}

Result<void> write_file(const std::filesystem::path& path, const std::string& text) {
    try {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::binary);
        if (!output) {
            return Result<void>::failure("could not write " + path.string());
        }
        output << text;
    } catch (const std::filesystem::filesystem_error& error) {
        return Result<void>::failure(error.what());
    }
    return Result<void>::success();
}

Result<void> copy_asset(const std::filesystem::path& source, const std::filesystem::path& target) {
    try {
        std::filesystem::create_directories(target.parent_path());
        std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing);
    } catch (const std::filesystem::filesystem_error& error) {
        return Result<void>::failure(error.what());
    }
    return Result<void>::success();
}

std::string trim(const std::string& text) {
    const std::size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) {
        return "";
    }
    const std::size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(start, end - start + 1);
}

bool starts_with(const std::string& text, const std::string& prefix) {
    return text.rfind(prefix, 0) == 0;
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    if (!text.empty() && text.back() == '\n') {
        lines.emplace_back();
    }
    return lines;
}

std::string html_escape(const std::string& text) {
    std::ostringstream out;
    for (const char ch : text) {
        switch (ch) {
        case '&':
            out << "&amp;";
            break;
        case '<':
            out << "&lt;";
            break;
        case '>':
            out << "&gt;";
            break;
        case '"':
            out << "&#34;";
            break;
        case '\'':
            out << "&#39;";
            break;
        default:
            out << ch;
            break;
        }
    }
    return out.str();
}

std::vector<DocPage> site_pages() {
    return {
        {"README.md", "docs/index.html", "WalkLang Documentation", "Documentation", "Start", false},
        {"INSTALL.md", "docs/INSTALL.html", "", "Install", "Start", false},
        {"PROJECTS.md", "docs/PROJECTS.html", "", "Project Mode", "Start", false},
        {"SYNTAX.md", "docs/SYNTAX.html", "", "Syntax", "Language", false},
        {"SPEC.md", "docs/SPEC.html", "", "Specification", "Language", false},
        {"LANGUAGE_CONCEPTS.md", "docs/LANGUAGE_CONCEPTS.html", "", "Language Concepts", "Language", false},
        {"STDLIB.md", "docs/STDLIB.html", "", "Standard Library", "Language", false},
        {"ERRORS.md", "docs/ERRORS.html", "", "Diagnostics", "Language", false},
        {"COMPATIBILITY.md", "docs/COMPATIBILITY.html", "", "Compatibility", "Language", false},
        {"MIGRATING.md", "docs/MIGRATING.html", "", "Migration", "Language", false},
        {"DEPRECATION.md", "docs/DEPRECATION.html", "", "Deprecation", "Language", false},
        {"STABLE_FEATURES.md", "docs/STABLE_FEATURES.html", "", "", "Releases", true},
        {"EXPERIMENTAL_COMPOSITION.md", "docs/EXPERIMENTAL_COMPOSITION.html", "", "", "Releases", true},
        {"PACKAGES.md", "docs/PACKAGES.html", "", "", "Releases", true},
        {"TOOLING.md", "docs/TOOLING.html", "", "Editor And Docs Tools", "Tools", false},
        {"RUNTIME_BACKEND.md", "docs/RUNTIME_BACKEND.html", "", "Runtime And Backend", "Tools", false},
        {"NETWORKING.md", "docs/NETWORKING.html", "", "Draft Networking", "Tools", false},
        {"RICH_RUNTIMES.md", "docs/RICH_RUNTIMES.html", "", "Rich Runtimes", "Tools", false},
        {"reference/api.md", "docs/reference/api.html", "WalkLang API Reference", "API Reference", "Reference", false},
        {"DOCS_SITE.md", "docs/DOCS_SITE.html", "", "Docs Site", "Reference", false},
        {"ARCHITECTURE.md", "docs/ARCHITECTURE.html", "", "Architecture", "Project", false},
        {"DESIGN_RULES.md", "docs/DESIGN_RULES.html", "", "Design Rules", "Project", false},
        {"SYSTEMS_COMPILER_PORT_PLAN.md", "docs/SYSTEMS_COMPILER_PORT_PLAN.html", "", "Systems Compiler Port", "Project", false},
        {"STANDARD_PLATFORM.md", "docs/STANDARD_PLATFORM.html", "", "Standard Platform", "Project", false},
        {"EXPLICIT_SYSTEMS_TRACK.md", "docs/EXPLICIT_SYSTEMS_TRACK.html", "", "Explicit Systems Track", "Project", false},
        {"DOCS_STYLE_GUIDE.md", "docs/DOCS_STYLE_GUIDE.html", "", "Docs Style Guide", "Project", false},
        {"PURPOSE.md", "docs/PURPOSE.html", "", "Purpose", "Project", false},
        {"ROADMAP.md", "docs/ROADMAP.html", "", "Roadmap", "Project", false},
        {"STATUS.md", "docs/STATUS.html", "", "Status", "Project", false},
        {"RELEASE_NOTES.md", "docs/RELEASE_NOTES.html", "", "Version History", "Releases", false},
    };
}

std::string markdown_title(const std::string& source) {
    for (const std::string& line : split_lines(source)) {
        if (starts_with(line, "# ")) {
            return trim(line.substr(2));
        }
    }
    return "Documentation";
}

bool heading(const std::string& line, int& level, std::string& text) {
    level = 0;
    while (level < static_cast<int>(line.size()) && line[static_cast<std::size_t>(level)] == '#') {
        ++level;
    }
    if (level == 0 || level > 4 || level >= static_cast<int>(line.size()) || line[static_cast<std::size_t>(level)] != ' ') {
        return false;
    }
    text = trim(line.substr(static_cast<std::size_t>(level) + 1));
    return true;
}

std::string slug(const std::string& text) {
    std::ostringstream out;
    bool last_dash = false;
    for (const unsigned char raw : text) {
        const char ch = static_cast<char>(std::tolower(raw));
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            out << ch;
            last_dash = false;
        } else if (!last_dash) {
            out << '-';
            last_dash = true;
        }
    }
    std::string result = out.str();
    while (!result.empty() && result.front() == '-') {
        result.erase(result.begin());
    }
    while (!result.empty() && result.back() == '-') {
        result.pop_back();
    }
    return result;
}

std::string asset_prefix_for(const std::string& current) {
    const std::filesystem::path dir = std::filesystem::path(current).parent_path();
    if (dir.empty()) {
        return "";
    }
    const std::string generic = dir.generic_string();
    const int depth = static_cast<int>(std::count(generic.begin(), generic.end(), '/'));
    std::string prefix;
    for (int index = 0; index < depth + 1; ++index) {
        prefix += "../";
    }
    return prefix;
}

std::string rel_url(const std::string& from, const std::string& to) {
    const std::filesystem::path base = std::filesystem::path(from).parent_path();
    if (base.empty()) {
        return std::filesystem::path(to).generic_string();
    }
    const std::filesystem::path rel = std::filesystem::path(to).lexically_relative(base);
    const std::string generic = rel.generic_string();
    return generic.empty() ? std::filesystem::path(to).generic_string() : generic;
}

std::string short_title(std::string title) {
    for (const char* prefix : {"WalkLang ", "Official "}) {
        if (starts_with(title, prefix)) {
            title = title.substr(std::string(prefix).size());
        }
    }
    return title;
}

std::vector<std::string> sorted_groups(const std::vector<DocPage>& pages) {
    const std::vector<std::string> order = {"Start", "Language", "Reference", "Tools", "Project", "Releases"};
    std::set<std::string> present;
    for (const DocPage& page : pages) {
        if (!page.hide_from_nav) {
            present.insert(page.group);
        }
    }
    std::vector<std::string> result;
    for (const std::string& group : order) {
        if (present.erase(group) != 0) {
            result.push_back(group);
        }
    }
    result.insert(result.end(), present.begin(), present.end());
    return result;
}

std::string render_shortcuts(const std::string& current) {
    std::ostringstream out;
    out << "<nav class=\"doc-shortcuts\" aria-label=\"Docs shortcuts\">\n";
    out << "<a href=\"" << rel_url(current, "docs/INSTALL.html") << "\">Install</a>\n";
    out << "<a href=\"" << rel_url(current, "docs/reference/api.html") << "\">API Reference</a>\n";
    out << "<a href=\"" << rel_url(current, "docs/STATUS.html") << "\">Status</a>\n";
    out << "</nav>\n";
    return out.str();
}

std::string render_sidebar(const std::string& current, const std::vector<DocPage>& pages) {
    std::ostringstream out;
    out << "<aside class=\"sidebar\">\n";
    out << "<a class=\"brand\" href=\"" << rel_url(current, "index.html") << "\"><img src=\"" << asset_prefix_for(current)
        << "assets/icon.svg\" alt=\"\"><span><strong>WalkLang</strong><span>Docs and reference</span></span></a>\n";
    out << render_shortcuts(current);
    out << "<nav class=\"nav\" aria-label=\"Documentation\">\n";
    for (const std::string& group : sorted_groups(pages)) {
        out << "<h2>" << html_escape(group) << "</h2>\n";
        for (const DocPage& page : pages) {
            if (page.hide_from_nav || page.group != group) {
                continue;
            }
            std::string title = page.nav_title.empty() ? page.title : page.nav_title;
            if (title.empty()) {
                title = std::filesystem::path(page.output).stem().string();
            }
            out << "<a href=\"" << rel_url(current, page.output) << "\"";
            if (page.output == current) {
                out << " aria-current=\"page\"";
            }
            out << ">" << html_escape(short_title(title)) << "</a>\n";
        }
        if (group == "Reference") {
            out << "<a href=\"" << rel_url(current, "docs/reference/index.html") << "\">Reference Index</a>\n";
        }
    }
    out << "</nav>\n</aside>\n";
    return out.str();
}

std::string rewrite_markdown_href(std::string href, const std::string& current) {
    if (starts_with(href, "http://") || starts_with(href, "https://") || starts_with(href, "#") || starts_with(href, "mailto:")) {
        return href;
    }
    std::string anchor;
    const std::size_t anchor_pos = href.find('#');
    if (anchor_pos != std::string::npos) {
        anchor = href.substr(anchor_pos);
        href = href.substr(0, anchor_pos);
    }
    if (href.size() >= 3 && href.substr(href.size() - 3) == ".md") {
        std::string target = href.substr(0, href.size() - 3) + ".html";
        if (std::filesystem::path(href).filename() == "README.md") {
            target = (std::filesystem::path(href).parent_path() / "index.html").generic_string();
        }
        return rel_url(current, (std::filesystem::path("docs") / target).generic_string()) + anchor;
    }
    return href + anchor;
}

std::string linkify_escaped_text(const std::string& escaped, const std::string& current) {
    static const std::regex link_re(R"(\[([^\]]+)\]\(([^)]+)\))");
    std::ostringstream out;
    std::sregex_iterator it(escaped.begin(), escaped.end(), link_re);
    std::sregex_iterator end;
    std::size_t last = 0;
    for (; it != end; ++it) {
        out << escaped.substr(last, static_cast<std::size_t>(it->position()) - last);
        const std::string label = (*it)[1].str();
        const std::string href = rewrite_markdown_href((*it)[2].str(), current);
        out << "<a href=\"" << html_escape(href) << "\">" << label << "</a>";
        last = static_cast<std::size_t>(it->position() + it->length());
    }
    out << escaped.substr(last);
    return out.str();
}

std::string inline_markdown(const std::string& text, const std::string& current) {
    std::ostringstream out;
    std::size_t start = 0;
    bool code = false;
    for (;;) {
        const std::size_t tick = text.find('`', start);
        const std::string part = text.substr(start, tick == std::string::npos ? std::string::npos : tick - start);
        if (code) {
            out << "<code>" << html_escape(part) << "</code>";
        } else {
            out << linkify_escaped_text(html_escape(part), current);
        }
        if (tick == std::string::npos) {
            break;
        }
        code = !code;
        start = tick + 1;
    }
    return out.str();
}

std::string markdown_to_html(const std::string& source, const std::string& current) {
    std::ostringstream out;
    std::vector<std::string> paragraph;
    bool in_list = false;
    bool in_code = false;
    std::string code_lang;
    std::ostringstream code;

    auto flush_paragraph = [&] {
        if (paragraph.empty()) {
            return;
        }
        std::ostringstream joined;
        for (std::size_t index = 0; index < paragraph.size(); ++index) {
            if (index != 0) {
                joined << ' ';
            }
            joined << paragraph[index];
        }
        out << "<p>" << inline_markdown(joined.str(), current) << "</p>\n";
        paragraph.clear();
    };
    auto close_list = [&] {
        if (in_list) {
            out << "</ul>\n";
            in_list = false;
        }
    };
    auto flush_code = [&] {
        std::string class_attr;
        if (!code_lang.empty()) {
            class_attr = " class=\"language-" + html_escape(code_lang) + "\"";
        }
        std::string code_text = code.str();
        while (!code_text.empty() && code_text.back() == '\n') {
            code_text.pop_back();
        }
        out << "<pre><code" << class_attr << ">" << html_escape(code_text) << "</code></pre>\n";
        code.str("");
        code.clear();
        code_lang.clear();
    };

    for (const std::string& line : split_lines(source)) {
        const std::string trimmed = trim(line);
        if (starts_with(trimmed, "```")) {
            if (in_code) {
                flush_code();
                in_code = false;
                continue;
            }
            flush_paragraph();
            close_list();
            in_code = true;
            code_lang = trim(trimmed.substr(3));
            continue;
        }
        if (in_code) {
            code << line << '\n';
            continue;
        }
        if (trimmed.empty()) {
            flush_paragraph();
            close_list();
            continue;
        }
        int level = 0;
        std::string heading_text;
        if (heading(trimmed, level, heading_text)) {
            flush_paragraph();
            close_list();
            const std::string id = slug(heading_text);
            out << "<h" << level << " id=\"" << id << "\">" << inline_markdown(heading_text, current) << "</h" << level << ">\n";
            continue;
        }
        if (starts_with(trimmed, "- ")) {
            flush_paragraph();
            if (!in_list) {
                out << "<ul>\n";
                in_list = true;
            }
            out << "<li>" << inline_markdown(trim(trimmed.substr(2)), current) << "</li>\n";
            continue;
        }
        paragraph.push_back(trimmed);
    }
    if (in_code) {
        flush_code();
    }
    flush_paragraph();
    close_list();
    return "<article class=\"doc\">\n" + out.str() + "</article>\n";
}

const char* const studio_name = "M3.1 4.6C7.2 9 9.7 14.6 12.4 19.9C15.1 25.5 17.6 31.2 19.7 37.1C21.6 42.5 23.1 48 24.5 53.6C25.8 59.1 26.9 64.8 27.8 70.4C28.8 76.6 29.5 82.7 30 88.9C30.4 94.8 31.2 100.8 30.1 106.6C25.5 102.6 22.5 97 19.4 91.7C16.3 86.3 13.4 80.7 10.9 74.9C8.6 69.6 6.6 64.2 4.9 58.7C3.2 53.3 1.9 47.7 1.1 42C0.3 35.8 0 29.4 0.2 23.1C0.5 16.9 0.6 10.4 3.1 4.6ZM40.1 105.6C37.8 100.1 38 93.9 38.1 87.9C38.2 82.2 39 76.6 40.3 71.1C41.7 65.7 43.2 60.2 45 54.9C46.8 49.5 48.9 44.3 51.1 39.1C53.4 33.7 55.5 28.1 59.1 23.6C60.4 29.3 59.8 35.2 59.6 41C59.3 46.7 58.8 52.3 58.1 57.9C57.3 63.5 56.4 69.1 55.1 74.5C53.9 80.1 52.1 85.5 49.8 90.6C47.2 96 44.6 101.7 40.1 105.6ZM66.1 24.6C69.3 28.2 71.2 32.7 73.2 37C75.4 41.5 77.3 46.1 79.1 50.8C80.7 55.1 82.1 59.4 83.4 63.8C84.7 68.2 85.8 72.6 86.5 77.1C87.3 82.1 87.6 87.1 87.4 92.1C87.2 97 87.1 102.1 85.1 106.6C81.4 103.4 79 98.9 76.7 94.5C74.4 90.1 72.4 85.5 70.9 80.8C69.6 76.4 68.7 71.9 67.9 67.4C67.1 62.9 66.5 58.4 66 53.8C65.5 48.9 65.3 43.9 65.2 38.9C65.2 34.1 64.9 29.2 66.1 24.6ZM95.1 104.6C93 98.9 93.1 92.5 93 86.3C92.9 80 93.3 73.7 94 67.5C94.7 61.8 95.8 56.2 97.3 50.6C98.7 45.1 100.6 39.6 102.8 34.3C105.2 28.5 108.1 22.9 111.2 17.5C114.4 12.2 117.4 6.6 122.1 2.6C123.2 8.4 122.5 14.4 122.1 20.4C121.6 26.6 120.9 32.7 119.8 38.9C118.9 44.5 117.7 50.1 116.2 55.6C114.8 61.2 113 66.6 111.1 72C108.9 77.8 106.5 83.6 103.9 89.2C101.3 94.6 99 100.1 95.1 104.6ZM143.1 3.6C146.9 8.5 148.4 14.6 150.1 20.4C151.8 26.3 153 32.4 153.7 38.5C154.3 44.1 154.4 49.7 154.1 55.2C153.9 60.8 153.3 66.4 152.4 72C151.5 78 150.1 84 148.5 90C146.9 95.7 145.5 101.7 142.1 106.6C139.7 101.4 138.9 95.5 137.8 89.8C136.7 83.9 135.9 77.8 135.3 71.8C134.7 66.2 134.4 60.6 134.3 55C134.2 49.5 134.4 43.9 134.9 38.3C135.5 32.3 136.5 26.2 137.8 20.3C139.1 14.6 140.2 8.7 143.1 3.6ZM142.1 104.6C145 100.6 149.8 98.4 154.4 96.4C158.4 94.5 162.7 93.3 167.1 92.8C171.5 92.3 176 92.5 180.4 93.4C185.2 94.3 190.4 95.4 194.1 98.6C190.6 101.6 186 102.9 181.6 104.3C177.4 105.6 173.1 106.6 168.8 107.1C164.4 107.6 160 107.6 155.6 107.3C151 106.9 146.2 106.7 142.1 104.6ZM207.1 5.6C210.8 10.4 212.4 16.4 214.1 22.1C215.8 28 217.1 33.9 217.8 40C218.5 45.4 218.7 51 218.6 56.5C218.4 62.1 218 67.6 217.2 73.1C216.4 79.1 215.3 85.1 213.9 91C212.4 96.7 211.3 102.6 208.1 107.6C205.4 102.5 204.4 96.7 203.2 91.1C201.9 85.2 200.8 79.3 200.1 73.3C199.4 67.8 198.9 62.3 198.7 56.7C198.5 51.2 198.6 45.6 199 40.1C199.5 34.1 200.4 28.1 201.8 22.3C203 16.6 204.1 10.6 207.1 5.6ZM252.1 3.6C252.2 8.1 250.4 12.3 248.8 16.5C247.3 20.5 245.6 24.3 243.5 28C241.5 31.7 239.1 35.2 236.5 38.4C233.9 41.7 230.9 44.8 227.8 47.7C224.5 50.7 221.3 54 217.1 55.6C216.2 51 217.4 46.1 218.6 41.5C219.7 37.3 221.1 33.3 223.1 29.4C225 25.7 227.4 22.2 230.1 19C232.9 15.8 236.1 12.9 239.6 10.3C243.5 7.5 247.4 4.5 252.1 3.6ZM218.1 54.6C223.2 55.1 227.7 57.9 232.1 60.5C236 62.9 239.7 65.6 243.1 68.7C246.4 71.6 249.4 74.9 251.9 78.6C254.4 82.4 256.2 86.7 257.5 91.1C258.9 96.1 260.3 101.5 259.1 106.6C254.4 105.6 250.4 102.5 246.6 99.7C243 97 239.6 94 236.7 90.6C233.7 87.3 231.2 83.7 228.8 79.9C226.4 76.1 224.4 72.1 222.5 68C220.6 63.7 218.4 59.3 218.1 54.6ZM276.1 4.6C279.7 9.5 281.2 15.5 282.8 21.3C284.4 27.1 285.5 33.1 286.1 39.2C286.7 44.7 286.8 50.2 286.6 55.7C286.3 61.3 285.8 66.8 284.9 72.3C284 78.3 282.7 84.2 281.2 90.1C279.7 95.8 278.4 101.7 275.1 106.6C272.5 101.5 271.6 95.7 270.5 90C269.3 84.1 268.4 78.1 267.8 72.1C267.2 66.6 266.8 61.1 266.7 55.5C266.6 50 266.8 44.5 267.3 39C268 33 269 27 270.4 21.2C271.8 15.5 273 9.6 276.1 4.6ZM283.1 6.6C288.6 2.7 295.4 0.8 302.2 0.4C308.6 0 315.3 1.3 320.8 4.6C325.8 7.5 329.9 12 332.2 17.4C334.7 23.2 335.1 29.9 333.3 36C331.7 41.7 328.2 46.8 323.7 50.6C318.4 54.9 311.9 57.5 305.2 58.6C298.1 59.6 290.7 59.4 284.1 56.6C290 54.3 296 52.5 301.3 49.1C305.2 46.6 308.8 43.4 311.3 39.5C312.9 37 314 34.3 314.5 31.4C315 28.9 315 26.2 314.3 23.7C313.7 21.2 312.4 18.8 310.8 16.8C308.1 13.6 304.4 11.4 300.5 9.9C295 7.8 289 7.4 283.1 6.6ZM294.1 60.6C298.6 60.9 302.7 63.4 306.6 65.7C310 67.7 313.2 70.1 316.2 72.8C319 75.4 321.5 78.3 323.5 81.6C325.6 85 326.9 88.8 327.8 92.7C328.7 97.3 329.5 102.1 328.1 106.6C324 105.8 320.4 103.1 317.1 100.6C313.9 98.3 311.1 95.6 308.6 92.6C306.1 89.7 304 86.5 302.1 83.2C300.2 79.8 298.6 76.2 297.2 72.6C295.7 68.7 294 64.8 294.1 60.6ZM335.1 86.6C338.2 87.4 340.6 89.9 342.6 92.4C344.3 94.4 345.7 96.7 345.9 99.3C346.3 102.7 344.7 106.3 342.1 108.6C338.7 108.2 335.4 106.2 333.6 103.2C332.4 100.9 332.2 98.2 332.4 95.7C332.6 92.5 333.1 89.1 335.1 86.6ZM404.3 17.6C400.3 15.4 396.3 13.1 391.8 12.3C388.6 11.7 385 11.7 382.1 13.3C380.8 14 379.6 15.1 379.1 16.5C378.7 17.4 378.7 18.5 378.8 19.6C379 21.5 379.6 23.5 380.2 25.3C381.1 27.9 382.3 30.3 383.5 32.7C385.1 35.8 386.8 38.8 388.5 41.8C390.9 46 393.3 50.1 395.5 54.4C397.5 58.1 399.3 62 400.8 65.9C402.4 69.8 403.6 73.9 404.2 78.1C404.9 83 404.7 88.1 403.2 92.8C401.9 96.7 399.6 100.3 396.4 103C393.3 105.6 389.3 107.2 385.2 107.6C379.9 108.1 374.5 106.7 369.9 104C365.2 101.3 361.3 97.2 358.3 92.6C362.6 95.1 367.1 97.6 372 98.5C375.6 99.1 379.5 99 382.7 97.2C384.2 96.3 385.5 95 386.2 93.4C386.8 92.1 387 90.6 386.9 89.2C386.9 86.7 386.3 84.3 385.5 82C384.6 79.2 383.4 76.6 382.1 73.9C380.5 70.7 378.8 67.6 377 64.5C374.7 60.3 372.3 56.2 370 52C368.1 48.4 366.3 44.7 364.8 40.9C363.4 37.2 362.2 33.4 361.6 29.5C360.9 24.8 361.1 20 362.6 15.6C363.9 11.9 366.3 8.6 369.4 6.3C372.5 4 376.3 2.8 380.1 2.7C385.1 2.6 390 4.2 394.1 6.8C398.4 9.5 401.7 13.3 404.3 17.6ZM428.3 4.6C431.5 9.6 432.7 15.4 434.2 21.1C435.6 26.9 436.8 32.9 437.4 38.9C438.1 44.4 438.3 49.9 438.2 55.5C438.2 61 437.9 66.5 437.3 72.1C436.8 78.1 435.9 84 434.8 90C433.7 95.6 432.9 101.5 430.3 106.6C427 101.7 425.7 95.8 424.1 90.2C422.5 84.3 421.2 78.4 420.2 72.4C419.3 66.9 418.7 61.4 418.4 55.8C418.1 50.3 418.1 44.8 418.6 39.3C419.2 33.2 420.3 27.2 421.8 21.3C423.4 15.5 424.8 9.5 428.3 4.6Z";

std::string layout(const std::string& current, const std::string& title, const std::vector<DocPage>& pages, const std::string& body) {
    const std::string asset_prefix = asset_prefix_for(current);
    std::ostringstream out;
    out << "<!doctype html>\n";
    out << "<html lang=\"en\">\n";
    out << "<head>\n";
    out << "<meta charset=\"utf-8\">\n";
    out << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    out << "<title>" << html_escape(title) << " - WalkLang</title>\n";
    out << "<link rel=\"icon\" type=\"image/svg+xml\" href=\"" << asset_prefix << "favicon.svg\">\n";
    out << "<link rel=\"stylesheet\" href=\"" << asset_prefix << "assets/site.css\">\n";
    out << "</head>\n<body>\n";
    out << "<div class=\"shell\">\n";
    out << render_sidebar(current, pages);
    out << "<main class=\"content\">\n";
    out << "<div class=\"topbar\"><a href=\"" << rel_url(current, "docs/index.html") << "\">Docs</a><a href=\""
        << rel_url(current, "docs/reference/api.html") << "\">Reference</a><a href=\"https://github.com/scwlkr/WalkLang\">GitHub</a></div>\n";
    out << "<div class=\"page\">\n";
    out << body;
    out << "</div>\n</main>\n</div>\n";
    out << "<footer class=\"studio\">\n<a class=\"studio-name\" href=\"https://wlkr.si\" aria-label=\"WLKR.SI\"><svg viewBox=\"0 0 439 109\" width=\"96\" height=\"24\" fill=\"currentColor\" aria-hidden=\"true\"><path d=\"" << studio_name
        << "\"/></svg></a>\n<p>©2026 WLKR.SI · <a href=\"https://github.com/scwlkr/WalkLang\">GitHub</a> · <a href=\"https://x.com/wlkrsi\">X</a></p>\n</footer>\n</body>\n</html>\n";
    return out.str();
}

std::string tile(const std::string& title, const std::string& body, const std::string& href) {
    return "<a class=\"tile\" href=\"" + href + "\"><h2>" + html_escape(title) + "</h2><p>" + html_escape(body) + "</p></a>";
}

std::string render_home(const std::string& current, const std::vector<DocPage>& pages) {
    const std::string install = rel_url(current, "docs/INSTALL.html");
    const std::string docs_url = rel_url(current, "docs/index.html");
    const std::string reference = rel_url(current, "docs/reference/api.html");
    std::ostringstream body;
    body << "<section class=\"hero\">\n";
    body << "<div>\n";
    body << "<h1>WalkLang Docs</h1>\n";
    body << "<p>A small compiled language with deterministic syntax, native C-backed output, project tooling, and generated API reference docs.</p>\n";
    body << "<div class=\"quick-links\">\n";
    body << "<a class=\"button\" href=\"" << docs_url << "\">Read the docs</a>\n";
    body << "<a class=\"button secondary\" href=\"" << install << "\">Install WalkLang</a>\n";
    body << "<a class=\"button secondary\" href=\"" << reference << "\">API reference</a>\n";
    body << "</div>\n</div>\n";
    body << "<div class=\"hero-visual\">\n";
    body << "<img src=\"assets/logo.svg\" alt=\"WalkLang logo\">\n";
    body << "<pre><code>walk init hello\nwalk check\nwalk build\n./build/hello</code></pre>\n";
    body << "</div>\n</section>\n";
    body << "<section class=\"grid\" aria-label=\"Documentation entry points\">\n";
    body << tile("Build", "Install the compiler, create a project, and produce a native executable.", install) << "\n";
    body << tile("Learn", "Read the stable syntax, standard library, diagnostics, and compatibility docs.", docs_url) << "\n";
    body << tile("Reference", "Browse generated API docs produced by structured comments and walk docs.", reference) << "\n";
    body << "</section>";
    return layout(current, "WalkLang Docs", pages, body.str());
}

std::string render_reference_index(const std::string& current, const std::vector<DocPage>& pages) {
    const std::string api = rel_url(current, "docs/reference/api.html");
    const std::string json = rel_url(current, "docs/reference/api.json");
    const std::string raw = rel_url(current, "docs/reference/api.md");
    std::ostringstream body;
    body << "<article class=\"doc\">\n";
    body << "<h1>Reference</h1>\n";
    body << "<p>The reference section is generated from structured comments in real WalkLang source. The Markdown and JSON outputs are committed so the hosted site and tooling consume the same API index.</p>\n";
    body << "<div class=\"grid\">\n";
    body << tile("API Reference", "Rendered generated Markdown reference.", api) << "\n";
    body << tile("docs.json", "Machine-readable symbol index from walk docs.", json) << "\n";
    body << tile("Raw Markdown", "Generated Markdown artifact.", raw) << "\n";
    body << "</div>\n</article>";
    return layout(current, "Reference", pages, body.str());
}

bool external_or_anchor(const std::string& href) {
    return starts_with(href, "http://") || starts_with(href, "https://") || starts_with(href, "mailto:") || starts_with(href, "#");
}

Result<void> validate_site_links(const std::filesystem::path& public_dir) {
    static const std::regex ref_re(R"ref((?:href|src)="([^"]+)")ref");
    std::vector<std::string> missing;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(public_dir)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".html") {
            continue;
        }
        const std::string html = read_file(entry.path());
        std::sregex_iterator it(html.begin(), html.end(), ref_re);
        std::sregex_iterator end;
        for (; it != end; ++it) {
            std::string href = (*it)[1].str();
            if (external_or_anchor(href)) {
                continue;
            }
            const std::size_t anchor = href.find('#');
            if (anchor != std::string::npos) {
                href = href.substr(0, anchor);
            }
            if (href.empty()) {
                continue;
            }
            const std::filesystem::path target = (entry.path().parent_path() / std::filesystem::path(href)).lexically_normal();
            if (!std::filesystem::exists(target)) {
                const std::filesystem::path rel = entry.path().lexically_relative(public_dir);
                missing.push_back(rel.generic_string() + " -> " + (*it)[1].str());
            }
        }
    }
    if (!missing.empty()) {
        std::sort(missing.begin(), missing.end());
        std::ostringstream out;
        for (std::size_t index = 0; index < missing.size(); ++index) {
            if (index != 0) {
                out << "; ";
            }
            out << missing[index];
        }
        return Result<void>::failure("site link check failed: " + out.str());
    }
    return Result<void>::success();
}

Result<void> hydrate_page_titles(std::vector<DocPage>& pages) {
    for (DocPage& page : pages) {
        if (!page.title.empty()) {
            continue;
        }
        page.title = markdown_title(read_file(page.source));
    }
    return Result<void>::success();
}

}  // namespace

Result<void> build_site(const std::string& docs_dir, const std::string& public_dir) {
    std::vector<DocPage> pages = site_pages();
    for (DocPage& page : pages) {
        page.source = (std::filesystem::path(docs_dir) / page.source).string();
    }
    Result<void> titles = hydrate_page_titles(pages);
    if (!titles.ok()) {
        return titles;
    }

    try {
        std::filesystem::remove_all(public_dir);
        std::filesystem::create_directories(std::filesystem::path(public_dir) / "assets");
    } catch (const std::filesystem::filesystem_error& error) {
        return Result<void>::failure(error.what());
    }

    for (const auto& copy : {
             std::pair<std::filesystem::path, std::filesystem::path>{"logo_WalkLang.svg", std::filesystem::path(public_dir) / "assets" / "logo.svg"},
             {"icon_WalkLang.svg", std::filesystem::path(public_dir) / "assets" / "icon.svg"},
             {"icon_WalkLang.svg", std::filesystem::path(public_dir) / "favicon.svg"},
             {std::filesystem::path("site") / "assets" / "site.css", std::filesystem::path(public_dir) / "assets" / "site.css"},
         }) {
        Result<void> copied = copy_asset(copy.first, copy.second);
        if (!copied.ok()) {
            return copied;
        }
    }
    for (const auto& write : {
             std::pair<std::filesystem::path, std::string>{std::filesystem::path(public_dir) / "CNAME", "walklang.wlkr.si\n"},
             {std::filesystem::path(public_dir) / ".nojekyll", ""},
         }) {
        Result<void> written = write_file(write.first, write.second);
        if (!written.ok()) {
            return written;
        }
    }

    Result<void> home = write_file(std::filesystem::path(public_dir) / "index.html", render_home("index.html", pages));
    if (!home.ok()) {
        return home;
    }
    Result<void> reference = write_file(std::filesystem::path(public_dir) / "docs" / "reference" / "index.html", render_reference_index("docs/reference/index.html", pages));
    if (!reference.ok()) {
        return reference;
    }
    for (const auto& copy : {
             std::pair<std::filesystem::path, std::filesystem::path>{std::filesystem::path(docs_dir) / "reference" / "api.md", std::filesystem::path(public_dir) / "docs" / "reference" / "api.md"},
             {std::filesystem::path(docs_dir) / "reference" / "api.json", std::filesystem::path(public_dir) / "docs" / "reference" / "api.json"},
         }) {
        Result<void> copied = copy_asset(copy.first, copy.second);
        if (!copied.ok()) {
            return copied;
        }
    }
    for (const DocPage& page : pages) {
        const std::string source = read_file(page.source);
        std::string title = page.title;
        if (title.empty()) {
            title = markdown_title(source);
        }
        Result<void> written = write_file(std::filesystem::path(public_dir) / page.output, layout(page.output, title, pages, markdown_to_html(source, page.output)));
        if (!written.ok()) {
            return written;
        }
    }
    return validate_site_links(public_dir);
}

}  // namespace walk::docs
