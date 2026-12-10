// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Asio.h"
#include "Foundation.h"

#include <thread>

////////////////////////////////////////////////////////////////////////////////
class FAsioContext
{
public:
							FAsioContext(int32 ThreadCount);
							~FAsioContext();
	asio::io_context&		Get();
	void					Start();
	void					Stop(bool bWait=false);
	void					Wait();

private:
	asio::io_context*		IoContext;
	TArray<std::thread>		ThreadPool;
	bool					bRunning = false;
};

/* vim: set noexpandtab : */
