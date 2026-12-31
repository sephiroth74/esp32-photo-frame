// sin(pi x) with a polynomial: same result on Mac, browser and board, which math libraries do not guarantee.
#pragma once
#include <cmath>

namespace pf {

inline float sin_pi(float x) {
  const float n = std::floor(x + 0.5f);
  const float t = (x - n) * 3.14159265f, t2 = t * t;
  const float sum = t * (1.0f + t2 * (-1.0f / 6 + t2 * (1.0f / 120 + t2 * (-1.0f / 5040 + t2 * (1.0f / 362880 - t2 / 39916800)))));
  return (int(n) & 1) ? -sum : sum;
}

} // namespace pf
