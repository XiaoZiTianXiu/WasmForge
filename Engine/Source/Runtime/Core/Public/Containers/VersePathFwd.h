// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	VersePath.h: Forward declarations of VersePath-related types
=============================================================================*/

#pragma once

#include "CoreTypes.h"
#include "Containers/StringFwd.h"

class FArchive;
class FString;

namespace UE::Core
{
	class FVersePath;

	[[nodiscard]] bool operator==(const FVersePath& Lhs, const FVersePath& Rhs);
	[[nodiscard]] bool operator!=(const FVersePath& Lhs, const FVersePath& Rhs);

	FArchive& operator<<(FArchive& Ar, FVersePath& VersePath);

	[[nodiscard]] uint32 GetTypeHash(const UE::Core::FVersePath& VersePath);

	[[nodiscard]] CORE_API FString MakeValidVerseIdentifier(FStringView Str);
}
