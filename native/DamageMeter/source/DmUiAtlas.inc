// 自备图集的布局。像素位置与下方枚举一一对应。
inline constexpr float kUiAtlasW=2048.0f, kUiAtlasH=1024.0f;
enum class Spr : int {
    Banner,
    RowPlate,
    RowFill,
    RowFrame,
    Line,
    TitleGlow,
    Frame9,
    CellFrame,
    Diamond,
    DiamondGlow,
    Chevron,
    EquipMark,
    GoldLine,
    Gauge,
    GaugeBg,
    Motif,
    Strip,
    Flash,
    KeyF7,
    KeyF8,
    KeyF9,
    KeyF10,
    KeyF12,
    KeyEsc,
    KeyEnter,
    KeyUp,
    KeyDown,
    KeyLeft,
    KeyRight,
    KeyQ,
    KeyE,
    MouseLeft,
    MouseWheel,
    BurstRing,
    BurstDiamond,
    Hero0,
    Hero1,
    Hero2,
    Hero3,
    Hero4,
    Hero5,
    Hero6,
    Hero7,
    Hero8,
    Hero9,
    Count
};
// 图集里的位置（像素）与游戏原尺寸（4K 像素）。
struct SprInfo { float x,y,w,h, srcW,srcH; };
inline constexpr SprInfo kSprites[int(Spr::Count)]={
    {978,589,634,61,1268,122},  // Banner MENU_FE_bg_00
    {750,505,440,70,440,70},  // RowPlate MENU_In_bg_31
    {1194,505,452,70,904,140},  // RowFill MENU_In_Cursor_19
    {544,2,904,140,904,140},  // RowFrame MENU_In_Cursor_03
    {2,693,1220,8,1220,8},  // Line MENU_In_Line_00
    {794,373,478,112,956,224},  // TitleGlow MENU_In_Title_00
    {2,2,367,367,734,734},  // Frame9 MENU_In_bg_17
    {1276,373,110,110,110,110},  // CellFrame MENU_In_bg_23
    {1658,589,46,46,46,46},  // Diamond MENU_In_Circle_00
    {1826,373,80,80,80,80},  // DiamondGlow MENU_In_Circle_01
    {1616,589,38,52,38,52},  // Chevron MENU_In_Arrow_04
    {1708,589,40,42,40,42},  // EquipMark MENU_EquMark
    {2,659,444,30,888,60},  // GoldLine MENU_In_bg_30
    {450,659,410,26,820,26},  // Gauge MENU_FE_Gauge_06
    {864,659,410,26,820,26},  // GaugeBg MENU_FE_Gauge_07
    {1598,373,224,83,448,166},  // Motif MENU_FE_LevelMotif_00
    {2,505,744,80,744,80},  // Strip MENU_FE_Panel_03
    {1390,373,100,100,100,100},  // Flash MENU_In_Check_00
    {1650,505,100,66,100,66},  // KeyF7 KG_Key_F7
    {1754,505,100,66,100,66},  // KeyF8 KG_Key_F8
    {1858,505,100,66,100,66},  // KeyF9 KG_Key_F9
    {2,589,100,66,100,66},  // KeyF10 KG_Key_F10
    {106,589,100,66,100,66},  // KeyF12 KG_Key_F12
    {210,589,100,66,100,66},  // KeyEsc KG_Key_Esc
    {314,589,100,66,100,66},  // KeyEnter KG_Key_Enter
    {418,589,66,66,66,66},  // KeyUp KG_Key_Arrow_U
    {488,589,66,66,66,66},  // KeyDown KG_Key_Arrow_D
    {558,589,66,66,66,66},  // KeyLeft KG_Key_Arrow_L
    {628,589,66,66,66,66},  // KeyRight KG_Key_Arrow_R
    {698,589,66,66,66,66},  // KeyQ KG_Key_Q
    {768,589,66,66,66,66},  // KeyE KG_Key_E
    {838,589,66,66,66,66},  // MouseLeft KG_Mouse_Left
    {908,589,66,66,66,66},  // MouseWheel KG_Mouse_Middle
    {373,2,167,167,334,334},  // BurstRing MENU_FE_Effect_01
    {1494,373,100,100,200,200},  // BurstDiamond MENU_FE_Focus_00
    {1452,2,128,128,514,514},  // Hero0 MENU_MenuIcon_41000
    {1584,2,128,128,514,514},  // Hero1 MENU_MenuIcon_41010
    {1716,2,128,128,514,514},  // Hero2 MENU_MenuIcon_41020
    {1848,2,128,128,514,514},  // Hero3 MENU_MenuIcon_41030
    {2,373,128,128,514,514},  // Hero4 MENU_MenuIcon_41040
    {134,373,128,128,514,514},  // Hero5 MENU_MenuIcon_41050
    {266,373,128,128,514,514},  // Hero6 MENU_MenuIcon_41060
    {398,373,128,128,514,514},  // Hero7 MENU_MenuIcon_41070
    {530,373,128,128,514,514},  // Hero8 MENU_MenuIcon_41080
    {662,373,128,128,514,514},  // Hero9 MENU_MenuIcon_41090
};
