// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include <memory>

namespace uba
{
	class Visualizer;
	class Logger;
	// Explicit test mode only. Each producer is an independent process publishing
	// real UBA mappings through the real channel and fd-transfer server.
	int RunLinuxTraceProducer(const char* channel);
	class LinuxLiveTraceTest
	{
	public:
		explicit LinuxLiveTraceTest(const char* channel);
		~LinuxLiveTraceTest();
		bool Tick(Visualizer& view, Logger& logger, bool& finished);
	private:
		struct Impl;
		std::unique_ptr<Impl> m_impl;
	};
}
