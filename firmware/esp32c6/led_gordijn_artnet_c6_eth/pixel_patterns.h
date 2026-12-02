#pragma once
#include <stdint.h>
#include <stddef.h>

struct Pixel { uint8_t r, g, b; };
static constexpr size_t PIXEL_COUNT = 400;
static constexpr uint8_t RGB_LIMIT = 31; // measured working source amplitude
static constexpr uint32_t ANIMATION_MS = 30000; // freeze last image, keep TX alive
static constexpr uint32_t ANIMATION_STEP_MS = 200;

static inline constexpr Pixel colorWheel(unsigned phase, uint8_t level) {
  phase %= 93;
  const unsigned part = phase / 31;
  const uint8_t up = uint8_t((phase % 31) * level / 31);
  const uint8_t down = level - up;
  if (part == 0) return Pixel{down, up, 0};
  if (part == 1) return Pixel{0, down, up};
  return Pixel{up, 0, down};
}
static inline constexpr size_t logicalIndex(unsigned x, unsigned y, bool serpentine) {
  return y * 20 + ((serpentine && (y & 1)) ? 19 - x : x);
}
static inline constexpr void buildBasePixels(Pixel *pixels, unsigned mode, uint32_t step,
                               uint8_t level, bool serpentine) {
  if (level > RGB_LIMIT) level = RGB_LIMIT;
  for (size_t i = 0; i < PIXEL_COUNT; ++i) pixels[i] = Pixel{0,0,0};
  if (mode == 4) {
    // Exact control: these bytes reconstruct the measured mode-2 source.
    // Deliberately independent of brightness/mapping/animation settings.
    for (size_t i = 0; i < PIXEL_COUNT; ++i) pixels[i] = Pixel{0,0,31};
    pixels[0] = Pixel{31,0,0};
  } else if (mode == 5) {
    for (size_t i = 0; i < PIXEL_COUNT; ++i) {
      unsigned band = (i / 20) % 3;
      pixels[i] = band == 0 ? Pixel{level,0,0} : band == 1 ? Pixel{0,level,0} : Pixel{0,0,level};
    }
  } else if (mode == 6) {
    // Center (9.5,9.5), radius ~6 pixels, one-pixel red ring.
    // Coordinates x left-to-right, y top-to-bottom; physical column mapping.
    for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x) {
      const int dx = 2*x-19, dy = 2*y-19;
      const int distanceSquared = dx*dx + dy*dy;
      if (distanceSquared >= 121 && distanceSquared <= 169)
        pixels[(19-x)*20+y] = Pixel{level,0,0};
    }
  } else if (mode == 7) {
    for (unsigned y = 0; y < 20; ++y) for (unsigned x = 0; x < 20; ++x)
      pixels[logicalIndex(x,y,serpentine)] = Pixel{uint8_t(x * level / 19),
        uint8_t(y * level / 19), uint8_t((38-x-y) * level / 38)};
  } else if (mode == 8) {
    for (size_t i = 0; i < PIXEL_COUNT; ++i) pixels[i] = colorWheel(unsigned(i + step * 3),level);
  } else if (mode == 9) {
    // 16x12 centered heart, physical x/y mapping confirmed on the curtain.
    const char *const heart[] = {
      "  ####    ####  ",
      " ######  ###### ",
      "################",
      "################",
      "################",
      " ############## ",
      "  ############  ",
      "   ##########   ",
      "    ########    ",
      "     ######     ",
      "      ####      ",
      "       ##       ",
    };
    const uint8_t pulse[] = {31,25,16,9,5,4,5,9,16,25};
    const uint8_t red = uint8_t((unsigned(level)*pulse[step%10]+15)/31);
    for (unsigned y=0;y<12;++y) for (unsigned x=0;x<16;++x)
      if (heart[y][x]=='#') pixels[(19-(x+2))*20+(y+4)] = Pixel{red,0,0};

  }
}


static constexpr unsigned PATTERN_COUNT = 24;
static const char *const PATTERN_NAMES[] = {
 "original red","original blue","original first red","original last red",
 "generated reference control","RGB bands","red circle","RGB gradient",
 "moving rainbow","pulsing red heart","winking smiley","gold star",
 "expanding rings","comet","rain","checkerboard","color waves",
 "scanner","fire","twinkles","solid red","blackout","solid green","solid blue"
};
static inline constexpr unsigned physicalIndex(unsigned x,unsigned y) { return (19-x)*20+y; }
static inline constexpr uint32_t pixelNoise(uint32_t n) {
 n ^= n>>16; n*=0x7feb352du; n^=n>>15; n*=0x846ca68bu; return n^(n>>16);
}
static inline constexpr unsigned triangle(unsigned n,unsigned peak) {
 n%=2*peak; return n<=peak?n:2*peak-n;
}
static inline constexpr bool animatedPattern(unsigned mode) {
 return (mode>=8 && mode<=19 && mode!=11);
}
static inline constexpr void buildPixels(Pixel *pixels,unsigned mode,uint32_t step,
                                        uint8_t level,bool serpentine) {
 if(level>RGB_LIMIT) level=RGB_LIMIT;
 if(mode<=9 && mode!=7) {buildBasePixels(pixels,mode,step,level,serpentine);return;}
 for(unsigned i=0;i<400;++i) pixels[i]=Pixel{0,0,0};
 if(mode>=PATTERN_COUNT) return;
 for(unsigned y=0;y<20;++y) for(unsigned x=0;x<20;++x) {
  const int dx=int(x)*2-19,dy=int(y)*2-19;
  const unsigned d2=unsigned(dx*dx+dy*dy);
  Pixel p={0,0,0};
  if(mode==7) p=Pixel{uint8_t(x*level/19),uint8_t(y*level/19),uint8_t((38-x-y)*level/38)};
  else if(mode==10) {
   bool face=(d2>=196 && d2<=289);
   const bool wink=step%20>=16;
   bool eyes=(x>=6&&x<=7&&y>=6&&y<=7) || (x>=12&&x<=13&&y==6) || (!wink&&x>=12&&x<=13&&y==7);
   bool mouth=(y==13&&x>=7&&x<=12)||(y==12&&(x==6||x==13))||(y==11&&(x==5||x==14));
   if(face||eyes||mouth)p=Pixel{level,level,0};
  } else if(mode==11) {
   // Five-point star raster, centered; mask rows generated from fixed vertices.
   constexpr uint32_t star[20]={0x0u,0x0u,0x0u,0x0u,0x600u,0x600u,0xf00u,0xf00u,0x1fff8u,0xfff0u,0x7fe0u,0x3fc0u,0x3fc0u,0x3fc0u,0x3fc0u,0x30c0u,0x4020u,0x0u,0x0u,0x0u};
   if(star[y]&(1u<<x)) p=Pixel{level,uint8_t(level*3/5),0};
  } else if(mode==12) {
   const unsigned radius=2+(step%8)*2;
   const unsigned low=radius>1?(radius-1)*(radius-1):0,high=(radius+1)*(radius+1);
   if(d2>=low&&d2<=high) p=colorWheel(step*5,level);
  } else if(mode==13) {
   const unsigned pos=physicalIndex(x,y),head=(step*2)%400;
   const unsigned distance=(head+400-pos)%400;
   if(distance<12) {Pixel c=colorWheel(step*2,level);p=Pixel{uint8_t(c.r*(12-distance)/12),uint8_t(c.g*(12-distance)/12),uint8_t(c.b*(12-distance)/12)};}
  } else if(mode==14) {
   unsigned head=(step+pixelNoise(x)%26)%26;
   if(head>=y&&head-y<5){unsigned gain=5-(head-y);p=Pixel{0,uint8_t(level*gain/10),uint8_t(level*gain/5)};}
  } else if(mode==15) {
   p=(((x/3+y/3+step/4)&1)==0)?Pixel{level,0,0}:Pixel{0,0,level};
  } else if(mode==16) p=colorWheel(x*3+y*2+step*2,level);
  else if(mode==17) {
   unsigned line=triangle(step,19),distance=x>line?x-line:line-x;
   if(distance<3)p=Pixel{0,uint8_t(level*(3-distance)/3),0};
  } else if(mode==18) {
   unsigned height=8+pixelNoise(x+step/2*37)%12;
   unsigned fromBottom=19-y;
   if(fromBottom<height){unsigned gain=(height-fromBottom)*level/height;p=Pixel{uint8_t(gain),uint8_t(gain*fromBottom/38),0};}
  } else if(mode==19) {
   uint32_t noise=pixelNoise(x+y*20+(step/3)*401);
   if(noise%19==0){uint8_t v=uint8_t(level*(1+triangle(step%6,3))/4);p=Pixel{v,v,uint8_t(v/2)};}
  } else if(mode==20)p=Pixel{level,0,0};
  else if(mode==22)p=Pixel{0,level,0};
  else if(mode==23)p=Pixel{0,0,level};
  pixels[physicalIndex(x,y)]=p;
 }
}
