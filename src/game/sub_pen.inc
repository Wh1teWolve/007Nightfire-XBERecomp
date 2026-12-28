// made by tools/sub_pen_consoles/make_consoles.py: the runs of corners that are gone, the first corners of the screens'
// quads, and each console: its name and size, its first part, how many (each near, then far)
constexpr Run kGone0[] = {{0, 456}, {488, 520}};
constexpr uint16_t kQuads0[] = {456, 460, 464, 468, 472, 476, 480, 484};
constexpr Run kGone1[] = {{0, 590}, {626, 684}};
constexpr uint16_t kQuads1[] = {590, 594, 598, 602, 606, 610, 614, 618, 622};
constexpr Run kGone2[] = {{0, 165}, {173, 187}, {191, 199}};
constexpr uint16_t kQuads2[] = {165, 169, 187};
constexpr Run kGone3[] = {{0, 149}, {153, 167}, {175, 183}};
constexpr uint16_t kQuads3[] = {149, 167, 171};
constexpr Run kGone4[] = {{0, 463}, {495, 527}};
constexpr uint16_t kQuads4[] = {463, 467, 471, 475, 479, 483, 487, 491};
constexpr Run kGone5[] = {{0, 590}, {618, 676}};
constexpr uint16_t kQuads5[] = {590, 594, 598, 602, 606, 610, 614, 676, 680};
constexpr Run kGone6[] = {{0, 165}, {177, 199}};
constexpr uint16_t kQuads6[] = {165, 169, 173};
constexpr Run kGone7[] = {{0, 175}, {183, 187}};
constexpr uint16_t kQuads7[] = {175, 179, 187};
constexpr Own kOwn[] = {
    {"b4comdesk2", 520, 6, 0, 6, kGone0, kQuads0},
    {"b4comdesk3", 684, 8, 12, 5, kGone1, kQuads1},
    {"b4comdesk", 199, 7, 22, 2, kGone2, kQuads2},
    {"b4comdesk1", 183, 7, 26, 2, kGone3, kQuads3},
    {"Clongsilverpanel1", 527, 6, 30, 6, kGone4, kQuads4},
    {"Clongsilverpanel", 684, 8, 42, 5, kGone5, kQuads5},
    {"Csilverpanel", 199, 6, 52, 2, kGone6, kQuads6},
    {"Csilverpanel2", 191, 7, 56, 2, kGone7, kQuads7},
};
constexpr size_t kParts = 60;
