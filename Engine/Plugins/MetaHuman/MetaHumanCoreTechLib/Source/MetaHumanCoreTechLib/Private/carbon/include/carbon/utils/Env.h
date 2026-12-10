// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <carbon/Common.h>

CARBON_NAMESPACE_BEGIN(TITAN_NAMESPACE)

//! Sets the environment variable @p varname to @p value
bool SetEnv(const char* varname, const char* value);

CARBON_NAMESPACE_END(TITAN_NAMESPACE)
