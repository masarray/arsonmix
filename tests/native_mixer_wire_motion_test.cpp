#include "WireMotionModel.h"
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
void check(bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}}
int main(){
 for(double span:{0.,45.,150.,300.,650.,-150.}){
  WireGeometry g{{12,14},{12+span,20},72};auto c=wireCubic(g);
  for(int elapsed=0;elapsed<=680;elapsed+=10){auto p=wireImpact(g,elapsed);check(p.front().x==g.out.x&&p.front().y==g.out.y&&p.back().x==g.in.x&&p.back().y==g.in.y,"plug moved");for(auto q:p)check(std::isfinite(q.x)&&std::isfinite(q.y),"impact finite");}
  for(double t:{0.,680.}){auto p=wireImpact(g,t);for(size_t i=0;i<p.size();++i){auto q=cubicAt(c,double(i)/64);check(std::hypot(p[i].x-q.x,p[i].y-q.y)<1e-8,"settled curve");}}
  for(int elapsed=0;elapsed<=330;elapsed+=10){auto p=wireRetract(g.out,g.in,elapsed);check(p.points.front().x==g.out.x&&p.points.front().y==g.out.y,"OUT moved");for(auto q:p.points)check(std::isfinite(q.x)&&std::isfinite(q.y),"reel finite");}
  auto p=wireRetract(g.out,g.in,330);check(p.plugRadius==0&&std::hypot(p.points.back().x-g.out.x,p.points.back().y-g.out.y)<1e-8,"reel completion");
 }
 std::cout<<"PASS: 414 impact frames and 204 retract frames; fixed accepted endpoints, finite geometry, settled curve, retract disappearance\n";
}
