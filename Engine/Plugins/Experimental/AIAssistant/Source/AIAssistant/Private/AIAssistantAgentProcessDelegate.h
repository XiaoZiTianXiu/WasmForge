// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "UObject/StrongObjectPtr.h"

#include "ToolsetRegistry/DelegateHandle.h"
#include "AIAssistantWebJavaScriptDelegateBinder.h"

#include "AIAssistantAgentProcessDelegate.generated.h"

namespace UE::AIAssistant
{
	class FAgentProcessDelegateAccessor;
}

// JavaScript binding at window.ue.aiassistantagentprocess. Lowercase names match the engine's
// default binding-name conversion. The fixed name is scoped to each browser window.
// Each browser window binds one of these permanently, the first time an agent host needs it,
// because binding it again for each page leaks. Every later page receives it, so it answers only
// while a host is attached and the browser shows one of the assistant's own pages. The binding
// reaches only the main frame.
// The page polls for the bridge, so a host created after ue:ready is still found. After a
// reconnect, calls the page makes before its load completes get no answer.
// The check trusts the URL the browser reports, so it stops other origins and navigations, not
// script already running on main_url's origin.
UCLASS()
class UAIAssistantAgentProcessDelegate : public UObject
{
	friend class UE::AIAssistant::FAgentProcessDelegateAccessor;

	GENERATED_BODY()

public:
	// Page calls arrive on the game thread.
	struct FHandlers
	{
		TFunction<void(const FString& RequestId)> OnEnvironment;
		TFunction<void(const FString& RequestId)> OnOpen;
		TFunction<void(const FString& ChannelId, const FString& Payload)> OnWrite;
		TFunction<void(const FString& ChannelId)> OnClose;
	};

	// Bind permanently to the browser window. Call once. InIsCurrentPageAllowed says whether the
	// page the browser shows now may use agents. It runs on the game thread for each page call.
	void Bind(
		UE::AIAssistant::IWebJavaScriptDelegateBinder& WebJavaScriptDelegateBinder,
		TFunction<bool()> InIsCurrentPageAllowed,
		FSimpleMulticastDelegate& UnbindDelegate = FCoreDelegates::OnPreExit);

	// Call before the binder is destroyed. UObject garbage collection can happen after the binder
	// has been destroyed. Also detaches the host.
	void Unbind();

	// Send page calls to InHandlers, replacing those of any host attached before. Returns the
	// attachment to pass to Detach.
	uint64 Attach(FHandlers InHandlers);

	// Clear the handlers, which capture the host, unless another host has attached since. A host
	// destroyed after its replacement attached must leave the replacement working.
	void Detach(uint64 Attachment);

	// Whether Attachment is the host attached now.
	bool IsAttached(uint64 Attachment) const
	{
		return Attachment != 0 && Attachment == CurrentAttachment;
	}

	// Whether the page the browser shows now may use agents.
	bool IsShowingAllowedPage() const
	{
		return IsCurrentPageAllowed && IsCurrentPageAllowed();
	}

protected:
	// Return session settings through a main-frame event, as Open does. MCP descriptors can
	// include credentials.
	UFUNCTION(BlueprintCallable, Category = "AgentProcess", meta = (BlueprintInternalUseOnly))
	void Environment(const FString& RequestId);

	// Start the configured agent and report an "opened" or "error" event with RequestId.
	// ExecuteJavaScript sends events to the main frame. UFUNCTION return values would instead
	// expose results to the calling frame, including embedded frames from other origins.
	UFUNCTION(BlueprintCallable, Category = "AgentProcess", meta = (BlueprintInternalUseOnly))
	void Open(const FString& RequestId);

	UFUNCTION(BlueprintCallable, Category = "AgentProcess", meta = (BlueprintInternalUseOnly))
	void Write(const FString& ChannelId, const FString& Payload);

	// Discard the channel's remaining output when closing it.
	UFUNCTION(BlueprintCallable, Category = "AgentProcess", meta = (BlueprintInternalUseOnly))
	void Close(const FString& ChannelId);

	void BeginDestroy() override;

private:
	TOptional<UE::AIAssistant::FScopedWebJavaScriptDelegateBinder>
		ScopedWebJavaScriptDelegateBinder;
	UE::ToolsetRegistry::FDelegateHandleRaii UnbindDelegateHandle;

	FHandlers Handlers;
	// Zero while no host is attached.
	uint64 CurrentAttachment = 0;
	uint64 LastAttachment = 0;
	TFunction<bool()> IsCurrentPageAllowed;

	// Every page in the window can see this object, so its calls reach a host only while one is
	// attached and the browser shows an allowed page. The page is checked on each call rather than
	// at page load: a redirect can replace the page without a navigation callback, and a page's
	// startup calls arrive before its load completes.
	bool IsPageCallAllowed() const
	{
		return CurrentAttachment != 0 && IsShowingAllowedPage();
	}

public:
	// Name of this object when registered with the JavaScript binder.
	static const FString Name;
};

namespace UE::AIAssistant
{
	// Owns the agent process delegate of one browser window. Get() creates and binds it the first
	// time, and later calls return the same object, so every agent host in the window shares it.
	// InIsCurrentPageAllowed says whether the page the browser shows now may use agents; see
	// UAIAssistantAgentProcessDelegate::Bind. Destroy this before the binder and before anything
	// the predicate captures.
	class FAgentProcessDelegateOwner
	{
	public:
		FAgentProcessDelegateOwner(
			IWebJavaScriptDelegateBinder& InWebJavaScriptDelegateBinder,
			TFunction<bool()> InIsCurrentPageAllowed,
			FSimpleMulticastDelegate& InUnbindDelegate = FCoreDelegates::OnPreExit);

		FAgentProcessDelegateOwner(const FAgentProcessDelegateOwner&) = delete;
		FAgentProcessDelegateOwner& operator=(const FAgentProcessDelegateOwner&) = delete;

		~FAgentProcessDelegateOwner();

		UAIAssistantAgentProcessDelegate& Get();

	private:
		// Unbind and drop the delegate. Runs on UnbindDelegate and on destruction.
		void Release();

		IWebJavaScriptDelegateBinder& WebJavaScriptDelegateBinder;
		TFunction<bool()> IsCurrentPageAllowed;
		FSimpleMulticastDelegate& UnbindDelegate;
		TStrongObjectPtr<UAIAssistantAgentProcessDelegate> AgentProcessDelegate;
		UE::ToolsetRegistry::FDelegateHandleRaii UnbindDelegateHandle;
	};
}
