// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IModularFeature.h"
#include "Features/IModularFeatures.h"
#include "ARSessionConfig.h"
#include "Serialization/Archive.h"
#include "Containers/UnrealString.h"

class IARSessionConfigCookSupport : public IModularFeature
{
public:
	static FName GetModularFeatureName()
	{
		static FName FeatureName = FName("ARSessionConfigCookingSupport");
		return FeatureName;
	}

	virtual void OnSerializeSessionConfig(UARSessionConfig* SessionConfig, FArchive& Ar, TArray<uint8>& SerializedARCandidateImageDatabase) = 0;
};
