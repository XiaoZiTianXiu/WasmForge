// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Delegates/Delegate.h"
#include "HAL/Platform.h"

#include "AIAssistantHostSignIn.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	// Host sign-in for tests.
	class FFakeHostSignIn : public IHostSignIn
	{
	public:
		enum class EState : uint8
		{
			// The host has no sign-in of its own.
			None,
			SignedOut,
			SigningIn,
			SignedIn,
		};

		// Report a state, as a host does when its sign-in changes.
		void SetState(EState InState)
		{
			State = InState;
			ChangedDelegate.Broadcast();
		}

		//~ Begin IHostSignIn interface
		virtual bool HasSignIn() const override
		{
			return State != EState::None;
		}

		virtual bool IsSignedIn() const override
		{
			return State == EState::SignedIn;
		}

		virtual bool CanSignIn() const override
		{
			return State == EState::SignedOut;
		}

		virtual bool StartSignIn() override
		{
			++StartSignInCount;
			if (!bStartSignInSucceeds)
			{
				return false;
			}
			SetState(EState::SigningIn);
			return true;
		}

		virtual FSimpleMulticastDelegate& OnChanged() override
		{
			return ChangedDelegate;
		}
		//~ End IHostSignIn interface

	public:
		// Whether StartSignIn() starts a sign-in, which reports SigningIn as a real host does.
		bool bStartSignInSucceeds = true;
		int32 StartSignInCount = 0;

	private:
		EState State = EState::None;
		FSimpleMulticastDelegate ChangedDelegate;
	};
}

#endif
