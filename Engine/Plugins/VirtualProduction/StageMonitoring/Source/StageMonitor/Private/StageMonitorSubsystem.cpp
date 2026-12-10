// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StageMonitorSubsystem.h"

#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "IStageMonitor.h"
#include "IStageMonitorSession.h"
#include "IStageMonitorSessionManager.h"
#include "JsonObjectConverter.h"
#include "Kismet/KismetSystemLibrary.h"
#include "StageMessages.h"
#include "StageMonitorModule.h"
#include "UObject/Stack.h"
#include "UObject/StructOnScope.h"

namespace UE::StageMonitor::Script::Private
{
	/** Raises a script error when called from script, logs an error otherwise */
	void RaiseError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
			return;
		}

		UE_LOGF(LogStageMonitor, Error, "%ls", *Message);
	}

	/** The Stage Monitor module once it created its monitor and session manager, or null */
	FStageMonitorModule* GetInitializedModule()
	{
		FStageMonitorModule* Module = static_cast<FStageMonitorModule*>(FModuleManager::GetModulePtr<IStageMonitorModule>(TEXT("StageMonitor")));
		return (Module != nullptr && Module->IsInitialized()) ? Module : nullptr;
	}

	/** GetInitializedModule, raising if it returns null */
	FStageMonitorModule* GetModuleOrRaise(const TCHAR* FunctionName)
	{
		FStageMonitorModule* Module = GetInitializedModule();
		if (Module == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: the Stage Monitor isn't initialized yet (it starts once the engine loop is initialized)"), FunctionName));
			return nullptr;
		}

		return Module;
	}

	/** Whether a message struct matches an EventType filter (struct name, with or without the F prefix) */
	bool MatchesEventType(const UStruct& Struct, const FString& EventType)
	{
		if (EventType.IsEmpty())
		{
			return true;
		}

		const FString StructName = Struct.GetName();
		return StructName == EventType || (EventType.StartsWith(TEXT("F"), ESearchCase::CaseSensitive) && StructName == EventType.RightChop(1));
	}
}

void UStageMonitorSubsystem::StartStageMonitor()
{
	if (FStageMonitorModule* Module = UE::StageMonitor::Script::Private::GetModuleOrRaise(TEXT("StartStageMonitor")))
	{
		Module->EnableMonitor(true);
	}
}

void UStageMonitorSubsystem::StopStageMonitor()
{
	if (FStageMonitorModule* Module = UE::StageMonitor::Script::Private::GetModuleOrRaise(TEXT("StopStageMonitor")))
	{
		Module->EnableMonitor(false);
	}
}

bool UStageMonitorSubsystem::IsStageMonitorActive()
{
	FStageMonitorModule* Module = UE::StageMonitor::Script::Private::GetModuleOrRaise(TEXT("IsStageMonitorActive"));
	return Module != nullptr && Module->GetStageMonitor().IsActive();
}

bool UStageMonitorSubsystem::IsStageInCriticalState()
{
	FStageMonitorModule* Module = UE::StageMonitor::Script::Private::GetModuleOrRaise(TEXT("IsStageInCriticalState"));
	if (Module == nullptr)
	{
		return false;
	}

	const TSharedPtr<IStageMonitorSession> Session = Module->GetStageMonitorSessionManager().GetActiveSession();
	return Session.IsValid() && Session->IsStageInCriticalState();
}

TArray<FStageMonitorEventInfo> UStageMonitorSubsystem::GetStageMonitorEvents(const FString& EventType, bool bLoadedSession)
{
	using namespace UE::StageMonitor::Script::Private;

	TArray<FStageMonitorEventInfo> Events;

	FStageMonitorModule* Module = GetModuleOrRaise(TEXT("GetStageMonitorEvents"));
	if (Module == nullptr)
	{
		return Events;
	}

	IStageMonitorSessionManager& SessionManager = Module->GetStageMonitorSessionManager();
	const TSharedPtr<IStageMonitorSession> Session = bLoadedSession ? SessionManager.GetLoadedSession() : SessionManager.GetActiveSession();
	if (!Session.IsValid())
	{
		RaiseError(bLoadedSession
			? FString(TEXT("GetStageMonitorEvents: no Stage Monitor session is loaded; load one with load_stage_monitor_session()"))
			: FString(TEXT("GetStageMonitorEvents: the Stage Monitor has no live session")));
		return Events;
	}

	TArray<TSharedPtr<FStageDataEntry>> Entries;
	Session->GetAllEntries(Entries);

	for (const TSharedPtr<FStageDataEntry>& Entry : Entries)
	{
		const UStruct* Struct = (Entry.IsValid() && Entry->Data.IsValid()) ? Entry->Data->GetStruct() : nullptr;
		const uint8* Memory = Struct ? Entry->Data->GetStructMemory() : nullptr;
		if (Struct == nullptr || Memory == nullptr || !Struct->IsChildOf(FStageProviderMessage::StaticStruct()) || !MatchesEventType(*Struct, EventType))
		{
			continue;
		}

		const FStageProviderMessage* Message = reinterpret_cast<const FStageProviderMessage*>(Memory);

		FStageMonitorEventInfo& Event = Events.AddDefaulted_GetRef();
		Event.EventType = Struct->GetName();
		Event.Time = Message->DateTime;
		Event.FrameTime = Message->FrameTime;
		Event.Description = Message->ToString();

		FStageSessionProviderEntry Provider;
		if (Session->GetProvider(Message->Identifier, Provider))
		{
			Event.ProviderName = Provider.Descriptor.FriendlyName.ToString();
			Event.ProviderMachineName = Provider.Descriptor.MachineName;
		}

		constexpr int64 CheckFlags = 0;
		constexpr int64 SkipFlags = 0;
		constexpr int32 Indent = 0;
		constexpr bool bPrettyPrint = false;
		if (!FJsonObjectConverter::UStructToJsonObjectString(Struct, Memory, Event.PayloadJson, CheckFlags, SkipFlags, Indent, nullptr, bPrettyPrint))
		{
			UE_LOGF(LogStageMonitor, Warning, "GetStageMonitorEvents: couldn't convert a '%ls' message to JSON", *Event.EventType);
		}
	}

	return Events;
}

UAsyncFunctionResultVoid* UStageMonitorSubsystem::SaveStageMonitorSession(const FString& FilePath)
{
	using namespace UE::StageMonitor::Script::Private;

	FStageMonitorModule* Module = GetModuleOrRaise(TEXT("SaveStageMonitorSession"));
	if (Module == nullptr)
	{
		return nullptr;
	}

	if (FilePath.IsEmpty())
	{
		RaiseError(TEXT("SaveStageMonitorSession: FilePath is empty"));
		return nullptr;
	}

	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>(this);
	IStageMonitorSessionManager& SessionManager = Module->GetStageMonitorSessionManager();

	BindToSessionManager(SessionManager);

	// The session manager runs one save at a time; its completion delegate reports the request accepted here
	if (!SessionManager.SaveSession(FilePath))
	{
		Result->SetError(SessionManager.GetActiveSession().IsValid()
			? FString(TEXT("SaveStageMonitorSession: another Stage Monitor session save is in progress"))
			: FString(TEXT("SaveStageMonitorSession: the Stage Monitor has no live session")));
		return Result;
	}

	PendingSaveResults.Add(Result);
	return Result;
}

UAsyncFunctionResultVoid* UStageMonitorSubsystem::LoadStageMonitorSession(const FString& FilePath)
{
	using namespace UE::StageMonitor::Script::Private;

	FStageMonitorModule* Module = GetModuleOrRaise(TEXT("LoadStageMonitorSession"));
	if (Module == nullptr)
	{
		return nullptr;
	}

	if (FilePath.IsEmpty())
	{
		RaiseError(TEXT("LoadStageMonitorSession: FilePath is empty"));
		return nullptr;
	}

	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>(this);
	IStageMonitorSessionManager& SessionManager = Module->GetStageMonitorSessionManager();

	BindToSessionManager(SessionManager);

	if (!SessionManager.LoadSession(FilePath))
	{
		Result->SetError(TEXT("LoadStageMonitorSession: another Stage Monitor session load is in progress"));
		return Result;
	}

	PendingLoadResults.Add(Result);
	return Result;
}

void UStageMonitorSubsystem::BindToSessionManager(IStageMonitorSessionManager& SessionManager)
{
	if (!bBoundToSessionManager)
	{
		SessionManager.OnStageMonitorSessionSaved().AddUObject(this, &UStageMonitorSubsystem::HandleSessionSaved);
		SessionManager.OnStageMonitorSessionLoaded().AddUObject(this, &UStageMonitorSubsystem::HandleSessionLoaded);
		bBoundToSessionManager = true;
	}
}

void UStageMonitorSubsystem::Deinitialize()
{
	if (bBoundToSessionManager)
	{
		if (FStageMonitorModule* Module = UE::StageMonitor::Script::Private::GetInitializedModule())
		{
			Module->GetStageMonitorSessionManager().OnStageMonitorSessionSaved().RemoveAll(this);
			Module->GetStageMonitorSessionManager().OnStageMonitorSessionLoaded().RemoveAll(this);
		}

		bBoundToSessionManager = false;
	}

	CompleteResults(PendingSaveResults, TEXT("SaveStageMonitorSession: the engine shut down before the session was saved"));
	CompleteResults(PendingLoadResults, TEXT("LoadStageMonitorSession: the engine shut down before the session was loaded"));

	Super::Deinitialize();
}

void UStageMonitorSubsystem::HandleSessionSaved()
{
	FStageMonitorModule* Module = UE::StageMonitor::Script::Private::GetInitializedModule();
	const FString Error = Module ? Module->GetStageMonitorSessionManager().GetLastSaveSessionError() : FString();
	CompleteResults(PendingSaveResults, Error.IsEmpty() ? Error : FString::Printf(TEXT("SaveStageMonitorSession: %s"), *Error));
}

void UStageMonitorSubsystem::HandleSessionLoaded()
{
	FStageMonitorModule* Module = UE::StageMonitor::Script::Private::GetInitializedModule();
	const FString Error = Module ? Module->GetStageMonitorSessionManager().GetLastLoadSessionError() : FString();
	CompleteResults(PendingLoadResults, Error.IsEmpty() ? Error : FString::Printf(TEXT("LoadStageMonitorSession: %s"), *Error));
}

void UStageMonitorSubsystem::CompleteResults(TArray<TObjectPtr<UAsyncFunctionResultVoid>>& Results, const FString& Error)
{
	TArray<TObjectPtr<UAsyncFunctionResultVoid>> ResultsToComplete = MoveTemp(Results);
	Results.Reset();

	for (UAsyncFunctionResultVoid* Result : ResultsToComplete)
	{
		if (Result == nullptr)
		{
			continue;
		}

		if (Error.IsEmpty())
		{
			Result->SetCompleted();
		}
		else
		{
			Result->SetError(Error);
		}
	}
}
