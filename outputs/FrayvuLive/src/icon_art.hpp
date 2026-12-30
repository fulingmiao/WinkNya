#pragma once
#include <d2d1.h>
#include <cstdint>

// Three aperture blades share a transparent, rounded play cutout. The upper
// pair includes the ears, so the colour continues all the way to the tips.
namespace winknya::art {
using Ink=std::uint32_t;
struct Palette {
    Ink base,ear;
    Ink blades[3][3];
};
inline constexpr Palette recorder{
    0xff4558,0xffbd85,
    {{0xff4165,0xff8a45,0xffdb83},{0x9b124d,0xed2152,0xff9454},{0xad1355,0xe9236a,0xff6467}}
};
inline constexpr Palette realtime{
    0x056bea,0xa0fbff,
    {{0x013de0,0x2389ff,0x8dfaff},{0x042fda,0x137aff,0x7ff8ff},{0x2926c9,0x333cff,0x338dff}}
};

// Coordinates are in the same 100-unit space as the SVG artwork.
inline void blade(ID2D1GeometrySink* path,int index) {
    constexpr D2D1_POINT_2F left{10.163f,73},right{89.837f,73},top{50,4};
    constexpr D2D1_POINT_2F a{41,65.588f},b{41,34.412f},c{68,50};
    if(index==0) {
        path->BeginFigure(right,D2D1_FIGURE_BEGIN_FILLED);
        path->AddArc({left,{46,46},0,D2D1_SWEEP_DIRECTION_CLOCKWISE,D2D1_ARC_SIZE_SMALL});
        path->AddBezier({{34.66f,96.569f},{46.16f,76.651f},a});
        path->AddBezier({{46.196f,68.588f},{68,56},c});
        path->AddBezier({{75,40},{98,40},right});
    } else if(index==1) {
        path->BeginFigure(left,D2D1_FIGURE_BEGIN_FILLED);
        path->AddBezier({{4.5f,63},{1,48},{6.7f,34.5f}});
        path->AddBezier({{7.9f,30},{7,4},{11,-2.6f}});
        path->AddBezier({{13,-6.3f},{18,-4.8f},{30,7.1f}});
        path->AddBezier({{31.4f,8.4f},{32.2f,7.4f},{35.3f,6.4f}});
        path->AddBezier({{40,4.8f},{45,4},top});
        path->AddBezier({{17.34f,13.431f},{28.84f,33.349f},b});
        path->AddBezier({{35.804f,37.412f},{35.804f,62.588f},a});
        path->AddBezier({{46.16f,76.651f},{34.66f,96.569f},left});
    } else {
        path->BeginFigure(top,D2D1_FIGURE_BEGIN_FILLED);
        path->AddBezier({{55,4},{60,4.8f},{64.7f,6.4f}});
        path->AddBezier({{67.8f,7.4f},{68.6f,8.4f},{70,7.1f}});
        path->AddBezier({{82,-4.8f},{87,-6.3f},{89,-2.6f}});
        path->AddBezier({{93,4},{92.1f,30},{93.3f,34.5f}});
        path->AddBezier({{99,48},{95.5f,63},right});
        path->AddBezier({{98,40},{75,40},c});
        path->AddBezier({{68,44},{46.196f,31.412f},b});
        path->AddBezier({{28.84f,33.349f},{17.34f,13.431f},top});
    }
    path->EndFigure(D2D1_FIGURE_END_CLOSED);
}
inline void earHighlights(ID2D1GeometrySink* path) {
    for(int side=0;side<2;++side) {
        auto at=[side](float x,float y){return D2D1_POINT_2F{side?100-x:x,y};};
        path->BeginFigure(at(12,21),D2D1_FIGURE_BEGIN_FILLED);
        path->AddBezier({at(12,12),at(12,4),at(14,4)});
        path->AddBezier({at(16,4),at(21,8),at(24,11)});
        path->AddBezier({at(18.5f,14),at(15,17.5f),at(12,21)});
        path->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
}
} // namespace winknya::art
