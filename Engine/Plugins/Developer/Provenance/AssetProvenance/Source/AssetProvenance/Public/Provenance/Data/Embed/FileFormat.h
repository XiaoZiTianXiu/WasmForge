// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

namespace UE::AssetProvenance
{
/** A media type and the file extensions it is stored under. */
struct FFileFormat
{
	/** e.g. "image/jpeg". */
	FString MimeType;

	/** Without the leading dot, e.g. { "jpg", "jpeg" }. */
	TArray<FString> Extensions;
};
}
