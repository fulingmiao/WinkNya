#pragma once
#include <cstdint>
#include <initializer_list>

// Normalized artwork, shared by the app windows, Windows icons and web badges.
namespace winknya::art {
struct Point { float x,y; };
struct Curve { float x1,y1,x2,y2,x,y; };
using Ink=std::uint32_t;

template<class Surface>
void drawMark(Surface& s,bool live,bool dark,float pixels) {
    const bool compact=pixels<24;
    // Each eye is also a product cue: the recording dot or the play triangle.
    constexpr Ink white=0xffffff,blue=0x175bf2,night=0x102b59;
    s.tile(live?night:blue,dark);
    s.shape({50,29},{{46,29,42,29.4f,38,30.3f},
        {33.5f,26.5f,26,20,22.3f,20},{18.5f,20,18,26.8f,18,42.4f},
        {15.1f,47,13.5f,51.5f,13.5f,57},{13.5f,73.5f,28,81,50,81},
        {72,81,86.5f,73.5f,86.5f,57},{86.5f,51.5f,84.9f,47,82,42.4f},
        {82,26.8f,81.5f,20,77.7f,20},{74,20,66.5f,26.5f,62,30.3f},
        {58,29.4f,54,29,50,29}},white);
    if(live) {
        s.shape({27.5f,46},{{27.5f,43,30.1f,41.9f,32.8f,43.5f},
            {35,44.8f,44.5f,50.4f,46.6f,51.8f},{49.1f,53.5f,49.1f,56.5f,46.6f,58.2f},
            {44.5f,59.6f,35,65.2f,32.8f,66.5f},{30.1f,68.1f,27.5f,67,27.5f,64}},0x0879fa);
    } else {
        s.dot(36,55,compact?10.5f:9.3f,0xff3457);
    }
    // At tray size the two strokes meet at a wider angle and carry extra weight.
    const float w=compact?7.8f:6.7f;
    s.segment({57,56},{70,48},w,night);
    s.segment({57,56},{71,59},w,night);
}
} // namespace winknya::art
