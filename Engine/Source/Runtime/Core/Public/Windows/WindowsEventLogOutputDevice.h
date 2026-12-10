// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/OutputDevice.h"
#include "Windows/MinimalWindowsApi.h"

class FName;

/**
 * Output device that writes to Windows Event Log
 */
class FWindowsEventLogOutputDevice
	: public FOutputDevice
{
	/** Handle to the event log object */
	Windows::HANDLE EventLog;

public:
	/**
	 * Constructor, initializing member variables
	 */
	CORE_API FWindowsEventLogOutputDevice();

	/** Destructor that cleans up any remaining resources */
	CORE_API virtual ~FWindowsEventLogOutputDevice();

	CORE_API virtual void Serialize(const TCHAR* Buffer, ELogVerbosity::Type Verbosity, const class FName& Category) override;
	
	/** Does nothing */
	CORE_API virtual void Flush(void);

	/**
	 * Closes any event log handles that are open
	 */
	CORE_API virtual void TearDown(void);
};
