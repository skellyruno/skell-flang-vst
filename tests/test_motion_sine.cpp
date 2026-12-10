#include "../Source/FlangDSP.h"
#include <cmath>
#include <iostream>
int main(){const auto& t=skellflang::MotionSine::shared();double worst=0;for(int i=-50000;i<=500000;++i){const double x=i*.00022357;const auto v=t.sinCos(x);worst=std::max({worst,std::abs(v[0]-std::sin(2*skellflang::pi*x)),std::abs(v[1]-std::cos(2*skellflang::pi*x)),std::abs(t.sample(x)-std::sin(2*skellflang::pi*x))});}std::cout<<"Maximum LFO interpolation error "<<worst<<'\n';return worst<7.5e-8?0:1;}
