// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <CoreMinimal.h>

namespace ElectraCDM
{


enum class ECDMError
{
	Success,
	Failure,
	NotSupported,
	CipherModeMismatch
};


enum class ECDMState
{
	Idle,
	WaitingForKey,
	Ready,
	InvalidKey,
	KeyExpired,
	ConfigurationError
};


}

