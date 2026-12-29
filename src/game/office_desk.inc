// The desks with a computer of the offices, read off the levels' files: where the level's monitor, keyboard and mouse stand
// (their turn, x and z; the mouse by its tail), how high the desk is and the monitor stands, and which corners of the mesh
// are what we have our own for: all but the screens and the shadows.
constexpr Run kGone0[] = {{0, 229}, {233, 281}};
constexpr Run kGone1[] = {{0, 216}, {224, 248}};
constexpr Run kGone2[] = {{0, 228}, {236, 244}};
constexpr Run kGone3[] = {{0, 198}, {202, 238}};
constexpr Run kGone4[] = {{0, 232}, {240, 246}};
constexpr Run kGone5[] = {{0, 218}, {222, 297}};
constexpr Run kGone6[] = {{0, 210}, {214, 254}};
constexpr Run kGone7[] = {{0, 240}, {248, 254}};
constexpr Run kGone8[] = {{0, 198}, {202, 240}};
constexpr Run kGone9[] = {{0, 198}, {202, 244}};
constexpr Run kGone10[] = {{0, 252}, {256, 312}};
constexpr Run kGone11[] = {{0, 212}, {216, 255}};
constexpr Run kGone12[] = {{0, 210}, {214, 256}};
constexpr Run kGone13[] = {{0, 228}, {232, 240}};
constexpr Run kGone14[] = {{0, 196}, {200, 238}};
constexpr Run kGone15[] = {{0, 218}, {226, 250}};
constexpr Run kGone16[] = {{0, 200}, {204, 242}};
constexpr Run kGone17[] = {{0, 257}, {263, 301}};
constexpr Run kGone18[] = {{0, 307}};
constexpr Run kGone19[] = {{0, 257}, {261, 299}};
constexpr Run kGone20[] = {{0, 232}, {238, 244}};
constexpr Run kGone21[] = {{0, 210}, {216, 240}};
constexpr size_t kPlaces = 42;  // the desks of a level: one of the same name has the same place in both
constexpr Desk kDesks[] = {
    {kNightShift, "office-A-obj_03_Computer", 281, 7, 0, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-0.00049f, -36.5302f, 22.9204f}, {-0.00049f, -36.5302f, 22.9204f}, {0.06883f, -36.0670f, 23.1062f}, kGone0},
    {kNightShift, "office-A-obj_10_computer", 248, 8, 1, kGrey, 0, 0.8730f, 0.8682f, 1, {1, 1}, {-0.00049f, -31.9898f, 22.9232f}, {-0.00049f, -31.9901f, 22.9066f}, {0.06882f, -31.5078f, 23.0923f}, kGone1},
    {kNightShift, "office-A-obj_14_computer", 244, 7, 2, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-1.57129f, -34.5256f, 29.1046f}, {-1.57129f, -34.5256f, 29.1046f}, {-1.50198f, -34.7113f, 29.5678f}, kGone2},
    {kNightShift, "office-A-obj_26_computer", 248, 8, 3, kGrey, 0, 0.8730f, 0.8682f, 1, {1, 1}, {3.14110f, -32.0331f, 31.2457f}, {3.14110f, -32.0328f, 31.2624f}, {-3.07277f, -32.5151f, 31.0766f}, kGone1},
    {kNightShift, "office-A-obj_27_computer", 248, 8, 4, kDark, 0, 0.8730f, 0.8682f, 1, {1, 1}, {1.57031f, -33.9982f, 29.1206f}, {1.57030f, -34.0148f, 29.1209f}, {1.63961f, -33.8291f, 28.6387f}, kGone1},
    {kNightShift, "Office-I_obj12computer", 238, 7, 5, kDark, 1, 0.8730f, 0.8740f, 1, {1, 1}, {2.30334f, -44.6273f, 1.3046f}, {2.30334f, -44.6273f, 1.3046f}, {2.37266f, -44.7993f, 0.8361f}, kGone3},
    {kNightShift, "Office-I_obj15_computer", 238, 7, 6, kGrey, 1, 0.8730f, 0.8740f, 1, {1, 1}, {3.14110f, -39.5847f, 2.0129f}, {3.14110f, -39.5847f, 2.0129f}, {-3.07277f, -40.0479f, 1.8271f}, kGone3},
    {kNightShift, "Office-I_obj17_computer", 246, 8, 7, kGrey, 1, 0.8730f, 0.8682f, 1, {1, 1}, {-1.57129f, -37.5951f, -0.3855f}, {-1.57129f, -37.6032f, -0.3965f}, {-1.50198f, -37.7889f, 0.0667f}, kGone4},
    {kNightShift, "Office-I_obj2_phone", 246, 8, 8, kDark, 1, 0.8730f, 0.8682f, 1, {1, 1}, {-0.00049f, -39.5893f, -4.5591f}, {-0.00049f, -39.6003f, -4.5510f}, {0.06882f, -39.1371f, -4.3653f}, kGone4},
    {kNightShift, "Office-I_obj23comp", 246, 8, 9, kGrey, 1, 0.8730f, 0.8682f, 1, {1, 1}, {1.57031f, -37.0548f, -0.3394f}, {1.57030f, -37.0467f, -0.3283f}, {1.63962f, -36.8610f, -0.7915f}, kGone4},
    {kNightShift, "Office-I_obj24comp", 297, 11, 10, kDark, 1, 0.8730f, 0.8740f, 1, {1, 1}, {3.14110f, -35.0209f, 1.9536f}, {3.14110f, -35.0209f, 1.9536f}, {-3.07277f, -35.4841f, 1.7679f}, kGone5},
    {kNightShift, "Office-I_obj38comp", 254, 8, 11, kDark, 1, 0.8730f, 0.8740f, 1, {1, 1}, {-0.34956f, -34.8806f, -12.3929f}, {-0.34956f, -34.8806f, -12.3929f}, {-0.28025f, -34.5089f, -12.0599f}, kGone6},
    {kNightShift, "Office-I_obj3computer", 238, 7, 12, kGrey, 1, 0.8730f, 0.8740f, 1, {1, 1}, {-0.00049f, -35.0162f, -4.5510f}, {-0.00049f, -35.0162f, -4.5510f}, {0.06882f, -34.5530f, -4.3653f}, kGone3},
    {kNightShift, "Office-I_obj5comp", 254, 9, 13, kDark, 1, 0.8730f, 0.8682f, 1, {1, 1}, {-3.14111f, -37.2677f, -7.8998f}, {3.14110f, -37.2448f, -7.9435f}, {-3.07277f, -37.7080f, -8.1292f}, kGone7},
    {kNightShift, "Office-I_obj7_comp", 254, 8, 14, kGrey, 1, 0.8730f, 0.8740f, 1, {1, 1}, {3.14110f, -35.0441f, -7.9655f}, {3.14110f, -35.0441f, -7.9655f}, {-3.07277f, -35.5073f, -8.1513f}, kGone6},
    {kNightShift, "office-jk_obj47computer", 240, 7, 15, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {0.29621f, -21.0177f, -30.2254f}, {0.29621f, -21.0177f, -30.2254f}, {0.36552f, -20.5205f, -30.1833f}, kGone8},
    {kNightShift, "office-jk_obj48computer", 240, 7, 16, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-2.84538f, -21.1523f, -30.6758f}, {-2.84538f, -21.1523f, -30.6758f}, {-2.77607f, -21.6496f, -30.7180f}, kGone8},
    {kNightShift, "office-jk_obj49computer", 244, 8, 17, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-1.25713f, -18.4920f, -28.8251f}, {-1.25713f, -18.4920f, -28.8251f}, {-1.18781f, -18.5254f, -28.3271f}, kGone8},
    {kNightShift, "office-jk_obj51comp", 240, 7, 18, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {0.29621f, -16.7412f, -31.5375f}, {0.29621f, -16.7412f, -31.5375f}, {0.36552f, -16.2439f, -31.4953f}, kGone8},
    {kNightShift, "office-jk_obj7comp", 240, 7, 19, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-1.25713f, -19.8491f, -33.2288f}, {-1.25713f, -19.8491f, -33.2288f}, {-1.18782f, -19.8826f, -32.7309f}, kGone8},
    {kNightShift, "office-jk_obj8comp", 244, 7, 20, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {1.88446f, -19.4012f, -33.3713f}, {1.88446f, -19.4012f, -33.3713f}, {1.95378f, -19.3677f, -33.8692f}, kGone9},
    {kNightShift, "office-N-ob17computer", 312, 9, 21, kDark, 2, 0.8627f, 0.9121f, 0.8547f, {0.7800f, 0.6954f}, {2.33824f, -6.4502f, 7.8587f}, {2.33825f, -6.4899f, 7.9190f}, {2.40756f, -6.6621f, 7.5123f}, kGone10},
    {kNightShift, "Office-B_obj8_computer", 255, 9, 22, kGrey, 0, 0.8446f, 0.8425f, 1, {1, 1}, {0.43584f, -16.0609f, -12.3027f}, {0.43584f, -16.0609f, -12.3027f}, {0.50515f, -15.5626f, -12.3301f}, kGone11},
    {kNightShift, "OfficeG_obj10_computer", 256, 8, 23, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {3.14110f, -28.9101f, 8.6027f}, {3.14110f, -28.9101f, 8.6027f}, {-3.07277f, -29.3733f, 8.4170f}, kGone12},
    {kNightShift, "OfficeG_obj11_computer", 240, 7, 24, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {1.57030f, -30.9295f, 6.4797f}, {1.57030f, -30.9295f, 6.4797f}, {1.63962f, -30.7438f, 6.0165f}, kGone13},
    {kNightShift, "OfficeG_obj12_computer", 240, 7, 25, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-1.57129f, -31.3570f, 6.4722f}, {-1.57129f, -31.3570f, 6.4722f}, {-1.50198f, -31.5428f, 6.9354f}, kGone8},
    {kNightShift, "OfficeG_obj13_computer", 238, 7, 26, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {3.14110f, -33.3935f, 8.5752f}, {3.14110f, -33.3935f, 8.5752f}, {-3.07278f, -33.8567f, 8.3894f}, kGone14},
    {kNightShift, "OfficeG_obj14_computer", 250, 8, 27, kDark, 0, 0.8730f, 0.8682f, 1, {1, 1}, {-0.00049f, -33.4880f, 9.0797f}, {-0.00049f, -33.4883f, 9.0630f}, {0.06881f, -33.0060f, 9.2488f}, kGone15},
    {kNightShift, "OfficeG_obj7_computer", 240, 7, 28, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-1.57129f, -31.3548f, 11.1040f}, {-1.57129f, -31.3548f, 11.1040f}, {-1.50198f, -31.5405f, 11.5672f}, kGone8},
    {kNightShift, "OfficeG_obj8_computer", 242, 7, 29, kGrey, 3, 0.8730f, 0.8740f, 1, {1, 1}, {1.57129f, -30.9260f, 11.1040f}, {1.57030f, -30.9260f, 11.1134f}, {1.50198f, -30.7403f, 11.5672f}, kGone16},
    {kNightShift, "OfficeG_obj9_computer", 240, 7, 30, kDark, 3, 0.8730f, 0.8740f, 1, {1, 1}, {0.00049f, -28.9101f, 9.0704f}, {-0.00049f, -28.9196f, 9.0704f}, {-0.06882f, -29.3733f, 9.2561f}, kGone8},
    {kNightShift, "office-A-obj_24_computer", 307, 9, 31, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {1.57031f, -33.9568f, 25.1008f}, {1.57030f, -33.9568f, 25.1008f}, {1.63961f, -33.7710f, 24.6376f}, kGone17},
    {kNightShift, "screenflash6", 307, 8, 32, kGrey, 4, 0.8627f, 0.9121f, 0.8547f, {0.7800f, 0.6954f}, {-2.33824f, 5.7912f, 7.8345f}, {-2.33923f, 5.8366f, 7.8888f}, {-2.40756f, 6.0032f, 7.4879f}, kGone18},
    {kPhoenixFire, "office-A-obj_03_Computer", 281, 7, 0, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-0.00049f, -36.5302f, 22.9204f}, {-0.00049f, -36.5302f, 22.9204f}, {0.06883f, -36.0670f, 23.1062f}, kGone0},
    {kPhoenixFire, "office-A-obj_10_computer", 248, 8, 1, kGrey, 0, 0.8730f, 0.8682f, 1, {1, 1}, {-0.00049f, -31.9898f, 22.9232f}, {-0.00049f, -31.9901f, 22.9066f}, {0.06882f, -31.5078f, 23.0923f}, kGone1},
    {kPhoenixFire, "office-A-obj_14_computer", 244, 7, 2, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-1.57129f, -34.5256f, 29.1046f}, {-1.57129f, -34.5256f, 29.1046f}, {-1.50198f, -34.7113f, 29.5678f}, kGone2},
    {kPhoenixFire, "office-A-obj_24_computer", 299, 8, 31, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {1.57031f, -33.9568f, 25.1008f}, {1.57030f, -33.9568f, 25.1008f}, {1.63961f, -33.7710f, 24.6376f}, kGone19},
    {kPhoenixFire, "office-A-obj_26_computer", 248, 8, 3, kGrey, 0, 0.8730f, 0.8682f, 1, {1, 1}, {3.14110f, -32.0331f, 31.2457f}, {3.14110f, -32.0328f, 31.2624f}, {-3.07277f, -32.5151f, 31.0766f}, kGone1},
    {kPhoenixFire, "office-A-obj_27_computer", 248, 8, 4, kDark, 0, 0.8730f, 0.8682f, 1, {1, 1}, {1.57031f, -33.9982f, 29.1206f}, {1.57030f, -34.0148f, 29.1209f}, {1.63961f, -33.8291f, 28.6387f}, kGone1},
    {kPhoenixFire, "Office-I_obj12computer", 238, 7, 5, kDark, 1, 0.8730f, 0.8740f, 1, {1, 1}, {2.30334f, -44.6273f, 1.3046f}, {2.30334f, -44.6273f, 1.3046f}, {2.37266f, -44.7993f, 0.8361f}, kGone3},
    {kPhoenixFire, "Office-I_obj15_computer", 238, 7, 6, kGrey, 1, 0.8730f, 0.8740f, 1, {1, 1}, {3.14110f, -39.5847f, 2.0129f}, {3.14110f, -39.5847f, 2.0129f}, {-3.07277f, -40.0479f, 1.8271f}, kGone3},
    {kPhoenixFire, "Office-I_obj17_computer", 244, 8, 7, kGrey, 1, 0.8730f, 0.8682f, 1, {1, 1}, {-1.57129f, -37.5951f, -0.3855f}, {-1.57129f, -37.6032f, -0.3965f}, {-1.50198f, -37.7889f, 0.0667f}, kGone20},
    {kPhoenixFire, "Office-I_obj2_phone", 246, 8, 8, kDark, 1, 0.8730f, 0.8682f, 1, {1, 1}, {-0.00049f, -39.5893f, -4.5591f}, {-0.00049f, -39.6003f, -4.5510f}, {0.06882f, -39.1371f, -4.3653f}, kGone4},
    {kPhoenixFire, "Office-I_obj23comp", 246, 8, 9, kGrey, 1, 0.8730f, 0.8682f, 1, {1, 1}, {1.57031f, -37.0548f, -0.3394f}, {1.57030f, -37.0467f, -0.3283f}, {1.63962f, -36.8610f, -0.7915f}, kGone4},
    {kPhoenixFire, "Office-I_obj24comp", 297, 11, 10, kDark, 1, 0.8730f, 0.8740f, 1, {1, 1}, {3.14110f, -35.0209f, 1.9536f}, {3.14110f, -35.0209f, 1.9536f}, {-3.07277f, -35.4841f, 1.7679f}, kGone5},
    {kPhoenixFire, "Office-I_obj38comp", 254, 8, 11, kDark, 1, 0.8730f, 0.8740f, 1, {1, 1}, {-0.34956f, -34.8806f, -12.3929f}, {-0.34956f, -34.8806f, -12.3929f}, {-0.28025f, -34.5089f, -12.0599f}, kGone6},
    {kPhoenixFire, "Office-I_obj5comp", 254, 8, 13, kDark, 1, 0.8730f, 0.8682f, 1, {1, 1}, {-3.14111f, -37.2677f, -7.8998f}, {3.14110f, -37.2448f, -7.9435f}, {-3.07277f, -37.7080f, -8.1292f}, kGone7},
    {kPhoenixFire, "Office-I_obj7_comp", 254, 8, 14, kGrey, 1, 0.8730f, 0.8740f, 1, {1, 1}, {3.14110f, -35.0441f, -7.9655f}, {3.14110f, -35.0441f, -7.9655f}, {-3.07277f, -35.5073f, -8.1513f}, kGone6},
    {kPhoenixFire, "office-jk_obj47computer", 240, 7, 15, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {0.29621f, -21.0177f, -30.2254f}, {0.29621f, -21.0177f, -30.2254f}, {0.36552f, -20.5205f, -30.1833f}, kGone8},
    {kPhoenixFire, "office-jk_obj48computer", 240, 7, 16, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-2.84538f, -21.1523f, -30.6758f}, {-2.84538f, -21.1523f, -30.6758f}, {-2.77607f, -21.6496f, -30.7180f}, kGone8},
    {kPhoenixFire, "office-jk_obj49computer", 244, 8, 17, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-1.25713f, -18.4920f, -28.8251f}, {-1.25713f, -18.4920f, -28.8251f}, {-1.18781f, -18.5254f, -28.3271f}, kGone8},
    {kPhoenixFire, "office-jk_obj51comp", 240, 7, 18, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {0.29621f, -16.7412f, -31.5375f}, {0.29621f, -16.7412f, -31.5375f}, {0.36552f, -16.2439f, -31.4953f}, kGone8},
    {kPhoenixFire, "office-jk_obj7comp", 240, 7, 19, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-1.25713f, -19.8491f, -33.2288f}, {-1.25713f, -19.8491f, -33.2288f}, {-1.18782f, -19.8826f, -32.7309f}, kGone8},
    {kPhoenixFire, "office-jk_obj9comp", 244, 7, 33, kDark, 0, 0.8730f, 0.8740f, 1, {1, 1}, {-2.84538f, -16.8758f, -31.9879f}, {-2.84538f, -16.8758f, -31.9879f}, {-2.77608f, -17.3730f, -32.0300f}, kGone9},
    {kPhoenixFire, "office-N-ob17computer", 312, 9, 21, kDark, 2, 0.8627f, 0.9121f, 0.8547f, {0.7800f, 0.6954f}, {2.33824f, -6.4502f, 7.8587f}, {2.33825f, -6.4899f, 7.9190f}, {2.40756f, -6.6621f, 7.5123f}, kGone10},
    {kPhoenixFire, "office-jk_obj8comp", 244, 7, 20, kGrey, 0, 0.8730f, 0.8740f, 1, {1, 1}, {1.88446f, -19.4012f, -33.3713f}, {1.88446f, -19.4012f, -33.3713f}, {1.95378f, -19.3677f, -33.8692f}, kGone9},
    {kPhoenixFire, "screenflash3", 307, 8, 32, kGrey, 4, 0.8627f, 0.9121f, 0.8547f, {0.7800f, 0.6954f}, {-2.33824f, 5.7912f, 7.8345f}, {-2.33923f, 5.8366f, 7.8888f}, {-2.40756f, 6.0032f, 7.4879f}, kGone18},
    // the security desk in the lobby, whose monitors show the lasers and the lifts: a mesh for each thing on them
    {kLobby, "OBJECT_Srceen", 240, 7, 34, kDark, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -19.4820f, 24.9185f}, {0, -19.4990f, 24.9000f}, {}, kGone21, false},
    {kLobby, "SCRIPTPLAYER_Elevators", 252, 9, 35, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -18.0720f, 24.9185f}, {0, -18.0895f, 24.9000f}, {}, kGone21, false},
    {kLobby, "SCRIPTPLAYER_Lasers", 252, 9, 36, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -20.8285f, 24.9185f}, {0, -20.8455f, 24.9000f}, {}, kGone21, false},
    {kLobby, "SCRIPT_Elevators_OFF", 252, 9, 37, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -18.0720f, 24.9185f}, {0, -18.0895f, 24.9000f}, {}, kGone21, false},
    {kLobby, "SCRIPT_Elevators_ON", 252, 9, 38, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -18.0720f, 24.9185f}, {0, -18.0895f, 24.9000f}, {}, kGone21, false},
    {kLobby, "SCRIPT_Lasers_OFF", 252, 9, 39, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -20.8285f, 24.9185f}, {0, -20.8455f, 24.9000f}, {}, kGone21, false},
    {kLobby, "SCRIPT_Lasers_ON", 252, 9, 40, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -20.8285f, 24.9185f}, {0, -20.8455f, 24.9000f}, {}, kGone21, false},
    {kLobby, "SCRIPT_Lasers_AMBER", 252, 9, 41, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -20.8285f, 24.9185f}, {0, -20.8455f, 24.9000f}, {}, kGone21, false},
    {kLobbyFire, "OBJECT_Cameras", 258, 10, 34, kDark, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -19.4820f, 24.9185f}, {0, -19.4990f, 24.9000f}, {}, kGone21, false},
    {kLobbyFire, "SCRIPTPLAYER_Elevators", 252, 9, 35, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -18.0720f, 24.9185f}, {0, -18.0895f, 24.9000f}, {}, kGone21, false},
    {kLobbyFire, "SCRIPT_SHUTTER_CLOSE", 252, 9, 37, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -18.0720f, 24.9185f}, {0, -18.0895f, 24.9000f}, {}, kGone21, false},
    {kLobbyFire, "SCRIPT_SHUTTER_OPEN", 252, 9, 38, kGrey, 0, -368.5350f, -368.5355f, 0.8560f, {0.9493f, 0.9493f}, {0, -18.0720f, 24.9185f}, {0, -18.0895f, 24.9000f}, {}, kGone21, false},
};
