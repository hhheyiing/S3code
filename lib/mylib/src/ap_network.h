#pragma once
#include <stdint.h>
inline uint32_t ipv4(unsigned a,unsigned b,unsigned c,unsigned d) { return (a<<24)|(b<<16)|(c<<8)|d; }
inline bool subnetOverlap(uint32_t ap, uint32_t sta, uint32_t mask) {
  const uint32_t a=ap & 0xffffff00u, z=a|255u, s=sta&mask, e=s|~mask;
  return a<=e && s<=z;
}
inline uint32_t selectApAddress(uint32_t current, uint32_t sta, uint32_t mask) {
  if (current && !subnetOverlap(current,sta,mask)) return current;
  const uint32_t candidates[]={ipv4(192,168,4,1),ipv4(192,168,8,1),ipv4(192,168,16,1),ipv4(172,31,254,1)};
  for (uint32_t c:candidates) if (!subnetOverlap(c,sta,mask)) return c;
  return 0;
}
