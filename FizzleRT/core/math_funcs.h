// math_funcs.h - math helpers that VS2008's C library lacks (round, isnan, ...).
#ifndef FZ_MATH_FUNCS_H
#define FZ_MATH_FUNCS_H

#include "typedefs.h"

#include <float.h>
#include <math.h>

#define Math_PI 3.1415926535897932384626433833
#define Math_TAU 6.2831853071795864769252867666
#define CMP_EPSILON 0.00001

namespace Math {

FZ_INLINE bool is_nan(double p_val) { return p_val != p_val; }
FZ_INLINE bool is_inf(double p_val) { return !is_nan(p_val) && (p_val > DBL_MAX || p_val < -DBL_MAX); }
FZ_INLINE bool is_finite(double p_val) { return !is_nan(p_val) && !is_inf(p_val); }

FZ_INLINE double round(double p_val) { return p_val >= 0 ? floor(p_val + 0.5) : -floor(-p_val + 0.5); }
FZ_INLINE float round(float p_val) { return p_val >= 0 ? floorf(p_val + 0.5f) : -floorf(-p_val + 0.5f); }
FZ_INLINE double sign(double p_val) { return p_val > 0 ? 1.0 : (p_val < 0 ? -1.0 : 0.0); }
FZ_INLINE float sign(float p_val) { return p_val > 0 ? 1.0f : (p_val < 0 ? -1.0f : 0.0f); }

FZ_INLINE double fposmod(double p_x, double p_y) {
	double value = fmod(p_x, p_y);
	if ((value < 0 && p_y > 0) || (value > 0 && p_y < 0)) {
		value += p_y;
	}
	return value;
}
FZ_INLINE float fposmod(float p_x, float p_y) {
	float value = fmodf(p_x, p_y);
	if ((value < 0 && p_y > 0) || (value > 0 && p_y < 0)) {
		value += p_y;
	}
	return value;
}

FZ_INLINE float snapped(float p_value, float p_step) {
	if (p_step != 0) {
		p_value = floorf(p_value / p_step + 0.5f) * p_step;
	}
	return p_value;
}

FZ_INLINE float lerp(float p_from, float p_to, float p_weight) { return p_from + (p_to - p_from) * p_weight; }

FZ_INLINE bool is_equal_approx(float p_a, float p_b) {
	if (p_a == p_b) {
		return true;
	}
	float tolerance = (float)CMP_EPSILON * fabsf(p_a);
	if (tolerance < (float)CMP_EPSILON) {
		tolerance = (float)CMP_EPSILON;
	}
	return fabsf(p_a - p_b) < tolerance;
}
FZ_INLINE bool is_zero_approx(float p_value) { return fabsf(p_value) < (float)CMP_EPSILON; }

// Random numbers (PCG32), seeded with seed().
void seed(uint64_t p_seed);
uint32_t rand();
double randf(); // In [0, 1).
int64_t rand_range(int64_t p_from, int64_t p_to); // Inclusive.

} // namespace Math

#endif
