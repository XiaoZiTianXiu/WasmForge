// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PosixOS/PosixOSSwitchboardCredential.h"


namespace UE::SwitchboardListener
{
	inline ICredentialManager& ICredentialManager::GetPlatformCredentialManager()
	{
		using namespace UE::SwitchboardListener::Private;
		static FPosixCredentialManager CredentialManager;
		return CredentialManager;
	}
};
