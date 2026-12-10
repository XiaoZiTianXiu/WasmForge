// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RivermaxTypes.h"

#include "RivermaxUtils.h"

namespace UE::RivermaxCore
{
	FRivermaxAncOutputOptions::FRivermaxAncOutputOptions(uint8 InDID, uint8 InSDID)
	{
		using namespace UE::RivermaxCore::Private::Utils;
		DID = MakeDataIdentificationWord(InDID);
		SDID = MakeDataIdentificationWord(InSDID);
		DIDRaw = InDID;
		SDIDRaw = InSDID;
		Port = 50010;
	}
}