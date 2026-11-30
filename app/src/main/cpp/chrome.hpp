#pragma once
// Menu chrome drawn from Interface.H2O: Uvas/Menu records (dialog box halves, button plates,
// 9-slice corners + horizontal/vertical links, arrows, check box, winner star, loading bar,
// logo pages, 4 x 3 dragon mosaic) plus clan-themed in-game menu frames (<Clan>_Menu.tga).
#include "skin.hpp"
#include "menu_motion.hpp"

namespace br {
struct Chrome {
    std::array<Sprite,12> backdrop;          // Dragon_Piece_1..12, 4 columns x 3 rows
    Sprite logoLeft, logoRight;              // BR_Logo_01 / BR_Logo_02
    Sprite dialogLeft, dialogRight;          // Dialog_Box_Left / _Right
    Sprite button, pressed, checkBox, checkMark, arrowNext, arrowPrev, star;
    Sprite horizLink, vertLink;              // Horizontal_Link / Vertical_Link border bars
    Sprite loadBackL, loadBackR, loadEmpty, loadFull, loadNubb;
    std::array<Sprite,4> corner;             // top-left, top-right, bottom-left, bottom-right
    // Clan in-game menu chrome (<Clan>_In_Game_Menu_*)
    Sprite clanBtn, clanBtnDown, clanHLink, clanVLink;
    std::array<Sprite,4> clanCorner;
    SpriteSequence ambientGlow, ambientSpark, ambientFlame;
    SpriteSequence menuCursor;
    PlaneMesh menuYin, menuYang, menuRing;
    MenuMotion motion;
    bool animateMenu{};

    void load(Skin& skin);
    void loadAmbient(Skin& skin,EffectLibrary& effects);
    void loadEmblem(Skin& skin);
    void emblem(Canvas& cv,float cx,float cy,float radius) const;
    void pointer(Canvas& cv,float x,float y,float size) const;
    void background(Canvas& cv,float w,float h,float time) const;
    void logo(Canvas& cv,float x,float y,float w,float h) const;
    void panel(Canvas& cv,float x,float y,float w,float h,float density,float alpha=1,bool clanStyle=false) const;
    void plate(Canvas& cv,float x,float y,float w,float h,const std::string& label,float font,bool down,bool enabled=true,bool selected=false,bool clanStyle=false) const;
    void check(Canvas& cv,float x,float y,float s,bool on) const;
    void arrow(Canvas& cv,float x,float y,float s,bool next) const;
    void loadingBar(Canvas& cv,float x,float y,float w,float h,float progress) const;
};
}
