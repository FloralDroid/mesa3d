/*
 * Mesa 3-D graphics library
 *
 * Copyright (C) 2023 Roman Stratiienko (r.stratiienko@gmail.com)
 * SPDX-License-Identifier: MIT
 */

#include "u_gralloc_libdrm.h"

#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <hardware/gralloc.h>

#include "util/log.h"
#include "util/u_memory.h"

#include "u_gralloc_internal.h"

/* Despite minigbm becoming standard gralloc for many distributions, some
 * users still rely on legacy grallocs, like gbm_gralloc that use a native
 * handle header that is located at libdrm/android/gralloc_handle.h.
 * Using this gralloc is not recommended for new distributions.
 */

struct libdrm_gralloc {
   struct u_gralloc base;
   gralloc_module_t *gralloc_module;
   struct u_gralloc *fallback_gralloc;
};

static const char gbm_gralloc_module_name[] = "GBM Memory Allocator";

/* Keep this optional wire format local to Mesa so the gralloc integration does
 * not introduce a build-time dependency on the Floral headers. */
#define FLORAL_GRALLOC_MODULE_PERFORM_GET_BUFFER_METADATA 0x464c0001
#define FLORAL_GRALLOC_BUFFER_METADATA_VERSION_1 1
#define FLORAL_GRALLOC_BUFFER_METADATA_V1_SIZE 256
#define FLORAL_GRALLOC_BUFFER_METADATA_FLAG_DRM_PRIME (1U << 0)
#define FLORAL_GRALLOC_BUFFER_MAX_DRM_OBJECTS 4
#define FLORAL_GRALLOC_BUFFER_MAX_DRM_PLANES 4

struct floral_gralloc_drm_object_v1 {
   uint32_t fd_index;
   uint32_t flags;
   uint64_t size;
   uint64_t modifier;
};

struct floral_gralloc_drm_plane_v1 {
   uint32_t object_index;
   uint32_t reserved_0;
   uint64_t offset;
   uint64_t pitch;
};

struct floral_gralloc_buffer_metadata_v1 {
   uint32_t struct_size;
   uint32_t version;
   uint32_t flags;
   uint32_t width;
   uint32_t height;
   uint32_t layers;
   int32_t format;
   uint32_t stride;
   uint64_t usage;
   uint64_t buffer_id;
   uint32_t drm_format;
   uint32_t drm_object_count;
   uint32_t drm_plane_count;
   uint32_t reserved_0;
   struct floral_gralloc_drm_object_v1 drm_objects[FLORAL_GRALLOC_BUFFER_MAX_DRM_OBJECTS];
   struct floral_gralloc_drm_plane_v1 drm_planes[FLORAL_GRALLOC_BUFFER_MAX_DRM_PLANES];
};

_Static_assert(sizeof(struct floral_gralloc_buffer_metadata_v1) ==
                  FLORAL_GRALLOC_BUFFER_METADATA_V1_SIZE,
               "Floral gralloc metadata ABI layout changed");

static int
get_floral_buffer_info(struct libdrm_gralloc *gr,
                       struct u_gralloc_buffer_handle *hnd,
                       struct u_gralloc_buffer_basic_info *out)
{
   const native_handle_t *handle = hnd->handle;
   struct floral_gralloc_buffer_metadata_v1 info = {0};

   if (!gr->gralloc_module->perform || !handle || handle->numFds < 0 ||
       handle->numFds > FLORAL_GRALLOC_BUFFER_MAX_DRM_OBJECTS)
      return -ENOTSUP;

   info.struct_size = sizeof(info);
   info.version = FLORAL_GRALLOC_BUFFER_METADATA_VERSION_1;
   if (gr->gralloc_module->perform(
          gr->gralloc_module, FLORAL_GRALLOC_MODULE_PERFORM_GET_BUFFER_METADATA,
          hnd->handle, &info) != 0)
      return -ENOTSUP;

   if (info.struct_size != sizeof(info) ||
       info.version != FLORAL_GRALLOC_BUFFER_METADATA_VERSION_1 ||
       !(info.flags & FLORAL_GRALLOC_BUFFER_METADATA_FLAG_DRM_PRIME) ||
       info.drm_format == 0 || info.drm_object_count == 0 ||
       info.drm_object_count > FLORAL_GRALLOC_BUFFER_MAX_DRM_OBJECTS ||
       info.drm_plane_count == 0 ||
       info.drm_plane_count > FLORAL_GRALLOC_BUFFER_MAX_DRM_PLANES)
      return -EINVAL;

   for (unsigned i = 0; i < info.drm_object_count; ++i) {
      const struct floral_gralloc_drm_object_v1 *object =
         &info.drm_objects[i];
      if (object->fd_index >= (unsigned)handle->numFds ||
          object->modifier != info.drm_objects[0].modifier)
         return -EINVAL;
   }

   out->drm_fourcc = info.drm_format;
   out->modifier = info.drm_objects[0].modifier;
   out->num_planes = info.drm_plane_count;
   for (unsigned i = 0; i < info.drm_plane_count; ++i) {
      const struct floral_gralloc_drm_plane_v1 *plane = &info.drm_planes[i];
      if (plane->object_index >= info.drm_object_count ||
          plane->offset > INT_MAX || plane->pitch > INT_MAX)
         return -EINVAL;

      out->fds[i] = handle->data[
         info.drm_objects[plane->object_index].fd_index];
      out->offsets[i] = (int)plane->offset;
      out->strides[i] = (int)plane->pitch;
   }

   return 0;
}

static int
get_buffer_info(struct u_gralloc *gralloc,
                struct u_gralloc_buffer_handle *hnd,
                struct u_gralloc_buffer_basic_info *out)
{
   struct libdrm_gralloc *gr = (struct libdrm_gralloc *)gralloc;
   struct gralloc_handle_t *handle = (struct gralloc_handle_t *)hnd->handle;
   assert(handle->base.numFds == GRALLOC_HANDLE_NUM_FDS);
   assert(handle->base.numInts == GRALLOC_HANDLE_NUM_INTS);
   assert(handle->magic == GRALLOC_HANDLE_MAGIC);

   int ret = get_floral_buffer_info(gr, hnd, out);
   if (ret == 0)
      return 0;
   if (ret != -ENOTSUP)
      return ret;

   if (handle->version != GRALLOC_HANDLE_VERSION)
      mesa_loge("Unexpected gralloc handle version %d", handle->version);

   assert(handle->version == GRALLOC_HANDLE_VERSION);

   /* Query basic information using fallback gralloc */
   ret = u_gralloc_get_buffer_basic_info(gr->fallback_gralloc, hnd, out);
   if (ret)
      return ret;

   /* Fill the known data using libdrm gralloc handle */
   out->modifier = handle->modifier;
   out->strides[0] = handle->stride;

   return 0;
}

static int
destroy(struct u_gralloc *gralloc)
{
   struct libdrm_gralloc *gr = (struct libdrm_gralloc *)gralloc;
   if (gr->gralloc_module)
      dlclose(gr->gralloc_module->common.dso);

   if (gr->fallback_gralloc)
      gr->fallback_gralloc->ops.destroy(gr->fallback_gralloc);

   FREE(gr);

   return 0;
}

struct u_gralloc *
u_gralloc_libdrm_create()
{
   struct libdrm_gralloc *gr = CALLOC_STRUCT(libdrm_gralloc);
   int err = 0;

   err = hw_get_module(GRALLOC_HARDWARE_MODULE_ID,
                       (const hw_module_t **)&gr->gralloc_module);

   if (err)
      goto fail;

   if (strcmp(gr->gralloc_module->common.name, gbm_gralloc_module_name) != 0)
      goto fail;

   gr->base.ops.get_buffer_basic_info = get_buffer_info;
   gr->base.ops.destroy = destroy;

   mesa_logw("Using gralloc header from libdrm/android/gralloc_handle.h. "
             " This is not recommended for new distributions. "
             " Initializing a fallback gralloc as a helper:");

   gr->fallback_gralloc = u_gralloc_fallback_create();

   return &gr->base;

fail:
   destroy(&gr->base);

   return NULL;
}
