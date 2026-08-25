/*
 * Copyright 2026 FloralDroid
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>

#include "util/floral_gpu_profile.h"

int
main(void)
{
   const struct floral_gpu_profile *profile = floral_gpu_profile_get();
   if (profile->model == FLORAL_GPU_PROFILE_NONE || profile->renderer == NULL)
      return 1;
   puts(profile->renderer);
   return 0;
}
