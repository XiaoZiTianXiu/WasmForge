// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkInputDeviceRigUnits.h"

#include "Features/IModularFeatures.h"
#include "Roles/LiveLinkInputDeviceRole.h"

#include "ILiveLinkClient.h"
#include "Roles/LiveLinkInputDeviceTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LiveLinkInputDeviceRigUnits)

namespace LiveLinkInputDeviceRigUtils
{

ILiveLinkClient* TryGetLiveLinkClient()
{
	static ILiveLinkClient* LiveLinkClient = []() -> ILiveLinkClient*
	{
		IModularFeatures& ModularFeatures = IModularFeatures::Get();
		if (ModularFeatures.IsModularFeatureAvailable(ILiveLinkClient::ModularFeatureName))
		{
			return static_cast<ILiveLinkClient*>(&ModularFeatures.GetModularFeature<ILiveLinkClient>(ILiveLinkClient::ModularFeatureName));
		}
		return nullptr;
	}();
	return LiveLinkClient;
}

}

FRigUnit_LiveLinkEvaluateInputDeviceValue_Execute()
{
	// Get value by property name from input device gamepad.
	if (ILiveLinkClient* LiveLinkClient = LiveLinkInputDeviceRigUtils::TryGetLiveLinkClient())
	{
		FLiveLinkSubjectFrameData FrameData;
		const bool bHaveFrameData =	LiveLinkClient->EvaluateFrame_AnyThread(SubjectName, ULiveLinkInputDeviceRole::StaticClass(),FrameData);
		if (bHaveFrameData)
		{
			if (FLiveLinkGamepadInputDeviceFrameData* Data = FrameData.FrameData.Cast<FLiveLinkGamepadInputDeviceFrameData>())
			{
				InputDeviceData = *Data;
			}
		}
	}
}
