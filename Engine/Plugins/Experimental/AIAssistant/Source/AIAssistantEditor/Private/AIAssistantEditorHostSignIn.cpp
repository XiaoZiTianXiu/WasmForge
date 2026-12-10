// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AIAssistantEditorHostSignIn.h"

#include "Features/IModularFeatures.h"

namespace UE::AIAssistant
{
	FEditorHostSignIn::FEditorHostSignIn(FName InFeatureName) :
		FeatureName(InFeatureName)
	{
		IModularFeatures& ModularFeatures = IModularFeatures::Get();
		ModularFeatures.OnModularFeatureRegistered().AddRaw(this, &FEditorHostSignIn::OnModularFeatureRegistered);
		ModularFeatures.OnModularFeatureUnregistered().AddRaw(this, &FEditorHostSignIn::OnModularFeatureUnregistered);
		Follow(FindAccount());
	}

	FEditorHostSignIn::~FEditorHostSignIn()
	{
		IModularFeatures& ModularFeatures = IModularFeatures::Get();
		ModularFeatures.OnModularFeatureRegistered().RemoveAll(this);
		ModularFeatures.OnModularFeatureUnregistered().RemoveAll(this);
		if (Account)
		{
			Account->OnAccountChanged().Remove(AccountChangedHandle);
		}
	}

	bool FEditorHostSignIn::HasSignIn() const
	{
		return Account != nullptr;
	}

	bool FEditorHostSignIn::IsSignedIn() const
	{
		return Account && Account->IsSignedIn();
	}

	bool FEditorHostSignIn::CanSignIn() const
	{
		return Account && Account->CanSignIn();
	}

	bool FEditorHostSignIn::StartSignIn()
	{
		return Account && Account->StartSignIn();
	}

	FSimpleMulticastDelegate& FEditorHostSignIn::OnChanged()
	{
		return ChangedDelegate;
	}

	IEditorAccount* FEditorHostSignIn::FindAccount() const
	{
		IModularFeatures& ModularFeatures = IModularFeatures::Get();
		return ModularFeatures.IsModularFeatureAvailable(FeatureName)
			? &ModularFeatures.GetModularFeature<IEditorAccount>(FeatureName)
			: nullptr;
	}

	void FEditorHostSignIn::Follow(IEditorAccount* NewAccount)
	{
		if (NewAccount == Account)
		{
			return;
		}

		if (Account)
		{
			Account->OnAccountChanged().Remove(AccountChangedHandle);
			AccountChangedHandle.Reset();
		}
		Account = NewAccount;
		if (Account)
		{
			AccountChangedHandle = Account->OnAccountChanged().AddRaw(this, &FEditorHostSignIn::BroadcastChanged);
		}
		BroadcastChanged();
	}

	void FEditorHostSignIn::OnModularFeatureRegistered(const FName& Type, IModularFeature* ModularFeature)
	{
		if (Type == FeatureName && !Account)
		{
			Follow(static_cast<IEditorAccount*>(ModularFeature));
		}
	}

	void FEditorHostSignIn::OnModularFeatureUnregistered(const FName& Type, IModularFeature* ModularFeature)
	{
		// The feature is already out of the list, so this finds any other implementation.
		if (Type == FeatureName && ModularFeature == Account)
		{
			Follow(FindAccount());
		}
	}

	void FEditorHostSignIn::BroadcastChanged()
	{
		ChangedDelegate.Broadcast();
	}
}
