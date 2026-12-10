// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VirtualValueBundle_SystemOutput.h"

#include "Graph/UAFSystemOutputComponent.h"
#include "Module/UAFWeakSystemReference.h"
#include "UAF/ValueRuntime/ValueBundle.h"

namespace UE::UAF
{

const FAnimNextGraphLODPose* FVirtualValueBundle_SystemOutput::GetLODPose() const
{
	ReadSystemOutput();

	return &CachedPose;
}

const FPoseValueBundleSnapshot* FVirtualValueBundle_SystemOutput::GetValueBundleSnapshot() const
{
	ReadSystemOutput();

	// TODO: Implement this for value runtime
	return nullptr;
}

void FVirtualValueBundle_SystemOutput::ReadSystemOutput() const
{
	// TODO: Implement this for value runtime
	const bool bReadComponent = SystemReference.ReadComponent<FUAFSystemOutputComponent>([this](TConstStructView<FUAFSystemOutputComponent> InStructView)
	{
		InStructView.Get<FUAFSystemOutputComponent>().RefreshPoseCopy(SerialNumber, CachedPose);
	});

	// With no system or no output component, nothing keeps the reference pose of CachedPose alive.
	if (!bReadComponent)
	{
		CachedPose = FAnimNextGraphLODPose();
		SerialNumber = 0;
	}
}

}

void FUAFValueBundle::SetAsSystemOutput(const FUAFWeakSystemReference& InSystemReference)
{
	SetAs<UE::UAF::FVirtualValueBundle_SystemOutput>(InSystemReference);
}
