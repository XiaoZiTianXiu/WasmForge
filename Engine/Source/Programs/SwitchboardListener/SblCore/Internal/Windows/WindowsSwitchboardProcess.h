// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SwitchboardProcess.h"


/** Windows implementation of FSwitchboardProcess. See FGenericSwitchboardProcess for details. */
struct FWindowsSwitchboardProcess : public FGenericSwitchboardProcess
{
public:
	using FGenericSwitchboardProcess::CreateProc;

	static FCreateProcResult CreateProc(const FCreateProcParams& InParams);
};


using FSwitchboardProcess = FWindowsSwitchboardProcess;
