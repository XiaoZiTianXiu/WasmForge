// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/DateTime.h"
#include "Misc/Optional.h"

namespace UE::FileUtilities
{
struct FZipFileMetaData
{
	/** The timestamp of the file, if available. */
	TOptional<FDateTime> Timestamp;
};
}
