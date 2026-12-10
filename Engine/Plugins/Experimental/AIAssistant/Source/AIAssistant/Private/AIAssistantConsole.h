// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Async/Mutex.h"
#include "Containers/List.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"

namespace UE::AIAssistant
{
	// UE vs. UEFN assistant mode.
	AIASSISTANT_API extern const FString UefnModeConsoleVariableName;

	// Receives notifications if the console variable that controls the assistant profile changes.
	class FUefnModeSubscription
	{
	public:
		// The supplied function is called once on construction with the current mode and again if
		// the mode changes.
		AIASSISTANT_API FUefnModeSubscription(TFunction<void(bool)>&& OnUefnModeFunction);

		// Prevent copy.
		FUefnModeSubscription(const FUefnModeSubscription&) = delete;
		FUefnModeSubscription& operator=(const FUefnModeSubscription&) = delete;

		AIASSISTANT_API ~FUefnModeSubscription();

	private:
		// Initializes subscription to console variable changes.
		static void InitializeUefnModeConsoleVariableSink();

		// Called when the mode console variable is updated.
		static void NotifyUefnModeConsoleVariableUpdated();

	private:
		TFunction<void(bool)> OnUefnMode;
		

	private:
		static UE::FMutex SubscriptionsLock;
		static TDoubleLinkedList<FUefnModeSubscription*> Subscriptions;
		static bool bPreviousIsUefnModeConsoleVariableValue;
	};

	// Name of the console variable carrying the identifier of the project the editor
	// currently has open.
	AIASSISTANT_API extern const FString ProjectIdConsoleVariableName;

	/**
	 * Identifier the host published for the project the editor currently has open.
	 *
	 * @return The host's project identifier, or an empty string when the host has published
	 *         none - either because it has no concept of a project or because no project is
	 *         open yet.
	 */
	AIASSISTANT_API FString GetHostProjectId();

	// Receives notifications when the host publishes a different project identifier.
	class FProjectIdSubscription
	{
	public:
		/**
		 * Subscribe to changes in the host's published project identifier.
		 *
		 * @param OnProjectIdChangedFunction Called each time the identifier changes. It is
		 *        not called on construction, because whatever the subscriber built before
		 *        subscribing already read the current identifier.
		 */
		AIASSISTANT_API FProjectIdSubscription(TFunction<void()>&& OnProjectIdChangedFunction);

		// Prevent copy.
		FProjectIdSubscription(const FProjectIdSubscription&) = delete;
		FProjectIdSubscription& operator=(const FProjectIdSubscription&) = delete;

		AIASSISTANT_API ~FProjectIdSubscription();

	private:
		// Initializes subscription to console variable changes.
		static void InitializeProjectIdConsoleVariableSink();

		// Called when the project id console variable is updated.
		static void NotifyProjectIdConsoleVariableUpdated();

	private:
		TFunction<void()> OnProjectIdChanged;

	private:
		static UE::FMutex SubscriptionsLock;
		static TDoubleLinkedList<FProjectIdSubscription*> Subscriptions;
		static FString PreviousProjectIdConsoleVariableValue;
	};
}
