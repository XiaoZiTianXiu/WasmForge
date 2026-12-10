// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "MultilayerProjector.generated.h"

struct FCustomizableObjectInstanceDescriptor;
class UCustomizableObjectInstance;
struct FMultilayerProjector;


/** Data structure representing a Multilayer Projector Layer.
 *
 * This struct is not actually saved, its values are obtained from the Instance Parameters. */
USTRUCT(BlueprintType)
struct FMultilayerProjectorLayer
{
	GENERATED_BODY()
	
	/** Multilayer projectors are no longer supported. Does nothing. */
	UE_DEPRECATED(5.9, "Multilayer projectors rely on ranges, which are no longer supported. This function has no effect.")
	void Read(const FCustomizableObjectInstanceDescriptor& Descriptor, const FString& ParamName, int32 Index);

	/** Multilayer projectors are no longer supported. Does nothing. */
	UE_DEPRECATED(5.9, "Multilayer projectors rely on ranges, which are no longer supported. This function has no effect.")
	void Write(FCustomizableObjectInstanceDescriptor& Descriptor, const FString& ParamName, int32 Index) const;
	
	/** Layer position. */
	FVector Position;

	/** Layer direction vector. */
	FVector Direction;

	/** Layer up direction vector. */
	FVector Up;

	/** Layer scale. */
	FVector Scale;

	/** Layer angle. */
	float Angle;

	/** Layer selected image. */
	FString Image;	

	/** Layer image opacity. */
	float Opacity;
};


uint32 GetTypeHash(const FMultilayerProjectorLayer& Key);

