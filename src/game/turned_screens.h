// The screens that the levels' models have upside down, mirrored or on their side, which no one could tell on the game's
// small pictures: for each, its four vertices and the places on our picture that set it upright.
#pragma once
#include <cstdint>

namespace game::terminal_art {

struct TurnedScreen {
    const char* model;
    uint32_t vertices;  // of the model
    const char* texture;
    uint32_t corners[4];
    float uv[4][2];
};
inline constexpr TurnedScreen kTurnedScreens[] = {
    {"room_communication", 7401, "GENERIC_greenscreen", {6424, 6425, 6426, 6427}, {{0.0445f, 0.2259f}, {0.9571f, 0.2259f}, {0.0445f, 0.9975f}, {0.9571f, 1}}},
    {"room_communication", 7401, "GENERIC_greenscreen", {6420, 6421, 6422, 6423}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"room_communication", 7401, "GENERIC_turqscreen", {6488, 6489, 6490, 6491}, {{0, 0}, {1, 0}, {0, 1}, {1, 1}}},
    {"yee1", 36, "GENERIC_greenscreen", {32, 33, 34, 35}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"yee5", 34, "GENERIC_greenscreen", {30, 31, 32, 33}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"room_communication_tv", 86, "GENERIC_video", {76, 77, 78, 79}, {{1, 1}, {0, 1}, {1, 0.1929f}, {0, 0.1929f}}},
    {"room_communication_tv_damaged", 101, "GENERIC_video", {84, 85, 86, 87}, {{1, 1}, {0, 1}, {1, 0.1929f}, {0, 0.1929f}}},
    {"room_communication_equip1", 89, "GENERIC_greenscreen", {28, 29, 30, 31}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"room_communication_equip1", 89, "GENERIC_greenscreen", {24, 25, 26, 27}, {{0.963f, 0.9262f}, {0.0583f, 0.9263f}, {0.9676f, 0.2703f}, {0.0583f, 0.2704f}}},
    {"room_communication_tv3", 118, "GENERIC_video", {114, 115, 116, 117}, {{0.1177f, 1}, {0.1177f, 0.1929f}, {1, 1}, {1, 0.1929f}}},
    {"room_communication_tv3", 118, "GENERIC_video", {110, 111, 112, 113}, {{0.1177f, 1}, {0, 1}, {0.1177f, 0.1929f}, {0, 0.1929f}}},
    {"room_communication_tv3_damaged", 101, "GENERIC_video", {84, 85, 86, 87}, {{1, 1}, {0, 1}, {1, 0.1929f}, {0, 0.1929f}}},
    {"secretbunker_radio2", 287, "GENERIC_greenscreen", {279, 280, 281, 282}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"secretbunker_radio2", 287, "GENERIC_greenscreen", {275, 276, 277, 278}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"secretbunker_radio2_damaged", 309, "GENERIC_greenscreen", {57, 58, 59, 60}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"secretbunker_radio2_damaged", 309, "GENERIC_greenscreen", {53, 54, 55, 56}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"servants_q3_tvset", 127, "GENERIC_video", {85, 86, 87, 88}, {{1, 1}, {0, 1}, {1, 0.1929f}, {0, 0.1929f}}},
    {"servants_q2_bedsidetable", 255, "GENERIC_video", {221, 222, 223, 224}, {{0, 0}, {1, 0}, {0, 1}, {1, 1}}},
    {"servants_q2_stereo", 259, "GENERIC_greenscreen", {242, 243, 244, 245}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"servants_q2_tv", 155, "GENERIC_video", {86, 87, 88, 89}, {{1, 1}, {0, 1}, {1, 0.1929f}, {0, 0.1929f}}},
    {"servants_q2_tv_damaged", 174, "GENERIC_video", {77, 78, 79, 80}, {{1, 1}, {0, 1}, {1, 0.1929f}, {0, 0.1929f}}},
    {"servants_computerscreen", 58, "GLASS_crop", {0, 1, 2, 3}, {{0, 1}, {0, 0}, {1, 1}, {1, 0}}},
    {"servants_q3_tvset_damaged", 144, "GENERIC_video", {77, 78, 79, 80}, {{1, 1}, {0, 1}, {1, 0.1929f}, {0, 0.1929f}}},
    {"xxxbunkerd", 4045, "GENERIC_greenscreen", {2979, 2980, 2981, 2982}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"xxxbunkerd", 4045, "GENERIC_greenscreen", {2975, 2976, 2977, 2978}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"xxxbunkerd", 4045, "GENERIC_greenscreen", {2971, 2972, 2973, 2974}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"xxxbunkerd", 4045, "GENERIC_greenscreen", {2967, 2968, 2969, 2970}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"corridors_a_3", 1142, "GLASS_greenscreen", {963, 964, 965, 966}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"office-jk_obj15vendingmachine", 657, "GLASS_greenscreen", {296, 297, 298, 299}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"office-jk_obj16vendingmachine", 226, "GLASS_greenscreen", {193, 194, 195, 196}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"room-m-lifts_obj5_vendingmachin", 653, "GLASS_greenscreen", {296, 297, 298, 299}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"office-z_obj5vendingmachine1", 240, "GLASS_greenscreen", {207, 208, 209, 210}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"corridors_a_6_drinksmachine", 228, "GLASS_greenscreen", {195, 196, 197, 198}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"office-N-ob3drinksmachine", 242, "GLASS_greenscreen", {207, 208, 209, 210}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"room-m-lifts_obj2_photocopier", 586, "GLASS_greenscreen", {0, 1, 2, 3}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"Office-C_Obj12_photocopier", 600, "GLASS_greenscreen", {0, 1, 2, 3}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"office-z_obj6vendingmachine2", 661, "GLASS_greenscreen", {300, 301, 302, 303}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}},
    {"Office-B_obj02_desk", 408, "GLASS_greenscreen", {386, 387, 388, 389}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"Office-B_obj03_desk", 610, "GLASS_greenscreen", {602, 603, 604, 605}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"Office_D", 2144, "GLASS_greenscreen", {1782, 1783, 1784, 1785}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"Office_D", 2144, "GLASS_greenscreen", {1778, 1779, 1780, 1781}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"Office_D", 2144, "GLASS_greenscreen", {1770, 1771, 1772, 1773}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"Office_D", 2144, "GLASS_greenscreen", {1766, 1767, 1768, 1769}, {{0, 0.9982f}, {0, 0}, {1, 1}, {0.9877f, 0.0018f}}},
    {"OfficeG_obj8_computer", 242, "glass_phoenix_compscreen", {200, 201, 202, 203}, {{0.997f, 0.9986f}, {0, 1}, {1, 0}, {0.0022f, 0.0069f}}},
    {"OfficeG_obj9_computer", 240, "glass_phoenix_compscreen", {198, 199, 200, 201}, {{0.997f, 0.9986f}, {0, 1}, {1, 0}, {0.0022f, 0.0069f}}},
    {"ComputerRoom1", 1974, "ICE_screen", {1576, 1577, 1578, 1579}, {{0.9983f, 1}, {0, 0.9978f}, {1, 0.0022f}, {0.0017f, 0}}},
    {"SecurityCheckpointA15", 2054, "ICE_screen", {1908, 1909, 1910, 1911}, {{0.9983f, 1}, {0, 0.9978f}, {1, 0.0022f}, {0.0017f, 0}}},
    {"SecurityCheckpointA15", 2054, "ICE_screen", {1904, 1905, 1906, 1907}, {{0.9983f, 1}, {0, 0.9978f}, {1, 0.0022f}, {0.0017f, 0}}},
    {"SecurityCheckpointA15", 2054, "ICE_screen", {1900, 1901, 1902, 1903}, {{0.9983f, 1}, {0, 0.9978f}, {1, 0.0022f}, {0.0017f, 0}}},
    {"screenc", 310, "GENERIC_screentwo", {300, 301, 302, 303}, {{0.7323f, 0.7111f}, {0.0126f, 0.7129f}, {0.7311f, -0.0077f}, {0.0116f, -0.0053f}}},
};

}  // namespace game::terminal_art
