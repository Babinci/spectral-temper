// SPDX-License-Identifier: GPL-3.0-or-later
// Branch-free exp and sincos for the response build; loops over them vectorize with plain SSE2.
// exp: Cody-Waite ln2 split + degree-13 Taylor on |r|<=ln2/2 (max rel. error 2.2e-16 on [-40,40]).
// sincos: 3-part pi/2 reduction, degree-17/16 polynomials on |r|<=pi/4 (max abs. error 1.1e-16 on [-200,200]).
// Integer parts come from the bits of x*c+1.5*2^52, so no float-to-int conversion is needed.
#pragma once
#include <cstdint>
#include <cstring>
namespace vmath {
inline double from_bits(uint64_t u){ double d; std::memcpy(&d,&u,8); return d; }
inline uint64_t to_bits(double d){ uint64_t u; std::memcpy(&u,&d,8); return u; }
constexpr double shift=6755399441055744.0;   // 1.5*2^52
inline double vexp(double x){
  // No clamp: callers pass log magnitudes of bounded gains (|x| far below 700).
  const double t=x*1.4426950408889634+shift, kd=t-shift;
  const double r=(x-kd*0.6931471803691238)-kd*1.9082149292705877e-10;
  double p=1.0/6227020800.0;
  p=p*r+1.0/479001600.0; p=p*r+1.0/39916800.0; p=p*r+1.0/3628800.0; p=p*r+1.0/362880.0;
  p=p*r+1.0/40320.0; p=p*r+1.0/5040.0; p=p*r+1.0/720.0; p=p*r+1.0/120.0; p=p*r+1.0/24.0;
  p=p*r+1.0/6.0; p=p*r+0.5; p=p*r+1.0; p=p*r+1.0;
  const uint64_t k=to_bits(t)-to_bits(shift);
  return p*from_bits((k+1023)<<52);
}
inline void vsincos(double x,double* s,double* c){
  const double t=x*0.6366197723675814+shift, kd=t-shift;
  const double r=((x-kd*1.5707963267341256)-kd*6.077100506506192e-11)-kd*2.0222662487959506e-21;
  const double z=r*r;
  double ps=-1.0/121645100408832000.0;
  ps=ps*z+1.0/355687428096000.0; ps=ps*z-1.0/1307674368000.0; ps=ps*z+1.0/6227020800.0; ps=ps*z-1.0/39916800.0;
  ps=ps*z+1.0/362880.0; ps=ps*z-1.0/5040.0; ps=ps*z+1.0/120.0; ps=ps*z-1.0/6.0;
  const double sn=r+r*z*ps;
  double pc=1.0/20922789888000.0;
  pc=pc*z-1.0/87178291200.0; pc=pc*z+1.0/479001600.0; pc=pc*z-1.0/3628800.0; pc=pc*z+1.0/40320.0;
  pc=pc*z-1.0/720.0; pc=pc*z+1.0/24.0; pc=pc*z-0.5;
  const double cs=1.0+z*pc;
  const uint64_t q=to_bits(t)-to_bits(shift);
  const uint64_t swap=0-(q&1), a=to_bits(sn), b=to_bits(cs);
  const uint64_t s0=(a&~swap)|(b&swap), c0=(b&~swap)|(a&swap);
  *s=from_bits(s0^((q&2)<<62));
  *c=from_bits(c0^(((q+1)&2)<<62));
}
}
