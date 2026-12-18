#include "epd_driver.h"
#include <stdlib.h>
#include <math.h>
void epd_draw_pixel(int x,int y,uint8_t color,uint8_t *buf) {
 if(x<0||x>=EPD_WIDTH||y<0||y>=EPD_HEIGHT) return;
 int i=y*(EPD_WIDTH/2)+x/2, s=4*(x&1); buf[i]=(buf[i]&~(15<<s))|((color>>4)<<s);
}
void epd_fill_rect(int x,int y,int w,int h,uint8_t c,uint8_t *b) { for(int j=y;j<y+h;j++) for(int i=x;i<x+w;i++) epd_draw_pixel(i,j,c,b); }
void epd_draw_line(int x0,int y0,int x1,int y1,uint8_t c,uint8_t *b) { int dx=abs(x1-x0),sx=x0<x1?1:-1,dy=-abs(y1-y0),sy=y0<y1?1:-1,e=dx+dy; for(;;){epd_draw_pixel(x0,y0,c,b);if(x0==x1&&y0==y1)break;int e2=2*e;if(e2>=dy){e+=dy;x0+=sx;}if(e2<=dx){e+=dx;y0+=sy;}} }
void epd_draw_rect(int x,int y,int w,int h,uint8_t c,uint8_t*b){epd_draw_line(x,y,x+w-1,y,c,b);epd_draw_line(x,y+h-1,x+w-1,y+h-1,c,b);epd_draw_line(x,y,x,y+h-1,c,b);epd_draw_line(x+w-1,y,x+w-1,y+h-1,c,b);}
void epd_fill_circle(int x,int y,int r,uint8_t c,uint8_t*b){for(int j=-r;j<=r;j++)for(int i=-r;i<=r;i++)if(i*i+j*j<=r*r)epd_draw_pixel(x+i,y+j,c,b);}
void epd_draw_circle(int x,int y,int r,uint8_t c,uint8_t*b){for(int j=-r;j<=r;j++)for(int i=-r;i<=r;i++){int d=i*i+j*j;if(d<=r*r&&d>=(r-1)*(r-1))epd_draw_pixel(x+i,y+j,c,b);}}
void epd_draw_hline(int x,int y,int w,uint8_t c,uint8_t*b){epd_fill_rect(x,y,w,1,c,b);}
void epd_draw_image(Rect_t a,uint8_t*b,DrawMode_t m){}
