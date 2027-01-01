// SPDX-License-Identifier: BSD-2-Clause
// Copyright © 2021 Billy Laws
// Changed for RocsU Native: the hooks for files and for the graphics chip's memory are gone.

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <android/dlext.h>

void init_hook_param(const void *param);

void *hook_android_dlopen_ext(const char *filename, int flags, const android_dlextinfo *extinfo);

void *hook_android_load_sphal_library(const char *filename, int flags);

#ifdef __cplusplus
}
#endif

