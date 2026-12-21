#pragma once
#include "Arduino.h"
#include <algorithm>
struct Arduino_GFX{ uint16_t b[466*466];
void px(int x,int y,uint16_t c){if(x>=0&&y>=0&&x<466&&y<466)b[y*466+x]=c;}
void drawFastHLine(int16_t x,int16_t y,int16_t w,uint16_t c){for(int i=0;i<w;i++)px(x+i,y,c);}
void fillRect(int16_t x,int16_t y,int16_t w,int16_t h,uint16_t c){for(int j=0;j<h;j++)drawFastHLine(x,y+j,w,c);}
void fillScreen(uint16_t c){fillRect(0,0,466,466,c);}
void fillEllipse(int16_t x,int16_t y,int16_t a,int16_t d,uint16_t c){for(int j=-d;j<=d;j++){int w=d?a*sqrt(1-(double)j*j/(d*d)):a;drawFastHLine(x-w,y+j,2*w+1,c);}}
void fillCircle(int16_t x,int16_t y,int16_t r,uint16_t c){if(r>=0)fillEllipse(x,y,r,r,c);}
void fillRoundRect(int16_t x,int16_t y,int16_t w,int16_t h,int16_t r,uint16_t c){fillRect(x+r,y,w-2*r,h,c);fillRect(x,y+r,w,h-2*r,c);fillCircle(x+r,y+r,r,c);fillCircle(x+w-r-1,y+r,r,c);fillCircle(x+r,y+h-r-1,r,c);fillCircle(x+w-r-1,y+h-r-1,r,c);}
void fillTriangle(int16_t x0,int16_t y0,int16_t x1,int16_t y1,int16_t x2,int16_t y2,uint16_t c){int l=std::min({y0,y1,y2}),h=std::max({y0,y1,y2});int X[3]={x0,x1,x2},Y[3]={y0,y1,y2};for(int y=l;y<=h;y++){double a=1e9,d=-1e9;for(int i=0;i<3;i++){int j=(i+1)%3;if((y<Y[i])!=(y<Y[j])||y==Y[i]||y==Y[j]){if(Y[i]==Y[j]){if(y==Y[i]){a=std::min(a,(double)std::min(X[i],X[j]));d=std::max(d,(double)std::max(X[i],X[j]));}continue;}if(y<std::min(Y[i],Y[j])||y>std::max(Y[i],Y[j]))continue;double q=X[i]+(double)(y-Y[i])*(X[j]-X[i])/(Y[j]-Y[i]);a=std::min(a,q);d=std::max(d,q);}}if(a<=d)drawFastHLine(lround(a),y,lround(d)-lround(a)+1,c);}}
void setTextSize(int){}void setTextColor(uint16_t){}void setCursor(int,int){}void print(const char*){} };
