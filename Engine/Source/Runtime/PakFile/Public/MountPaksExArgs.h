// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Experimental/UnifiedError/UnifiedError.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Templates/ValueOrError.h"

namespace UE
{
	struct FMountPaksExArgs
	{
		struct FMountResult
		{
			// Any pak file that was mounted, may be null on success if an encryption key is pending
			IPakFile* PakFile = nullptr;
		};

		const TCHAR* PakFilePath = nullptr;
		int32 Order = INDEX_NONE;
		FPakMountOptions MountOptions;
		TValueOrError<FMountResult, UE::UnifiedError::FError> Result = MakeValue();
	};
}
