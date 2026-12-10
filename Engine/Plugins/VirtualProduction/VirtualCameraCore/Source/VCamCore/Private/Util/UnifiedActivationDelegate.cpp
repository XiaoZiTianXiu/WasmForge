// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Util/UnifiedActivationDelegate.h"

namespace UE::VCamCore
{
	FVCamCoreChangeActivationResult FUnifiedActivationDelegate::Execute(const FVCamCoreChangeActivationArgs& Args) const
	{
		switch (VariantDelegate.GetIndex())
		{
		case FActivationDelegateVariant::IndexOfType<FCanChangeActiviationVCamDelegate>():
			{
				const FCanChangeActiviationVCamDelegate& Delegate = VariantDelegate.Get<FCanChangeActiviationVCamDelegate>();
				return Delegate.IsBound() ? Delegate.Execute(Args) : FVCamCoreChangeActivationResult{};
			}
		case FActivationDelegateVariant::IndexOfType<FCanChangeActiviationDynamicVCamDelegate>():
			{
				const FCanChangeActiviationDynamicVCamDelegate& Delegate = VariantDelegate.Get<FCanChangeActiviationDynamicVCamDelegate>();
				return Delegate.IsBound() ? Delegate.Execute(Args) : FVCamCoreChangeActivationResult{};
			}
		default:
			return {};
		}
	}

	bool FUnifiedActivationDelegate::IsBound() const
	{
		switch (VariantDelegate.GetIndex())
		{
		case FActivationDelegateVariant::IndexOfType<FCanChangeActiviationVCamDelegate>():
			return VariantDelegate.Get<FCanChangeActiviationVCamDelegate>().IsBound();
		case FActivationDelegateVariant::IndexOfType<FCanChangeActiviationDynamicVCamDelegate>():
			return VariantDelegate.Get<FCanChangeActiviationDynamicVCamDelegate>().IsBound();
		default:
			return false;
		}
	}

	bool FUnifiedActivationDelegate::IsBoundToObject(FDelegateUserObjectConst InUserObject) const
	{
		switch (VariantDelegate.GetIndex())
		{
		case FActivationDelegateVariant::IndexOfType<FCanChangeActiviationVCamDelegate>():
			return VariantDelegate.Get<FCanChangeActiviationVCamDelegate>().IsBoundToObject(InUserObject);
		case FActivationDelegateVariant::IndexOfType<FCanChangeActiviationDynamicVCamDelegate>():
			return VariantDelegate.Get<FCanChangeActiviationDynamicVCamDelegate>().IsBoundToObject(InUserObject);
		default:
			return false;
		}
	}
}
