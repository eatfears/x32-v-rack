#pragma once

namespace x32::math {

template<class T>
inline constexpr T pi = static_cast<T>(3.141592653589793238462643383279502884L);

template<class T>
inline constexpr T tau = 2 * pi<T>;

template<class T>
inline constexpr T sqrt2 = static_cast<T>(1.414213562373095048801688724209698079L);

} // namespace x32::math
