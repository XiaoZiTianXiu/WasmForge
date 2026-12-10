// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Delegates/Delegate.h"
#include "Delegates/IDelegateInstance.h"
#include "IEditorAccount.h"
#include "UObject/NameTypes.h"

#include "AIAssistantHostSignIn.h"

class IModularFeature;

namespace UE::AIAssistant
{
	// The host's sign-in, as offered by the IEditorAccount modular feature it registers.
	// Follows an implementation registered or unregistered after construction too.
	class FEditorHostSignIn : public IHostSignIn
	{
	public:
		// Only tests pass a feature name, so they can register an implementation of their own
		// without meeting the host's.
		explicit FEditorHostSignIn(FName InFeatureName = IEditorAccount::GetModularFeatureName());

		// Prevent copy: the delegates it binds hold this object's address.
		FEditorHostSignIn(const FEditorHostSignIn&) = delete;
		FEditorHostSignIn& operator=(const FEditorHostSignIn&) = delete;

		virtual ~FEditorHostSignIn() override;

		//~ Begin IHostSignIn interface
		virtual bool HasSignIn() const override;
		virtual bool IsSignedIn() const override;
		virtual bool CanSignIn() const override;
		virtual bool StartSignIn() override;
		virtual FSimpleMulticastDelegate& OnChanged() override;
		//~ End IHostSignIn interface

	private:
		IEditorAccount* FindAccount() const;

		// Follow NewAccount, or no sign-in when null, reporting a change.
		void Follow(IEditorAccount* NewAccount);

		void OnModularFeatureRegistered(const FName& Type, IModularFeature* ModularFeature);
		void OnModularFeatureUnregistered(const FName& Type, IModularFeature* ModularFeature);
		void BroadcastChanged();

	private:
		FName FeatureName;
		IEditorAccount* Account = nullptr;
		FDelegateHandle AccountChangedHandle;
		FSimpleMulticastDelegate ChangedDelegate;
	};
}
