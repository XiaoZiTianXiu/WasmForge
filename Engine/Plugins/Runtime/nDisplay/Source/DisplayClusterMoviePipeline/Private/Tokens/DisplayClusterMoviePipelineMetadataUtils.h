// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::DisplayClusterMoviePipeline
{
	/** Adds <InKeyPrefix>/x, /y, /z. */
	inline void AddVectorMetadata(TMap<FString, FString>& InOutMetadata, const FString& InKeyPrefix, const FVector& InVector)
	{
		InOutMetadata.Add(InKeyPrefix + TEXT("/x"), FString::SanitizeFloat(InVector.X));
		InOutMetadata.Add(InKeyPrefix + TEXT("/y"), FString::SanitizeFloat(InVector.Y));
		InOutMetadata.Add(InKeyPrefix + TEXT("/z"), FString::SanitizeFloat(InVector.Z));
	}

	/** Adds <InKeyPrefix>/pitch, /yaw, /roll. */
	inline void AddRotatorMetadata(TMap<FString, FString>& InOutMetadata, const FString& InKeyPrefix, const FRotator& InRotator)
	{
		InOutMetadata.Add(InKeyPrefix + TEXT("/pitch"), FString::SanitizeFloat(InRotator.Pitch));
		InOutMetadata.Add(InKeyPrefix + TEXT("/yaw"), FString::SanitizeFloat(InRotator.Yaw));
		InOutMetadata.Add(InKeyPrefix + TEXT("/roll"), FString::SanitizeFloat(InRotator.Roll));
	}

	/** Adds <InKeyPrefix>/x, /y, /width, /height. */
	inline void AddRectMetadata(TMap<FString, FString>& InOutMetadata, const FString& InKeyPrefix, const FIntRect& InRect)
	{
		InOutMetadata.Add(InKeyPrefix + TEXT("/x"), FString::FromInt(InRect.Min.X));
		InOutMetadata.Add(InKeyPrefix + TEXT("/y"), FString::FromInt(InRect.Min.Y));
		InOutMetadata.Add(InKeyPrefix + TEXT("/width"), FString::FromInt(InRect.Width()));
		InOutMetadata.Add(InKeyPrefix + TEXT("/height"), FString::FromInt(InRect.Height()));
	}
} //~ namespace UE::DisplayClusterMoviePipeline
