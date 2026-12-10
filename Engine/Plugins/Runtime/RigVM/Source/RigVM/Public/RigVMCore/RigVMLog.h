// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/TokenizedMessage.h"

#define UE_API RIGVM_API

struct FRigVMLogSettings
{
	FRigVMLogSettings(EMessageSeverity::Type InSeverity, bool InLogOnce = true)
		: Severity(InSeverity)
		, bLogOnce(InLogOnce)
	{}

	EMessageSeverity::Type Severity;
	bool bLogOnce;
};

struct FRigVMLog
{
public:

	FRigVMLog() {}
	virtual ~FRigVMLog() = default;

#if WITH_EDITOR
	struct FLogEntry
	{
		FLogEntry(EMessageSeverity::Type InSeverity, const FName& InFunctionName, int32 InInstructionIndex, const FString& InMessage, bool bInLogOnce = true)
		: Severity(InSeverity)
		, FunctionName(InFunctionName)
		, InstructionIndex(InInstructionIndex)
		, Message(InMessage)
		, bLogOnce(bInLogOnce)
		, bReported(false)
		{}

		EMessageSeverity::Type Severity;
		FName FunctionName;
		int32 InstructionIndex;
		FString Message;

		/**
		 * Mirrors FRigVMLogSettings::bLogOnce from the call that reported this entry. False means
		 * one instruction may legitimately report a number of entries - a print node driven by a
		 * loop reports once per iteration - so RemoveRedundantEntries() keeps all of them until
		 * they have been reported.
		 */
		bool bLogOnce;

		/**
		 * True once a report pass has considered the entry, whether or not it reached the output log,
		 * since logging may be disabled or the deduplication in URigVMHost may have dropped it.
		 * Entries outlive the evaluation that reported them in order to drive the notes shown on the
		 * nodes, so this keeps them from being logged again on every later evaluation and tells
		 * RemoveRedundantEntries() which of them are free to be collapsed.
		 */
		bool bReported;
	};
	TArray<FLogEntry> Entries;
	TMap<FString, bool> KnownMessages;

	UE_API TArray<FLogEntry> GetEntries(EMessageSeverity::Type InSeverity = EMessageSeverity::Info, bool bIncludeHigherSeverity = true);
#endif

	UE_API virtual void Reset();
	UE_API virtual void Report(const FRigVMLogSettings& InLogSettings, const FName& InFunctionName, int32 InInstructionIndex, const FString& InMessage);

#if WITH_EDITOR
	UE_API void RemoveRedundantEntries();

	/** Marks every entry as not yet reported, so that they are forwarded to the output log again */
	UE_API void ClearReportedFlags();
#endif
};

#undef UE_API
