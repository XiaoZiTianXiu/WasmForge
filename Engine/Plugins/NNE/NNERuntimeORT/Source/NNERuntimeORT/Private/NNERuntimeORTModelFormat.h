// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Serialization/Archive.h"

namespace UE::NNERuntimeORT::Private
{
	struct FOnnxAdditionalDataDescriptor
	{
		FString Path;
		int64 Offset;
		int64 Size;
	};

	FORCEINLINE FArchive& operator <<(FArchive& Ar, FOnnxAdditionalDataDescriptor& AdditionalDataDescriptor)
	{
		Ar << AdditionalDataDescriptor.Path;
		Ar << AdditionalDataDescriptor.Offset;
		Ar << AdditionalDataDescriptor.Size;
		return Ar;
	}

	struct FOnnxDataDescriptor
	{

		int64 OnnxModelDataSize = 0;
		TArray<FOnnxAdditionalDataDescriptor> AdditionalDataDescriptors;
	};

	FORCEINLINE FArchive& operator <<(FArchive& Ar, FOnnxDataDescriptor& OnnxDataDescriptor)
	{
		Ar << OnnxDataDescriptor.OnnxModelDataSize;
		Ar << OnnxDataDescriptor.AdditionalDataDescriptors;
		return Ar;
	}

} // namespace UE::NNERuntimeORT::Private