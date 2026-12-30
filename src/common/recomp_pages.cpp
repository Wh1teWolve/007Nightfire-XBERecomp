#include "common/recomp_pages.h"

#include "common/achievements.h"
#include "common/photo_mode.h"
#include "common/save_state.h"

#include <iterator>
#include <utility>

namespace app {

namespace {

using rows::Kind;
using rows::Row;

constexpr char kAchievements[] = "ACHIEVEMENTS";
constexpr char kPhotoMode[] = "PHOTO MODE";
// while a mission is played
constexpr const char* kStateLines[] = {"QUICK SAVE", "QUICK LOAD"};
constexpr char kLastCheckpoint[] = "LAST CHECKPOINT";  // where the mission has none of the game's own
constexpr char kRestoreDefaults[] = "RESTORE DEFAULTS";
// the question, then NO first so a second press keeps the settings
const char* const kConfirmLines[] = {"RESTORE ALL DEFAULTS?", "NO", "YES"};
constexpr int kNoLine = 1;
constexpr int kYesLine = 2;
const char* const kCategories[] = {"GAME SETTINGS", "MOUSE AND KEYBOARD", "CONTROLLER"};  // rows::Page order
constexpr int kCategoryCount = int(std::size(kCategories));

struct PageRows {
    const Row* list = nullptr;
    size_t count = 0;
};

PageRows RowsOf(int page) {
    PageRows rows;
    rows.list = rows::Page(page, &rows.count);
    return rows;
}

std::vector<int> Categories() {
    std::vector<int> pages;
    for (int page = 0; page < kCategoryCount; page++) {
        if (RowsOf(page).count) pages.push_back(page);
    }
    return pages;
}

// the headings a row follows, by their index in the page
std::vector<size_t> Sections(int page) {
    PageRows rows = RowsOf(page);
    std::vector<size_t> headings;
    for (size_t i = 0; i + 1 < rows.count; i++) {
        bool filled = rows.list[i + 1].kind != Kind::Heading;
        if (rows.list[i].kind == Kind::Heading && filled) headings.push_back(i);
    }
    return headings;
}

// the rows after a heading, up to the next
std::vector<const Row*> SectionRows(int page, size_t heading) {
    PageRows rows = RowsOf(page);
    std::vector<const Row*> out;
    for (size_t i = heading + 1; i < rows.count; i++) {
        if (rows.list[i].kind == Kind::Heading) break;
        out.push_back(&rows.list[i]);
    }
    return out;
}

}  // namespace

void RecompPages::Open() {
    level_ = Level::Categories;
    lines_ = {};
}

void RecompPages::Top() { level_ = Level::Categories; }

void RecompPages::SetExtra(std::string label, std::vector<Line> lines) {
    bool had = !extra_label_.empty();
    extra_label_ = std::move(label);
    extra_lines_ = std::move(lines);
    bool has = !extra_label_.empty();
    if (level_ == Level::Extra && !has) level_ = Level::Categories;
    if (had != has) lines_[size_t(Level::Categories)] = 0;  // the categories moved a line
}

void RecompPages::OpenExtra() {
    if (extra_label_.empty()) return;
    lines_[size_t(Level::Categories)] = 0;
    lines_[size_t(Level::Extra)] = 0;
    level_ = Level::Extra;
}

std::vector<RecompPages::Line> RecompPages::Lines() const {
    std::vector<Line> lines;
    if (level_ == Level::Categories) {
        if (!extra_label_.empty()) lines.push_back({extra_label_, {}});
        if (game::CanSave()) {
            for (const char* line : kStateLines) lines.push_back({line, {}});
            if (game::HasCheckpoint()) lines.push_back({kLastCheckpoint, {}});
        }
        for (int page : Categories()) lines.push_back({kCategories[page], {}});
        if (game::HasPhotoMode()) lines.push_back({kPhotoMode, {}});
        lines.push_back({kAchievements, {}});
        lines.push_back({kRestoreDefaults, {}});
    } else if (level_ == Level::Sections) {
        PageRows rows = RowsOf(category_);
        for (size_t heading : Sections(category_)) lines.push_back({rows.list[heading].label, {}});
    } else if (level_ == Level::Confirm) {
        for (const char* line : kConfirmLines) lines.push_back({line, {}});
    } else if (level_ == Level::Extra) {
        lines = extra_lines_;
    } else if (level_ == Level::Achievements) {
        for (const game::Achievement& a : game::Achievements()) lines.push_back({a.title, a.state});
    } else {
        for (const Row* row : SectionRows(category_, section_)) lines.push_back({row->label, rows::Value(*row)});
    }
    return lines;
}

std::string RecompPages::Description(int line) const {
    if (level_ != Level::Achievements || line < 0) return {};
    std::vector<game::Achievement> list = game::Achievements();
    if (line >= int(list.size())) return {};
    const game::Achievement& a = list[size_t(line)];
    return a.description + " (" + std::to_string(a.points) + " points)";
}

const rows::Row* RecompPages::RowAt(int line) const {
    if (level_ != Level::Rows || line < 0) return nullptr;
    std::vector<const Row*> rows = SectionRows(category_, section_);
    return line < int(rows.size()) ? rows[size_t(line)] : nullptr;
}

RecompPages::Pressed RecompPages::Press(int line) {
    if (level_ == Level::Confirm) return Answer(line);
    if (level_ == Level::Extra) {
        if (line < 0 || line >= int(extra_lines_.size())) return Pressed::Nothing;
        lines_[size_t(Level::Extra)] = line;
        picked_ = line;
        return Pressed::Picked;
    }
    if (level_ == Level::Achievements) return Pressed::Nothing;
    if (level_ == Level::Rows) {
        const Row* row = RowAt(line);
        if (!row) return Pressed::Nothing;
        if (row->kind == Kind::Bind || row->kind == Kind::PadBind) {
            rows::Bind(*row);
            return Pressed::Binding;
        }
        rows::Value(*row, 1);
        return Pressed::Stepped;
    }
    if (level_ == Level::Sections) {
        std::vector<size_t> headings = Sections(category_);
        if (line < 0 || line >= int(headings.size())) return Pressed::Nothing;
        lines_[size_t(Level::Sections)] = line;
        lines_[size_t(Level::Rows)] = 0;
        section_ = headings[size_t(line)];
        level_ = Level::Rows;
        return Pressed::Opened;
    }
    if (line < 0) return Pressed::Nothing;
    lines_[size_t(Level::Categories)] = line;
    if (!extra_label_.empty()) {
        if (line == 0) {
            lines_[size_t(Level::Extra)] = 0;
            level_ = Level::Extra;
            return Pressed::Opened;
        }
        line--;
    }
    if (game::CanSave()) {
        if (line == 0) game::RequestSave();
        if (line == 1) game::RequestLoad();
        line -= int(std::size(kStateLines));
        if (line < 0) return Pressed::Nothing;
        if (game::HasCheckpoint() && line-- == 0) {
            game::RequestLastCheckpoint();
            return Pressed::Nothing;
        }
    }
    std::vector<int> pages = Categories();
    if (line < int(pages.size())) {
        lines_[size_t(Level::Sections)] = 0;
        category_ = pages[size_t(line)];
        level_ = Level::Sections;
        return Pressed::Opened;
    }
    line -= int(pages.size());
    if (game::HasPhotoMode() && line-- == 0) return Pressed::Photo;
    if (line == 0) {
        if (game::HasAchievementsScreen()) return Pressed::Achievements;
        lines_[size_t(Level::Achievements)] = 0;
        level_ = Level::Achievements;
        return Pressed::Opened;
    }
    if (line > 1) return Pressed::Nothing;
    lines_[size_t(Level::Confirm)] = kNoLine;
    level_ = Level::Confirm;
    return Pressed::Opened;
}

RecompPages::Pressed RecompPages::Answer(int line) {
    if (line < kNoLine) return Pressed::Nothing;
    level_ = Level::Categories;
    if (line != kYesLine) return Pressed::Opened;
    for (int page : Categories()) rows::Defaults(page);
    return Pressed::Restored;
}

int RecompPages::FirstSelectable() const { return level_ == Level::Confirm ? kNoLine : 0; }

bool RecompPages::Back() {
    if (level_ == Level::Categories) return false;
    level_ = level_ == Level::Rows ? Level::Sections : Level::Categories;
    return true;
}

bool RecompPages::Step(int line, int step) {
    const Row* row = RowAt(line);
    if (!row || row->kind != Kind::Value) return false;
    rows::Value(*row, step);
    return true;
}

}  // namespace app
