// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// How the device suites open their device, and what they ask of its
// adapter: the driver a cell names in MVFX_RHI_REQUIRED, and the card a run
// names in MVFX_RHI_ADAPTER. With a file named in MVFX_RHI_PIPELINE_CACHE, a
// suite's device takes the pipelines the last one left there and leaves its
// own: NVIDIA's Vulkan driver compiles the kernels anew in every process,
// five minutes on a core.

#ifndef MAUL_VFX_TEST_RHI_DRIVER_H
#define MAUL_VFX_TEST_RHI_DRIVER_H

#include "maul-rhi/device.h"
#include "maul-rhi/instance.h"
#include "maul-rhi/pipeline.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The driver MVFX_RHI_REQUIRED names, "vulkan", "d3d12" or "metal", into
// *driver,
// and *required whether it is set; false for any other value, which fails
// the run, so that a typo cannot turn the driver check off.
static inline bool RequiredDriver(bool* required, mrhiDriverKind* driver)
{
    const char* value = getenv("MVFX_RHI_REQUIRED");
    *required = value != NULL;
    *driver = mrhi_driverVulkan;
    if (value == NULL || strcmp(value, "vulkan") == 0)
    {
        return true;
    }
    if (strcmp(value, "d3d12") == 0)
    {
        *driver = mrhi_driverD3d12;
        return true;
    }
    if (strcmp(value, "metal") == 0)
    {
        *driver = mrhi_driverMetal;
        return true;
    }
    printf("FAIL: MVFX_RHI_REQUIRED is \"%s\", which names no driver: set it to vulkan, "
           "d3d12 or metal, or leave it unset\n",
           value);
    return false;
}

// Whether the adapter is the driver MVFX_RHI_REQUIRED names, so that a cell
// meant for one driver cannot pass on another; any adapter when it is not
// set, none when it names no driver.
static inline bool IsRequiredDriver(mrhiInstance* instance, mrhiAdapterId adapter)
{
    bool required = false;
    mrhiDriverKind driver;
    if (!RequiredDriver(&required, &driver))
    {
        return false;
    }
    if (!required)
    {
        return true;
    }
    mrhiAdapterInfo info;
    if (mrhiAdapter_GetInfo(instance, adapter, &info) != mrhi_success || info.driver != driver)
    {
        printf("FAIL: the adapter is not the %s driver's, which MVFX_RHI_REQUIRED names\n",
               driver == mrhi_driverVulkan  ? "vulkan"
               : driver == mrhi_driverD3d12 ? "d3d12"
                                            : "metal");
        return false;
    }
    return true;
}

// Whether an adapter's name, which no NUL ends, holds a text.
static inline bool NameHolds(const mrhiAdapterInfo* info, const char* text)
{
    size_t length = strlen(text);
    for (size_t at = 0; at + length <= info->nameLength; ++at)
    {
        if (memcmp(info->name + at, text, length) == 0)
        {
            return true;
        }
    }
    return false;
}

// The first of the adapters, or with MVFX_RHI_ADAPTER set the first whose
// name holds it, so that a run can leave a card alone; false without one.
static inline bool ChooseAdapter(mrhiInstance* instance, const mrhiAdapterId* found, size_t count,
                                 mrhiAdapterId* adapter)
{
    const char* asked = getenv("MVFX_RHI_ADAPTER");
    for (size_t i = 0; i < count; ++i)
    {
        mrhiAdapterInfo info;
        if (asked == NULL || (mrhiAdapter_GetInfo(instance, found[i], &info) == mrhi_success &&
                              NameHolds(&info, asked)))
        {
            *adapter = found[i];
            return true;
        }
    }
    return false;
}

// The pipeline cache in the file MVFX_RHI_PIPELINE_CACHE names, with its
// size; NULL without one. The caller frees it. The device checks what it
// holds and ignores another driver's or a damaged one.
static inline void* ReadPipelineCache(size_t* sizeOut)
{
    *sizeOut = 0;
    const char* path = getenv("MVFX_RHI_PIPELINE_CACHE");
    FILE* file = path != NULL ? fopen(path, "rb") : NULL;
    if (file == NULL)
    {
        return NULL;
    }
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : 0;
    void* bytes = size > 0 && fseek(file, 0, SEEK_SET) == 0 ? malloc((size_t)size) : NULL;
    if (bytes != NULL && fread(bytes, 1, (size_t)size, file) == (size_t)size)
    {
        *sizeOut = (size_t)size;
    }
    (void)fclose(file);
    if (*sizeOut == 0)
    {
        free(bytes);
        return NULL;
    }
    return bytes;
}

// Leaves the device's pipelines in the file MVFX_RHI_PIPELINE_CACHE names,
// for the next suite's device; nothing without one. A cache not written
// only costs time, so it fails no test.
static inline void WritePipelineCache(mrhiDevice* device)
{
    const char* path = getenv("MVFX_RHI_PIPELINE_CACHE");
    size_t size = 0;
    if (path == NULL || device == NULL ||
        mrhiDevice_GetPipelineCache(device, NULL, 0, &size) != mrhi_success || size == 0)
    {
        return;
    }
    void* bytes = malloc(size);
    FILE* file =
        bytes != NULL && mrhiDevice_GetPipelineCache(device, bytes, size, &size) == mrhi_success
            ? fopen(path, "wb")
            : NULL;
    if (file != NULL)
    {
        (void)fwrite(bytes, 1, size, file);
        (void)fclose(file);
        printf("pipeline cache: %zu bytes written\n", size);
    }
    free(bytes);
}

// Opens a device as def asks on the first adapter the instance's drivers
// find that MVFX_RHI_ADAPTER lets it take, software ones allowed: 0 with
// *instance, *adapter and *device made; 77 when the search succeeds and
// finds no adapter, so the test skips, unless MVFX_RHI_REQUIRED or
// MVFX_RHI_ADAPTER is set (1); 1 when MVFX_RHI_REQUIRED names no driver
// (before any search, so with or without an adapter), the instance is not
// made, the search fails, no adapter's name holds MVFX_RHI_ADAPTER, the
// adapter is not the driver MVFX_RHI_REQUIRED names, or its device is not
// made. Each result but 0 says why. The caller destroys what was made,
// whatever the result.
static inline int OpenDevice(mrhiDeviceDef def, mrhiInstance** instance, mrhiAdapterId* adapter,
                             mrhiDevice** device)
{
    *instance = NULL;
    *device = NULL;
    bool required = false;
    mrhiDriverKind driver;
    if (!RequiredDriver(&required, &driver))
    {
        return 1;
    }
    mrhiInstanceDef instanceDef = mrhiDefaultInstanceDef();
    mrhiResult made = mrhiCreateInstance(&instanceDef, instance);
    if (made != mrhi_success)
    {
        printf("FAIL: the instance was not made: %s\n", mrhiGetResultName(made));
        return 1;
    }
    mrhiAdapterRequestDef search = mrhiDefaultAdapterRequestDef();
    search.allowSoftware = true;
    mrhiRequestId request;
    mrhiInstanceNotification record = {0};
    enum
    {
        MOST_ADAPTERS = 16
    };
    mrhiAdapterId ids[MOST_ADAPTERS];
    size_t count = 0;
    mrhiResult found = mrhiInstance_RequestAdapters(*instance, &search, &request);
    found = found == mrhi_success ? mrhiInstance_TakeNotification(*instance, &record) : found;
    found = found == mrhi_success ? record.outcome : found;
    found = found == mrhi_success ? mrhiInstance_GetAdapters(*instance, ids, MOST_ADAPTERS, &count)
                                  : found;
    if (found != mrhi_success)
    {
        printf("FAIL: the adapter search failed: %s\n", mrhiGetResultName(found));
        return 1;
    }
    const char* asked = getenv("MVFX_RHI_ADAPTER");
    count = count < MOST_ADAPTERS ? count : MOST_ADAPTERS;
    if (!ChooseAdapter(*instance, ids, count, adapter))
    {
        if (asked != NULL)
        {
            printf("FAIL: no adapter's name holds \"%s\", which MVFX_RHI_ADAPTER asks for\n",
                   asked);
            return 1;
        }
        if (required)
        {
            printf("FAIL: no adapter, and MVFX_RHI_REQUIRED is set\n");
            return 1;
        }
        printf("SKIP: no adapter\n");
        // hygiene: no device here, and no cell requires one
        return 77;
    }
    if (!IsRequiredDriver(*instance, *adapter))
    {
        return 1;
    }
    def.adapter = *adapter;
    void* cache = ReadPipelineCache(&def.pipelineCacheBytes);
    def.pipelineCache = cache;
    mrhiResult opened = mrhiCreateDevice(*instance, &def, device, &request);
    free(cache);
    opened = opened == mrhi_success ? mrhiInstance_TakeNotification(*instance, &record) : opened;
    opened = opened == mrhi_success ? record.outcome : opened;
    if (opened != mrhi_success)
    {
        printf("FAIL: the adapter's device was not made: %s\n", mrhiGetResultName(opened));
        return 1;
    }
    return 0;
}

#endif // MAUL_VFX_TEST_RHI_DRIVER_H
