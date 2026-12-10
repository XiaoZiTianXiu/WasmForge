// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantEditorHostSignIn.h"

#include "Delegates/Delegate.h"
#include "Features/IModularFeatures.h"
#include "IEditorAccount.h"
#include "Misc/AutomationTest.h"
#include "UObject/NameTypes.h"

#include "AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant::EditorHostSignInTest::Private
{
	// Registered under a feature name of its own, so the host's real implementation, registered
	// in the editor running the tests, never takes part.
	const FName TestFeatureName("AIAssistantTest.EditorAccount");

	class FFakeEditorAccount : public IEditorAccount
	{
	public:
		FFakeEditorAccount() = default;

		// Prevent copy: the modular feature list holds this object's address.
		FFakeEditorAccount(const FFakeEditorAccount&) = delete;
		FFakeEditorAccount& operator=(const FFakeEditorAccount&) = delete;

		virtual ~FFakeEditorAccount() override
		{
			Unregister();
		}

		void Register()
		{
			if (!bRegistered)
			{
				IModularFeatures::Get().RegisterModularFeature(TestFeatureName, this);
				bRegistered = true;
			}
		}

		void Unregister()
		{
			if (bRegistered)
			{
				IModularFeatures::Get().UnregisterModularFeature(TestFeatureName, this);
				bRegistered = false;
			}
		}

		// Report a sign-in, or a sign-out, as the host does when it ends.
		void SetSignedIn(bool bInIsSignedIn)
		{
			bIsSignedIn = bInIsSignedIn;
			bCanSignIn = !bInIsSignedIn;
			ChangedDelegate.Broadcast();
		}

		//~ Begin IEditorAccount interface
		virtual bool IsSignedIn() const override
		{
			return bIsSignedIn;
		}

		virtual bool CanSignIn() const override
		{
			return bCanSignIn;
		}

		virtual bool StartSignIn() override
		{
			++StartSignInCount;
			return bStartSignInResult;
		}

		virtual FSimpleMulticastDelegate& OnAccountChanged() override
		{
			return ChangedDelegate;
		}
		//~ End IEditorAccount interface

	public:
		bool bIsSignedIn = false;
		bool bCanSignIn = true;
		bool bStartSignInResult = true;
		int32 StartSignInCount = 0;
		FSimpleMulticastDelegate ChangedDelegate;

	private:
		bool bRegistered = false;
	};
}

BEGIN_DEFINE_SPEC(FAIAssistantEditorHostSignInTest, "AIAssistant.Assistant.EditorHostSignIn", AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantEditorHostSignInTest)

void FAIAssistantEditorHostSignInTest::Define()
{
	using namespace UE::AIAssistant;
	using namespace UE::AIAssistant::EditorHostSignInTest::Private;

	It(TEXT("has no sign-in while the host registers none"), [this]
	{
		FEditorHostSignIn HostSignIn(TestFeatureName);

		TestFalse(TEXT("HasSignIn"), HostSignIn.HasSignIn());
		TestFalse(TEXT("IsSignedIn"), HostSignIn.IsSignedIn());
		TestFalse(TEXT("CanSignIn"), HostSignIn.CanSignIn());
		TestFalse(TEXT("StartSignIn"), HostSignIn.StartSignIn());
	});

	It(TEXT("follows a sign-in the host registered before it"), [this]
	{
		FFakeEditorAccount Account;
		Account.bIsSignedIn = true;
		Account.bCanSignIn = false;
		Account.Register();
		FEditorHostSignIn HostSignIn(TestFeatureName);

		TestTrue(TEXT("HasSignIn"), HostSignIn.HasSignIn());
		TestTrue(TEXT("IsSignedIn"), HostSignIn.IsSignedIn());
		TestFalse(TEXT("CanSignIn"), HostSignIn.CanSignIn());
	});

	It(TEXT("follows a sign-in the host registers after it"), [this]
	{
		FFakeEditorAccount Account;
		FEditorHostSignIn HostSignIn(TestFeatureName);
		int32 ChangeCount = 0;
		HostSignIn.OnChanged().AddLambda([&ChangeCount]() { ++ChangeCount; });

		Account.Register();

		TestTrue(TEXT("HasSignIn"), HostSignIn.HasSignIn());
		TestTrue(TEXT("CanSignIn"), HostSignIn.CanSignIn());
		TestEqual(TEXT("ChangeCount"), ChangeCount, 1);
	});

	It(TEXT("reports each change of the host's sign-in"), [this]
	{
		FFakeEditorAccount Account;
		Account.Register();
		FEditorHostSignIn HostSignIn(TestFeatureName);
		int32 ChangeCount = 0;
		HostSignIn.OnChanged().AddLambda([&ChangeCount]() { ++ChangeCount; });

		Account.SetSignedIn(true);
		TestTrue(TEXT("IsSignedInAfterSignIn"), HostSignIn.IsSignedIn());
		TestFalse(TEXT("CanSignInAfterSignIn"), HostSignIn.CanSignIn());
		Account.SetSignedIn(false);
		TestFalse(TEXT("IsSignedInAfterSignOut"), HostSignIn.IsSignedIn());
		TestTrue(TEXT("CanSignInAfterSignOut"), HostSignIn.CanSignIn());

		TestEqual(TEXT("ChangeCount"), ChangeCount, 2);
	});

	It(TEXT("starts the host's sign-in and returns whether it started"), [this]
	{
		FFakeEditorAccount Account;
		Account.Register();
		FEditorHostSignIn HostSignIn(TestFeatureName);

		TestTrue(TEXT("Started"), HostSignIn.StartSignIn());
		Account.bStartSignInResult = false;
		TestFalse(TEXT("NotStarted"), HostSignIn.StartSignIn());

		TestEqual(TEXT("StartSignInCount"), Account.StartSignInCount, 2);
	});

	It(TEXT("stops following a sign-in the host unregisters"), [this]
	{
		FFakeEditorAccount Account;
		Account.Register();
		FEditorHostSignIn HostSignIn(TestFeatureName);
		int32 ChangeCount = 0;
		HostSignIn.OnChanged().AddLambda([&ChangeCount]() { ++ChangeCount; });

		Account.Unregister();

		TestFalse(TEXT("HasSignIn"), HostSignIn.HasSignIn());
		TestEqual(TEXT("ChangeCount"), ChangeCount, 1);
		TestFalse(TEXT("StillBound"), Account.ChangedDelegate.IsBound());
	});

	It(TEXT("moves to another sign-in when the one it follows is unregistered"), [this]
	{
		FFakeEditorAccount SignedOutAccount;
		FFakeEditorAccount SignedInAccount;
		SignedInAccount.bIsSignedIn = true;
		SignedInAccount.bCanSignIn = false;
		SignedOutAccount.Register();
		SignedInAccount.Register();
		FEditorHostSignIn HostSignIn(TestFeatureName);

		// The modular feature list does not promise an order, so unregister whichever it follows.
		const bool bFollowedSignedIn = HostSignIn.IsSignedIn();
		FFakeEditorAccount& Followed = bFollowedSignedIn ? SignedInAccount : SignedOutAccount;
		FFakeEditorAccount& Other = bFollowedSignedIn ? SignedOutAccount : SignedInAccount;
		Followed.Unregister();

		TestTrue(TEXT("HasSignIn"), HostSignIn.HasSignIn());
		TestEqual(TEXT("FollowsOther"), HostSignIn.IsSignedIn(), !bFollowedSignedIn);
		TestFalse(TEXT("BoundToFollowed"), Followed.ChangedDelegate.IsBound());
		TestTrue(TEXT("BoundToOther"), Other.ChangedDelegate.IsBound());
	});

	It(TEXT("stops following the host's sign-in when destroyed"), [this]
	{
		FFakeEditorAccount Account;
		Account.Register();
		{
			FEditorHostSignIn HostSignIn(TestFeatureName);
		}

		TestFalse(TEXT("StillBound"), Account.ChangedDelegate.IsBound());
	});
}

#endif
