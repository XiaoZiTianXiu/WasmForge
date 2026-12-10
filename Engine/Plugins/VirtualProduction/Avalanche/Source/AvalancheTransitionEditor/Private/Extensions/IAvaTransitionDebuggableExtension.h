// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Debugger/AvaTransitionDebugDefinitions.h"
#include "AvaType.h"

#if UE_AVA_WITH_TRANSITION_DEBUG
struct FAvaTransitionDebugInfo;
#endif

/** Extension for  View Model that can be debugged */
class IAvaTransitionDebuggableExtension
{
public:
	UE_AVA_TYPE(IAvaTransitionDebuggableExtension)

#if UE_AVA_WITH_TRANSITION_DEBUG
	virtual void DebugEnter(const FAvaTransitionDebugInfo& InDebugInfo) = 0;

	virtual void DebugExit(const FAvaTransitionDebugInfo& InDebugInfo) = 0;
#endif
};
