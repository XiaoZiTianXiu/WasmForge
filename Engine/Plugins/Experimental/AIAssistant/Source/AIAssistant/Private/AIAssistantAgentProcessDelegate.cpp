// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantAgentProcessDelegate.h"

#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectGlobals.h"

const FString UAIAssistantAgentProcessDelegate::Name(TEXT("aiassistantagentprocess"));

void UAIAssistantAgentProcessDelegate::Bind(
	UE::AIAssistant::IWebJavaScriptDelegateBinder& WebJavaScriptDelegateBinder,
	TFunction<bool()> InIsCurrentPageAllowed,
	FSimpleMulticastDelegate& UnbindDelegate)
{
	IsCurrentPageAllowed = MoveTemp(InIsCurrentPageAllowed);
	// Permanent bindings are not retained per page, so they do not leak across navigation.
	ScopedWebJavaScriptDelegateBinder.Emplace(
		WebJavaScriptDelegateBinder, Name, this, true /* bIsPermanent */);
	UnbindDelegateHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
		UnbindDelegate,
		UnbindDelegate.AddUObject(this, &UAIAssistantAgentProcessDelegate::Unbind));
}

void UAIAssistantAgentProcessDelegate::Unbind()
{
	ScopedWebJavaScriptDelegateBinder.Reset();
	UnbindDelegateHandle.Reset();
	Detach(CurrentAttachment);
	// The UObject can outlive the browser until garbage collection. Drop the predicate, which
	// captures the browser.
	IsCurrentPageAllowed.Reset();
}

uint64 UAIAssistantAgentProcessDelegate::Attach(FHandlers InHandlers)
{
	Handlers = MoveTemp(InHandlers);
	CurrentAttachment = ++LastAttachment;
	return CurrentAttachment;
}

void UAIAssistantAgentProcessDelegate::Detach(uint64 Attachment)
{
	if (Attachment == 0 || Attachment != CurrentAttachment)
	{
		return;
	}
	// The UObject can outlive the host until garbage collection.
	// Clear callbacks that capture the host.
	Handlers = FHandlers();
	CurrentAttachment = 0;
}

void UAIAssistantAgentProcessDelegate::Environment(const FString& RequestId)
{
	if (IsPageCallAllowed() && Handlers.OnEnvironment)
	{
		Handlers.OnEnvironment(RequestId);
	}
}

void UAIAssistantAgentProcessDelegate::Open(const FString& RequestId)
{
	if (IsPageCallAllowed() && Handlers.OnOpen)
	{
		Handlers.OnOpen(RequestId);
	}
}

void UAIAssistantAgentProcessDelegate::Write(const FString& ChannelId, const FString& Payload)
{
	if (IsPageCallAllowed() && Handlers.OnWrite)
	{
		Handlers.OnWrite(ChannelId, Payload);
	}
}

void UAIAssistantAgentProcessDelegate::Close(const FString& ChannelId)
{
	if (IsPageCallAllowed() && Handlers.OnClose)
	{
		Handlers.OnClose(ChannelId);
	}
}

void UAIAssistantAgentProcessDelegate::BeginDestroy()
{
	Unbind();
	Super::BeginDestroy();
}

namespace UE::AIAssistant
{
	FAgentProcessDelegateOwner::FAgentProcessDelegateOwner(
		IWebJavaScriptDelegateBinder& InWebJavaScriptDelegateBinder,
		TFunction<bool()> InIsCurrentPageAllowed,
		FSimpleMulticastDelegate& InUnbindDelegate) :
		WebJavaScriptDelegateBinder(InWebJavaScriptDelegateBinder),
		IsCurrentPageAllowed(MoveTemp(InIsCurrentPageAllowed)),
		UnbindDelegate(InUnbindDelegate)
	{
		UnbindDelegateHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
			UnbindDelegate, UnbindDelegate.AddRaw(this, &FAgentProcessDelegateOwner::Release));
	}

	FAgentProcessDelegateOwner::~FAgentProcessDelegateOwner()
	{
		Release();
	}

	void FAgentProcessDelegateOwner::Release()
	{
		// Editor exit destroys UObjects even while a strong reference holds them, and this owner can
		// be destroyed after that. Let go of the delegate on UnbindDelegate, before exit destroys it,
		// so that only a live delegate is used here.
		if (AgentProcessDelegate.IsValid())
		{
			AgentProcessDelegate->Unbind();
			AgentProcessDelegate.Reset();
		}
	}

	UAIAssistantAgentProcessDelegate& FAgentProcessDelegateOwner::Get()
	{
		if (!AgentProcessDelegate.IsValid())
		{
			AgentProcessDelegate.Reset(NewObject<UAIAssistantAgentProcessDelegate>());
			AgentProcessDelegate->Bind(WebJavaScriptDelegateBinder, IsCurrentPageAllowed, UnbindDelegate);
		}
		return *AgentProcessDelegate;
	}
}
