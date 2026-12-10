// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDTF/DMXGDTFVersion.h"

namespace UE::DMX::GDTF
{
	const FString FDMXGDTFVersion::GetMajorVersionAsString()
	{
		return FString::FromInt(FDMXGDTFVersion::MajorVersion);
	}

	const FString FDMXGDTFVersion::GetMinorVersionAsString()
	{
		return FString::FromInt(FDMXGDTFVersion::MinorVersion);
	}

	const FString FDMXGDTFVersion::GetAsString()
	{
		return GetMajorVersionAsString() + TEXT(".") + GetMinorVersionAsString();
	}
}
