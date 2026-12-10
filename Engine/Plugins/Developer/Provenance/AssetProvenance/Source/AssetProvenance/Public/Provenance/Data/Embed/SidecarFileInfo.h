// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::AssetProvenance
{
/** What a standard recommends naming and labelling its sidecar files. */
struct FSidecarFileInfo
{
	/** Without the leading dot, e.g. "c2pa". */
	FString FileExtension;

	/** e.g. "application/c2pa". */
	FString MimeType;
};
}
