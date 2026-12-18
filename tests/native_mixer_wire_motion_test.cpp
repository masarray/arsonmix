#include "WireMotionModel.h"
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
void check(bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}}
int main(){
 check(!wireDragArmed({0,0},{4,0})&&wireDragArmed({0,0},{3,4}),"WebView 5px arming");
 {
  WireMagnet near;near.offer(12,{100,80},{121,80},0);
  check(near.id==12&&near.centre==WirePoint{100,80},"magnet centres cable inside 22px");
  WireMagnet release;release.offer(12,{100,80},{123,80},near.id);
  check(release.id==near.id&&release.centre==near.centre,"lit target remains accepted on release out to 24px");
  WireMagnet outside;outside.offer(12,{100,80},{125,80},near.id);
  check(!outside.id,"move away undocks immediately");
  WireMagnet closest;closest.offer(12,{100,80},{117,80},12);closest.offer(13,{125,80},{117,80},12);
  check(closest.id==13,"nearest visible socket wins; hysteresis is not a lock");
  WireMagnet preview;preview.offer(12,{100,80},{123,80},0);
  preview.offer(13,{100,80},{std::numeric_limits<double>::quiet_NaN(),80},0);
  check(!preview.id,"no fresh attraction outside 22px and no NaN candidate");
 }
 for(double span:{0.,45.,150.,300.,650.,-150.}){
  WireGeometry g{{12,14},{12+span,20},72};auto c=wireCubic(g);
  bool snapMoves=false;
  for(int elapsed:{0,35,85,140,235}){
   auto p=wireSnapRipple(g,elapsed);
   check(p.front()==g.out&&p.back()==g.in,"snap ripple keeps both connectors seated");
   for(std::size_t i=0;i<p.size();++i){
    const auto q=cubicAt(c,double(i)/64);
    check(std::isfinite(p[i].y),"snap ripple finite");
    const auto d=std::abs(p[i].y-q.y);
    if(elapsed==0||elapsed==235)check(d<1e-8,"snap ripple starts and settles at the reference curve");
    else snapMoves=snapMoves||d>.01;
   }
  }
  check(snapMoves,"snap ripple is visibly different while it travels");
  for(int elapsed=0;elapsed<=680;elapsed+=10){auto p=wireImpact(g,elapsed);check(p.front().x==g.out.x&&p.front().y==g.out.y&&p.back().x==g.in.x&&p.back().y==g.in.y,"plug moved");for(auto q:p)check(std::isfinite(q.x)&&std::isfinite(q.y),"impact finite");}
  for(double t:{0.,680.}){auto p=wireImpact(g,t);for(size_t i=0;i<p.size();++i){auto q=cubicAt(c,double(i)/64);check(std::hypot(p[i].x-q.x,p[i].y-q.y)<1e-8,"settled curve");}}
  for(int elapsed=0;elapsed<=330;elapsed+=10){auto p=wireRetract(g.out,g.in,elapsed);check(p.points.front().x==g.out.x&&p.points.front().y==g.out.y,"OUT moved");for(auto q:p.points)check(std::isfinite(q.x)&&std::isfinite(q.y),"reel finite");}
  auto p=wireRetract(g.out,g.in,330);check(p.plugRadius==0&&std::hypot(p.points.back().x-g.out.x,p.points.back().y-g.out.y)<1e-8,"reel completion");
 }
 std::cout<<"PASS: 414 impact frames and 204 retract frames; fixed accepted endpoints, finite geometry, settled curve, retract disappearance\n";
}
