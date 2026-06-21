#pragma once

#include <misc/stdint.h>

#define BIT(x) (1ULL << x)
#define GENMASK(h, l) \
	(((1ULL << ((h) - (l) + 1)) - 1) << (l))
