// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifdef __cplusplus
#include "HLSLTypeAliases.h"
namespace UE::HLSL
{
#endif  // __cplusplus

/** Bias applied to all feedback, allows for negative (mag) levels */
static const int VirtualTextureFeedbackBias = 3;
	
#ifdef __cplusplus
} // namespace
#endif // __cplusplus
