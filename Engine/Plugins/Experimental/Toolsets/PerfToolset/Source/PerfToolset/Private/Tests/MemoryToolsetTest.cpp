// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "MemoryToolset.h"
#include "Misc/AutomationTest.h"

BEGIN_DEFINE_SPEC(FMemoryToolsetSpec,
	"AIAssistant.Toolsets.PerfToolset.MemoryToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FMemoryToolsetSpec)

void FMemoryToolsetSpec::Define()
{
	Describe(TEXT("GetProcessMemory"), [this]()
	{
		It(TEXT("reports the memory used by this process"), [this]()
		{
			const FProcessMemoryStats Stats = UMemoryToolset::GetProcessMemory();
			TestTrue(TEXT("UsedPhysicalBytes is positive"), Stats.UsedPhysicalBytes > 0);
			TestTrue(TEXT("UsedVirtualBytes is positive"), Stats.UsedVirtualBytes > 0);
			TestTrue(TEXT("TotalPhysicalBytes is positive"), Stats.TotalPhysicalBytes > 0);
		});

		It(TEXT("reports peaks no lower than current usage"), [this]()
		{
			const FProcessMemoryStats Stats = UMemoryToolset::GetProcessMemory();
			TestTrue(TEXT("PeakUsedPhysicalBytes >= UsedPhysicalBytes"), Stats.PeakUsedPhysicalBytes >= Stats.UsedPhysicalBytes);
			TestTrue(TEXT("PeakUsedVirtualBytes >= UsedVirtualBytes"), Stats.PeakUsedVirtualBytes >= Stats.UsedVirtualBytes);
			TestTrue(TEXT("PeakUsedPrivatePhysicalBytes >= UsedPrivatePhysicalBytes"), Stats.PeakUsedPrivatePhysicalBytes >= Stats.UsedPrivatePhysicalBytes);
		});

		It(TEXT("reports available physical memory within the machine total"), [this]()
		{
			const FProcessMemoryStats Stats = UMemoryToolset::GetProcessMemory();
			TestTrue(TEXT("AvailablePhysicalBytes <= TotalPhysicalBytes"), Stats.AvailablePhysicalBytes <= Stats.TotalPhysicalBytes);
		});
	});
}

#endif
