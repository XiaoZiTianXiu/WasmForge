// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "HAL/Runnable.h"

class FRunnableThread;

class NodeProcessRunnableThread : public FRunnable
{
	public:
		NodeProcessRunnableThread();
		virtual ~NodeProcessRunnableThread();

		// FRunnable functions
		virtual uint32 Run() override;

	protected:
		FRunnableThread* Thread = nullptr;
		bool bStopThread = false;
};
