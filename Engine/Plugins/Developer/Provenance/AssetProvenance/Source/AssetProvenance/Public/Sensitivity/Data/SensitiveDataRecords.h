// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Sensitivity/Data/SensitiveRecord_Blob.h"
#include "Sensitivity/Data/SensitiveRecord_String.h"

namespace UE::AssetProvenance::Sensitivity
{
/** One batch of sensitive data, stored or retrieved together. */
struct FSensitiveDataRecords
{
	/** Text values, such as prompts. */
	TArray<FSensitiveRecord_String> Strings;

	/** Binary values, such as custom data. */
	TArray<FSensitiveRecord_Blob> Blobs;
};
}
