#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "common/menu.h"

// The OPTIONS pages a pause menu shows: the categories with rows, then a category's sections, then a section's rows,
// with the F10 panel's rows, values and wording. Each image draws them and feeds them its keys.
namespace app {

class RecompPages {
public:
    // Confirm: RESTORE DEFAULTS asks first; Extra: the lines of an image's own page; Achievements: the list, to read
    enum class Level { Categories, Sections, Rows, Confirm, Extra, Achievements };
    enum class Pressed { Nothing, Opened, Stepped, Binding, Restored, Picked, Photo, Achievements };  // Picked: an Extra line;
    // Achievements: where the image has a page for them, else they open as a level here
    struct Line {
        std::string label;
        std::string value;
    };

    void Open();  // the pause opened: the categories, no line remembered
    void Top();   // the categories, at the line they were left on
    // an image's own page, first among the categories; A picks one of its lines, picked() says which. An empty label
    // takes it away.
    void SetExtra(std::string label, std::vector<Line> lines);
    void OpenExtra();  // straight to it, at its first line; nothing without one
    int picked() const { return picked_; }
    Level level() const { return level_; }
    int line() const { return lines_[size_t(level_)]; }  // the line to select as the level shows
    std::vector<Line> Lines() const;
    std::string Description(int line) const;  // the achievement's on the line, empty off their list
    const rows::Row* RowAt(int line) const;  // null off the rows level
    // A on a line: opens a category or section, asks to restore the defaults and restores them on YES, waits for a
    // key or steps a value on
    Pressed Press(int line);
    bool Back();  // a level up; false on the categories
    bool Step(int line, int step);  // false when the line has no value
    int FirstSelectable() const;  // the first line the cursor may rest on, past Confirm's question

private:
    Pressed Answer(int line);

    Level level_ = Level::Categories;
    int category_ = 0;    // rows::Page
    size_t section_ = 0;  // its heading's index in the page
    std::array<int, 6> lines_{};  // by level
    std::string extra_label_;
    std::vector<Line> extra_lines_;
    int picked_ = -1;
};

}  // namespace app
