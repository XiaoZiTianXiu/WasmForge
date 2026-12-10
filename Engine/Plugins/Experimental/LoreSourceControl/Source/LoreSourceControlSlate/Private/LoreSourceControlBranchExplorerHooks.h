// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "JsonObjectWrapper.h"
#include "JsonObjectConverter.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "LoreSourceControlBranchExplorerHooks.generated.h"

class SWebBrowser;
class ILoreSourceControlBranchExplorerController;

USTRUCT()
struct FUrcPayload
{
	GENERATED_BODY()

	UPROPERTY()
	FString TagName;

	UPROPERTY()
	FString Data;
};

// USTRUCT equivalents of Rust structs.

USTRUCT()
struct FBranchListArgs
{
	GENERATED_BODY()

	UPROPERTY()
	bool OnlyLocal = false;
};

USTRUCT()
struct FRevisionHistoryArgs
{
	GENERATED_BODY()

	UPROPERTY()
	FString Revision;

	UPROPERTY()
	FString Branch;

	UPROPERTY()
	bool OnlyRemote = false;

	UPROPERTY()
	bool OnlyLocal = false;

	UPROPERTY()
	uint32 Length = 0;
};

USTRUCT()
struct FRevisionInfoArgs
{
	GENERATED_BODY()

	UPROPERTY()
	FString Revision;

	UPROPERTY()
	bool Delta = false;

	UPROPERTY()
	bool Metadata = false;
};

USTRUCT()
struct FAuthUserInfoArgs
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FString> Ids;
};

UENUM()
enum class EUrcBranchLocation
{
	local = 0,
	remote = 1
};

USTRUCT()
struct FUrcCompleteEventData
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Status = 0;  // 0 = success, non-zero = error or partial
};

USTRUCT()
struct FUrcEndEventData
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Unused = 0;
};

USTRUCT()
struct FUrcBranchListBeginEventData
{
	GENERATED_BODY()

	UPROPERTY()
	EUrcBranchLocation Location = EUrcBranchLocation::local;
};

USTRUCT()
struct FUrcBranchPoint
{
	GENERATED_BODY()

	UPROPERTY()
	FString Branch;

	UPROPERTY()
	FString Revision;
};

USTRUCT()
struct FUrcBranchListEntryEventData
{
	GENERATED_BODY()

	UPROPERTY()
	EUrcBranchLocation Location = EUrcBranchLocation::local;

	UPROPERTY()
	FString Id;

	UPROPERTY()
	FString Name;

	UPROPERTY()
	FString Category;

	UPROPERTY()
	FString Latest;

	UPROPERTY()
	TArray<FUrcBranchPoint> Stack;

	UPROPERTY()
	FString Creator;

	UPROPERTY()
	uint64 Created = 0;

	UPROPERTY()
	bool IsCurrent = false;
};

USTRUCT()
struct FUrcBranchListEndEventData
{
	GENERATED_BODY()

	UPROPERTY()
	EUrcBranchLocation Location = EUrcBranchLocation::local;

	UPROPERTY()
	uint64 Count = 0;
};

USTRUCT()
struct FUrcRevisionHistoryEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString Repository;

	UPROPERTY()
	FString Branch;
};

USTRUCT()
struct FUrcRevisionHistoryEntryEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString Revision;

	UPROPERTY()
	uint64 RevisionNumber = 0;

	UPROPERTY()
	FString Parent[2];
};

USTRUCT()
struct FUrcRevisionInfoEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString Repository;

	UPROPERTY()
	FString Revision;

	UPROPERTY()
	uint64 RevisionNumber = 0;

	UPROPERTY()
	FString Parent[2];
};

USTRUCT()
struct FUrcMetadata
{
	GENERATED_BODY()

	UPROPERTY()
	FString Key;

	UPROPERTY()
	FUrcPayload Value;
};

USTRUCT()
struct FAuthUserInfoEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString Id;

	UPROPERTY()
	FString Name;
};

// USTRUCTs for sending events to CEF.

USTRUCT()
struct FBranchExplorerEventCommand
{
	GENERATED_BODY()

	UPROPERTY()
	FString Id;

	UPROPERTY()
	FString CommandName;

	UPROPERTY()
	FString Event;
};

// USTRUCTs for custom events from the editor

USTRUCT()
struct FBranchExplorerFocusRevisionEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString BranchId;

	UPROPERTY()
	FString RevisionId;
};

USTRUCT()
struct FBranchExplorerBranchSwitchedEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString BranchId;

	UPROPERTY()
	FString RevisionId;
};

USTRUCT()
struct FBranchExplorerBranchCreatedEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString BranchId;
};

USTRUCT()
struct FBranchExplorerBranchDeletedEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString BranchId;
};

USTRUCT()
struct FBranchExplorerRevisionCommittedEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString BranchId;

	UPROPERTY()
	FString RevisionId;
};

USTRUCT()
struct FBranchExplorerBranchPushedEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString BranchId;

	UPROPERTY()
	FString RevisionId;

	UPROPERTY()
	FString UserId;
};

USTRUCT()
struct FBranchExplorerBranchSyncedEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString RevisionId;
};

USTRUCT()
struct FBranchExplorerCultureEventData
{
	GENERATED_BODY()

	UPROPERTY()
	FString Language;

	UPROPERTY()
	FString Locale;
};

USTRUCT()
struct FBranchExplorerFilterEventData
{
	GENERATED_BODY()

	UPROPERTY()
	bool ShowAllPersonalBranches = false;

	UPROPERTY()
	TArray<FString> ShownPersonalBranchOwners;
};

USTRUCT()
struct FBranchExplorerVisibleArchivedBranchesEventData
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FString> ArchivedBranchIds;
};

USTRUCT()
struct FBranchExplorerRewoundStateChangedEventData
{
	GENERATED_BODY()

	UPROPERTY()
	bool RewoundState = false;
};

UCLASS()
class ULoreSourceControlBranchExplorerHooks : public UObject
{
	GENERATED_BODY()

public:

	/** The Web Browser object used to execute remote JavaScript. */
	TSharedPtr<SWebBrowser> WebBrowser;

	/** The Branch Explorer controller used to interact with Branch Explorer data */
	TSharedPtr<ILoreSourceControlBranchExplorerController> Controller;

	/** Process the invoke command sent by the CEF. */
	UFUNCTION()
	void LoreInvoke(const FString& CorrelationId, const FString& CommandName, const FString& Args);

	/** Process any invoke command sent by the CEF which can be handled immediately. */
	bool FilterImmediate(const FString& CorrelationId, const FString& CommandName, const FString& Args);

	/** Send an event to the CEF. */
	void SendEvent(const FString& CorrelationId, const FString& CommandName, const FString& Args);

	/** Templated version of SendEvent. Will serialize InEventData USTRUCT into a json string */
	template<typename T>
	void SendEvent(const FString& CorrelationId, const FString& CommandName, const FString& InEventName, const T& InEventData)
	{
		if (const TSharedPtr<FJsonObject> EventJson = FJsonObjectConverter::UStructToJsonObject(InEventData))
		{
			TSharedPtr<FJsonObject> EventPayload = MakeShared<FJsonObject>();
			EventPayload->SetStringField(TEXT("tagName"), InEventName);
			EventPayload->SetObjectField(TEXT("data"), EventJson);

			FString SerializedString;
			TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&SerializedString);

			if (FJsonSerializer::Serialize(EventPayload, Writer))
			{
				SendEvent(CorrelationId, CommandName, SerializedString);
			}
		}
	}
};
