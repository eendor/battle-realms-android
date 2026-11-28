#pragma once
// Menu chrome drawn from the player's Interface.H2O: the Uvas/Menu records (dialog box halves,
// button plates, corners, arrows, check box, winner star, logo pages) and the 4 x 3 painted
// dragon mosaic behind the main menu. Every piece degrades to flat shapes when a record is missing.
#include "skin.hpp"

namespace br {
struct Chrome {
    std::array<Sprite,12> backdrop;          // Dragon_Piece_1..12, 4 columns x 3 rows
    Sprite logoLeft, logoRight;              // BR_Logo_01 / BR_Logo_02 (one logo split over two pages)
    Sprite dialogLeft, dialogRight;          // Dialog_Box_Left / _Right
    Sprite button, pressed, checkBox, checkMark, arrowNext, arrowPrev, star;
    std::array<Sprite,4> corner;             // top-left, top-right, bottom-left, bottom-right
    void load(Skin& skin);
    // Cover the screen with the backdrop mosaic and a warm vignette.
    void background(Canvas& cv,float w,float h,float time) const;
    // The game logo centred in the rectangle (keeps its aspect).
    void logo(Canvas& cv,float x,float y,float w,float h) const;
    void panel(Canvas& cv,float x,float y,float w,float h,float density,float alpha=1) const;
    // A plate button; returns nothing, hit testing stays with the caller.
    void plate(Canvas& cv,float x,float y,float w,float h,const std::string& label,float font,bool down,bool enabled=true,bool selected=false) const;
    void check(Canvas& cv,float x,float y,float s,bool on) const;
    void arrow(Canvas& cv,float x,float y,float s,bool next) const;
};
}
