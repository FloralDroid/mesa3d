/*
 * Copyright 2026 FloralDroid
 *
 * Licensed under the MIT License.
 */

#include "floral_gpu_profile.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#if defined(__ANDROID__)
#include <sys/system_properties.h>
#define FLORAL_GPU_PROFILE_VALUE_MAX PROP_VALUE_MAX
#else
#define FLORAL_GPU_PROFILE_VALUE_MAX 64
#endif

static const struct floral_gpu_profile profile_530 = {
   FLORAL_GPU_PROFILE_ADRENO_530,
   "Adreno (TM) 530",
   16384,
   12,
   2048,
   8,
};

static const struct floral_gpu_profile profile_640 = {
   FLORAL_GPU_PROFILE_ADRENO_640,
   "Adreno (TM) 640",
   16384,
   12,
   2048,
   8,
};

static const struct floral_gpu_profile profile_740 = {
   FLORAL_GPU_PROFILE_ADRENO_740,
   "Adreno (TM) 740",
   16384,
   12,
   2048,
   8,
};

static const struct floral_gpu_profile profile_none = {
   FLORAL_GPU_PROFILE_NONE,
   NULL,
   0,
   0,
   0,
   0,
};

static pthread_once_t profile_once = PTHREAD_ONCE_INIT;
static char profile_value[FLORAL_GPU_PROFILE_VALUE_MAX];

static void
floral_gpu_profile_initialize(void)
{
#if defined(__ANDROID__)
   __system_property_get("ro.boot.floral_gpu_model", profile_value);
#else
   const char *environment = getenv("FLORAL_GPU_PROFILE");
   if (environment != NULL)
      strncpy(profile_value, environment, sizeof(profile_value) - 1);
#endif
   profile_value[sizeof(profile_value) - 1] = '\0';
}

static const char *
floral_gpu_profile_name(void)
{
   pthread_once(&profile_once, floral_gpu_profile_initialize);
   return profile_value;
}

const struct floral_gpu_profile *
floral_gpu_profile_get(void)
{
   const char *name = floral_gpu_profile_name();

   if (strstr(name, "530") != NULL)
      return &profile_530;
   if (strstr(name, "640") != NULL)
      return &profile_640;
   if (strstr(name, "740") != NULL)
      return &profile_740;
   return &profile_none;
}

const char *
floral_gpu_profile_renderer(void)
{
   const struct floral_gpu_profile *profile = floral_gpu_profile_get();
   return profile->renderer;
}
