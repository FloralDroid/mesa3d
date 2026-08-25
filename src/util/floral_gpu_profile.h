/*
 * Copyright 2026 FloralDroid
 *
 * Licensed under the MIT License.
 */

#ifndef MESA_UTIL_FLORAL_GPU_PROFILE_H
#define MESA_UTIL_FLORAL_GPU_PROFILE_H

#include <stdbool.h>

enum floral_gpu_profile_model {
   FLORAL_GPU_PROFILE_NONE = 0,
   FLORAL_GPU_PROFILE_ADRENO_530,
   FLORAL_GPU_PROFILE_ADRENO_640,
   FLORAL_GPU_PROFILE_ADRENO_740,
};

struct floral_gpu_profile {
   enum floral_gpu_profile_model model;
   const char *renderer;
   unsigned max_texture_2d;
   unsigned max_texture_3d_levels;
   unsigned max_texture_array_layers;
   unsigned max_render_targets;
};

const struct floral_gpu_profile *floral_gpu_profile_get(void);
const char *floral_gpu_profile_renderer(void);

#endif
