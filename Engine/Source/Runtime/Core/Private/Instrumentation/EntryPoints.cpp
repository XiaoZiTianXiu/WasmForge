// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/CoreMiscDefines.h"

// For monolithic build, we include the per module inline only once in the core module.
#if IS_MONOLITHIC && USING_INSTRUMENTATION
#include "Instrumentation/PerModuleInline.inl"
#endif