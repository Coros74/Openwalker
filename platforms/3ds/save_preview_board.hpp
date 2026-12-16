#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace pwx::platform::save_board {
struct Color {std::uint8_t r,g,b;};
constexpr Color navy{19,40,64},deep{30,69,87},stripe{40,86,101},gold{253,200,99},
    paper{252,242,212},ink{26,46,68},white{255,249,234},muted{157,188,200};
// Based on OpenWalker's built-in LCD glyphs, not game art.
using Glyph = std::array<std::uint8_t, 5>;
inline Glyph glyph(char c) noexcept {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    switch (c) {
    case '0': return {7,5,5,5,7}; case '1': return {2,6,2,2,7};
    case '2': return {7,1,7,4,7}; case '3': return {7,1,7,1,7};
    case '4': return {5,5,7,1,1}; case '5': return {7,4,7,1,7};
    case '6': return {7,4,7,5,7}; case '7': return {7,1,2,2,2};
    case '8': return {7,5,7,5,7}; case '9': return {7,5,7,1,7};
    case 'A': return {2,5,7,5,5}; case 'B': return {6,5,6,5,6};
    case 'C': return {3,4,4,4,3}; case 'D': return {6,5,5,5,6};
    case 'E': return {7,4,6,4,7}; case 'F': return {7,4,6,4,4};
    case 'G': return {3,4,5,5,3}; case 'H': return {5,5,7,5,5};
    case 'I': return {7,2,2,2,7}; case 'J': return {1,1,1,5,2};
    case 'K': return {5,5,6,5,5}; case 'L': return {4,4,4,4,7};
    case 'M': return {5,7,7,5,5}; case 'N': return {5,7,7,7,5};
    case 'O': return {2,5,5,5,2}; case 'P': return {6,5,6,4,4};
    case 'Q': return {2,5,5,3,1}; case 'R': return {6,5,6,5,5};
    case 'S': return {3,4,2,1,6}; case 'T': return {7,2,2,2,2};
    case 'U': return {5,5,5,5,7}; case 'V': return {5,5,5,5,2};
    case 'W': return {5,5,7,7,5}; case 'X': return {5,5,2,5,5};
    case 'Y': return {5,5,2,2,2}; case 'Z': return {7,1,2,4,7};
    case '#': return {5,7,5,7,5};
    case '-': return {0,0,7,0,0}; case '/': return {1,1,2,4,4}; case '<': return {1,2,4,2,1};
    case '>': return {4,2,1,2,4}; case ':': return {0,2,0,2,0};
    case '!': return {2,2,2,0,2}; case '.': return {0,0,0,0,2};
    case ',': return {0,0,0,2,4};
    case '\'': return {2,2,0,0,0};
    case ' ': return {0,0,0,0,0}; default: return {7,1,3,0,2};
    }
}

struct Canvas {
    std::uint8_t* pixels;
    int width,height;
    void rect(int x,int y,int w,int h,Color c) const noexcept {
        for(int i=std::max(x,0);i<std::min(x+w,width);++i)
            for(int j=std::max(y,0);j<std::min(y+h,height);++j){
                auto* p=pixels+(i*height+height-1-j)*3;
                p[0]=c.b;p[1]=c.g;p[2]=c.r;
            }
    }
    void text(int x,int y,std::string_view value,int scale,Color c) const noexcept {
        for(const auto ch:value){
            const auto rows=glyph(ch);
            for(int row=0;row<5;++row)
                for(int col=0;col<3;++col)
                    if(rows[row]&(1u<<(2-col)))
                        rect(x+col*scale,y+row*scale,scale,scale,c);
            x+=4*scale;
            if(x>=width)break;
        }
    }
};
}
