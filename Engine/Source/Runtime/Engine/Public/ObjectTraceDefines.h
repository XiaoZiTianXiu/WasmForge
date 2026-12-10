// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Trace/Config.h"

#ifndef OBJECT_TRACE_ENABLED
#define OBJECT_TRACE_ENABLED ((UE_TRACE_ENABLED && !IS_PROGRAM && !UE_BUILD_SHIPPING) || UE_TRACE_MINIMAL_ENABLED)
#endif
