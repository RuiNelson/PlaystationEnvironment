#include "clib/numbers.h"

/* A quarter of a turn in 256 steps. What lies between two is worked out, which is right to one
 * part in 4096. */
static const s16 kSine[257] = {
    0, 25, 50, 75, 101, 126, 151, 176, 201, 226, 251, 276,
    301, 326, 351, 376, 401, 426, 451, 476, 501, 526, 551, 576,
    601, 626, 651, 675, 700, 725, 750, 774, 799, 824, 848, 873,
    897, 922, 946, 971, 995, 1020, 1044, 1068, 1092, 1117, 1141, 1165,
    1189, 1213, 1237, 1261, 1285, 1309, 1332, 1356, 1380, 1404, 1427, 1451,
    1474, 1498, 1521, 1544, 1567, 1591, 1614, 1637, 1660, 1683, 1706, 1729,
    1751, 1774, 1797, 1819, 1842, 1864, 1886, 1909, 1931, 1953, 1975, 1997,
    2019, 2041, 2062, 2084, 2106, 2127, 2149, 2170, 2191, 2213, 2234, 2255,
    2276, 2296, 2317, 2338, 2359, 2379, 2399, 2420, 2440, 2460, 2480, 2500,
    2520, 2540, 2559, 2579, 2598, 2618, 2637, 2656, 2675, 2694, 2713, 2732,
    2751, 2769, 2788, 2806, 2824, 2843, 2861, 2878, 2896, 2914, 2932, 2949,
    2967, 2984, 3001, 3018, 3035, 3052, 3068, 3085, 3102, 3118, 3134, 3150,
    3166, 3182, 3198, 3214, 3229, 3244, 3260, 3275, 3290, 3305, 3320, 3334,
    3349, 3363, 3378, 3392, 3406, 3420, 3433, 3447, 3461, 3474, 3487, 3500,
    3513, 3526, 3539, 3551, 3564, 3576, 3588, 3600, 3612, 3624, 3636, 3647,
    3659, 3670, 3681, 3692, 3703, 3713, 3724, 3734, 3745, 3755, 3765, 3775,
    3784, 3794, 3803, 3812, 3822, 3831, 3839, 3848, 3857, 3865, 3873, 3881,
    3889, 3897, 3905, 3912, 3920, 3927, 3934, 3941, 3948, 3954, 3961, 3967,
    3973, 3979, 3985, 3991, 3996, 4002, 4007, 4012, 4017, 4022, 4027, 4031,
    4036, 4040, 4044, 4048, 4052, 4055, 4059, 4062, 4065, 4068, 4071, 4074,
    4076, 4079, 4081, 4083, 4085, 4087, 4088, 4090, 4091, 4092, 4093, 4094,
    4095, 4095, 4096, 4096, 4096,
};

/* The angles of 0/64 to 64/64, in 16ths of a unit. */
static const s16 kAngle[65] = {
    0, 163, 326, 489, 651, 813, 975, 1136, 1297, 1457, 1617, 1775,
    1933, 2090, 2246, 2401, 2555, 2708, 2860, 3010, 3159, 3307, 3453, 3599,
    3742, 3884, 4025, 4164, 4302, 4438, 4572, 4705, 4836, 4966, 5094, 5220,
    5344, 5467, 5589, 5708, 5826, 5943, 6058, 6171, 6282, 6392, 6500, 6607,
    6712, 6815, 6917, 7018, 7117, 7214, 7310, 7405, 7498, 7589, 7679, 7768,
    7856, 7942, 8026, 8110, 8192,
};

static s32 quarter(u32 angle) {
    const s16 *const at = &kSine[angle >> 2];
    const s32        part = (s32)(angle & 3);
    return part == 0 ? at[0] : at[0] + (((at[1] - at[0]) * part + 2) >> 2);
}

s32 ec_sine(s32 angle) {
    const u32 a = (u32)angle & 4095, part = a & 1023;
    switch (a >> 10) {
        case 0: return quarter(part);
        case 1: return quarter(1024 - part);
        case 2: return -quarter(part);
        default: return -quarter(1024 - part);
    }
}

s32 ec_angle(s32 y, s32 x) {
    u32 across = x < 0 ? 0u - (u32)x : (u32)x, up = y < 0 ? 0u - (u32)y : (u32)y;
    if ((across | up) == 0)
        return 0;
    const u32 steep = up > across;
    if (steep) {
        const u32 other = across;
        across = up;
        up     = other;
    }
    while (across >= 1u << 18) { /* room for the 14 bits below */
        across >>= 1;
        up >>= 1;
    }
    const u32 proportion = (up << 14) / across, index = proportion >> 8, part = proportion & 255;
    const s32 between    = index < 64 ? ((kAngle[index + 1] - kAngle[index]) * (s32)part) >> 8 : 0;
    s32       angle      = (kAngle[index] + between + 8) >> 4;
    if (steep)
        angle = 1024 - angle;
    if (x < 0)
        angle = 2048 - angle;
    if (y < 0)
        angle = 4096 - angle;
    return angle & 4095;
}

u32 ec_root(u32 value) {
    u32 result = 0;
    for (u32 bit = 1u << 30; bit != 0; bit >>= 2) {
        if (value >= result + bit) {
            value -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
    }
    return result;
}

void ec_random_start(ec_random *random, u32 start) {
    random->state = start != 0 ? start : 0x6C616E64;
}

u32 ec_random_next(ec_random *random) {
    u32 x = random->state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return random->state = x;
}

u32 ec_random_below(ec_random *random, u32 limit) {
    return ((ec_random_next(random) >> 16) * limit) >> 16;
}
