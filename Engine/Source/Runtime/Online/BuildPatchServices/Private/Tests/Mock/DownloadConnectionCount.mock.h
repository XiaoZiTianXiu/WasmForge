// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Installer/DownloadConnectionCount.h"

enum class EBuildPatchDownloadHealth;

#if WITH_DEV_AUTOMATION_TESTS

namespace BuildPatchServices
{
	class FMockDownloadConnectionCount : public IDownloadConnectionCount
	{
	public:
		FMockDownloadConnectionCount(uint32 InCount)
			: Count(InCount)
		{

		}
		FMockDownloadConnectionCount()
			:Count(8)
		{

		}
		uint32 GetAdjustedCount(uint32 NumProcessing, EBuildPatchDownloadHealth CurrentHealth) { return Count; }
		void SetConnectionScaling(bool bInEnableScaling) { }
	private:
		const uint32 Count;
	};
}

#endif  //WITH_DEV_AUTOMATION_TESTS