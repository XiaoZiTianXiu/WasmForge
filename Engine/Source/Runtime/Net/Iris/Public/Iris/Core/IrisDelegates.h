// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"


class UReplicationSystem;

namespace UE::Net
{

DECLARE_MULTICAST_DELEGATE_OneParam(FIrisCriticalErrorDetected, UReplicationSystem*);

class FIrisDelegates
{
public:
	IRISCORE_API static FIrisCriticalErrorDetected& GetCriticalErrorDetectedDelegate();
};

	
	

} // end namespace UE::Net

