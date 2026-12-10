// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FRDGTexture;


/*
 * A container to pass PQ coding & decoding parameters
 */
struct FDisplayClusterShaderParameters_MediaPQ
{
	/** Source texture for coding/decoding */
	FRDGTexture* InputTexture = nullptr;

	/** Source texture sub-region */
	FIntRect InputRect = { FIntPoint::ZeroValue, FIntPoint::ZeroValue };

	/** Output texture for coding/decoding */
	FRDGTexture* OutputTexture = nullptr;

	/** Output texture sub-region */
	FIntRect OutputRect = { FIntPoint::ZeroValue, FIntPoint::ZeroValue };
};
