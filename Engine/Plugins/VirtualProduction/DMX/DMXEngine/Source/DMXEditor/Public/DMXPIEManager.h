// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


class FDMXPIEManager
{
public:
	/** Constructor */
	FDMXPIEManager();

	/** Destructor */
	~FDMXPIEManager();

private:
	/** Called when play in editor starts */
	void OnBeginPIE(const bool bIsSimulating);

	/** Called when play in editor ends */
	void OnEndPIE(const bool bIsSimulating);
};
