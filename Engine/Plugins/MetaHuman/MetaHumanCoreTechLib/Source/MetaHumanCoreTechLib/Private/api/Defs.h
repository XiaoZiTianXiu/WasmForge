// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(TITAN_NAMESPACE)
#define TITAN_NAMESPACE epic::nls
#endif

#if !defined(TITAN_API_NAMESPACE)
#define TITAN_API_NAMESPACE titan::api
#endif

#ifdef TITAN_STATIC_API
#define TITAN_API
#else
    #ifdef TITAN_DYNAMIC_API
        #if defined(_MSC_VER)
#define TITAN_API __declspec(dllexport)
        #else
#define TITAN_API __attribute__ ((visibility("default")))
        #endif
    #else
        #if defined(_MSC_VER)
#define TITAN_API __declspec(dllimport)
        #else
#define TITAN_API __attribute__ ((visibility("default")))
        #endif
    #endif
#endif

#ifdef __cplusplus
}
#endif
