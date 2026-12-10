// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AIAssistantConsole.h"

#include "Async/UniqueLock.h"
#include "Containers/UnrealString.h"
#include "HAL/IConsoleManager.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AIAssistant
{
	constexpr bool bDefaultUefnMode = false;

	// IMPORTANT: Do not rename this without ensuring all references in other projects are updated.
	const FString UefnModeConsoleVariableName(TEXT("ai.assistant.uefn"));

	bool bIsUefnModeConsoleVariableValue = bDefaultUefnMode;

	// Currently selected AI assistant profile.
	FAutoConsoleVariableRef ProfileConsoleVariableRef(
		*UefnModeConsoleVariableName, bIsUefnModeConsoleVariableValue,
		TEXT("Controls the currently selected AI assistant profile UE vs. UEFN."));

	bool FUefnModeSubscription::bPreviousIsUefnModeConsoleVariableValue = bDefaultUefnMode;
	UE::FMutex FUefnModeSubscription::SubscriptionsLock;
	TDoubleLinkedList<FUefnModeSubscription*> FUefnModeSubscription::Subscriptions;

	FUefnModeSubscription::FUefnModeSubscription(TFunction<void(bool)>&& OnUefnModeFunction) :
		OnUefnMode(MoveTemp(OnUefnModeFunction))
	{
		{
			UE::TUniqueLock Lock(SubscriptionsLock);
			Subscriptions.AddHead(this);
		}
		InitializeUefnModeConsoleVariableSink();
		OnUefnMode(bIsUefnModeConsoleVariableValue);
	}

	FUefnModeSubscription::~FUefnModeSubscription()
	{
		UE::TUniqueLock Lock(SubscriptionsLock);
		Subscriptions.RemoveNode(this);
	}

	void FUefnModeSubscription::InitializeUefnModeConsoleVariableSink()
	{
		static FAutoConsoleVariableSink SubscriptionSink(
			FConsoleCommandDelegate::CreateStatic(NotifyUefnModeConsoleVariableUpdated));
		(void)SubscriptionSink;
		bPreviousIsUefnModeConsoleVariableValue = bIsUefnModeConsoleVariableValue;
	}

	void FUefnModeSubscription::NotifyUefnModeConsoleVariableUpdated()
	{
		UE::TUniqueLock Lock(SubscriptionsLock);
		bool bIsUefnMode = bIsUefnModeConsoleVariableValue;
		if (bPreviousIsUefnModeConsoleVariableValue != bIsUefnMode)
		{
			for (auto& Subscription : Subscriptions)
			{
				Subscription->OnUefnMode(bIsUefnModeConsoleVariableValue);
			}
			bPreviousIsUefnModeConsoleVariableValue = bIsUefnMode;
		}
	}

	// IMPORTANT: Do not rename this without ensuring all references in other projects are updated.
	const FString ProjectIdConsoleVariableName(TEXT("ai.assistant.project_id"));

	FString ProjectIdConsoleVariableValue;

	FAutoConsoleVariableRef ProjectIdConsoleVariableRef(
		*ProjectIdConsoleVariableName, ProjectIdConsoleVariableValue,
		TEXT("Identifier of the project the editor currently has open. Published by the host - "
			"UEFN sets it to the id of the open island - and forwarded to the assistant on the "
			"agent environment descriptor. Empty when the host has no project open."));

	FString GetHostProjectId()
	{
		return ProjectIdConsoleVariableValue;
	}

	FString FProjectIdSubscription::PreviousProjectIdConsoleVariableValue;
	UE::FMutex FProjectIdSubscription::SubscriptionsLock;
	TDoubleLinkedList<FProjectIdSubscription*> FProjectIdSubscription::Subscriptions;

	FProjectIdSubscription::FProjectIdSubscription(TFunction<void()>&& OnProjectIdChangedFunction) :
		OnProjectIdChanged(MoveTemp(OnProjectIdChangedFunction))
	{
		{
			UE::TUniqueLock Lock(SubscriptionsLock);
			Subscriptions.AddHead(this);
		}
		InitializeProjectIdConsoleVariableSink();
	}

	FProjectIdSubscription::~FProjectIdSubscription()
	{
		UE::TUniqueLock Lock(SubscriptionsLock);
		Subscriptions.RemoveNode(this);
	}

	void FProjectIdSubscription::InitializeProjectIdConsoleVariableSink()
	{
		static FAutoConsoleVariableSink SubscriptionSink(
			FConsoleCommandDelegate::CreateStatic(NotifyProjectIdConsoleVariableUpdated));

		// The sink fires for any console variable change, so the last seen value has to be
		// baselined or the first unrelated change would look like a project switch. Baseline
		// once rather than per construction: re-baselining would let a second subscriber
		// swallow a change the first has not been notified of yet.
		UE::TUniqueLock Lock(SubscriptionsLock);
		static bool bBaselined = false;
		if (!bBaselined)
		{
			PreviousProjectIdConsoleVariableValue = ProjectIdConsoleVariableValue;
			bBaselined = true;
		}
	}

	void FProjectIdSubscription::NotifyProjectIdConsoleVariableUpdated()
	{
		UE::TUniqueLock Lock(SubscriptionsLock);
		if (PreviousProjectIdConsoleVariableValue == ProjectIdConsoleVariableValue)
		{
			return;
		}

		PreviousProjectIdConsoleVariableValue = ProjectIdConsoleVariableValue;
		for (FProjectIdSubscription* Subscription : Subscriptions)
		{
			Subscription->OnProjectIdChanged();
		}
	}
}
