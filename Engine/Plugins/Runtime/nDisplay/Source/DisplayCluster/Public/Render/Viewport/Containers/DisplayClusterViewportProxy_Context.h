// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
* The viewport proxy context (rendering thread data)
*/
struct FDisplayClusterViewportProxy_Context
{
	// The number of context
	uint32  ContextNum = 0;

	// Profile description from ViewFamily
	FString ViewFamilyProfileDescription;
};
