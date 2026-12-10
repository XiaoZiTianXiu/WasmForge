// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeEditorResult.h"

#include "Logging/TokenizedMessage.h"
#include "StateTreeCompilerLog.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeEditorResult)

#define LOCTEXT_NAMESPACE "StateTreeEditor"

FStateTreeEditorResult FStateTreeEditorResult::MakeFromLog(const bool bSuccess, const FStateTreeCompilerLog& InLog)
{
	FStateTreeEditorResult Result;
	Result.bSuccess = bSuccess;
	Result.Messages.Append(InLog.GetMessages());
	if (!bSuccess && Result.Messages.IsEmpty())
	{
		Result.Messages.Emplace(EMessageSeverity::Error, nullptr, FStateTreeBindableStructDesc(),
			LOCTEXT("OperationFailedWithoutDiagnostics", "The StateTree operation failed without reporting a diagnostic."));
	}

	return Result;
}

FString FStateTreeEditorDiagnostics::ToString() const
{
	TArray<FString> MessageStrings;
	MessageStrings.Reserve(Messages.Num());
	for (const FStateTreeCompilerLogMessage& Message : Messages)
	{
		MessageStrings.Add(FString::Printf(TEXT("%s: %s"),
			*FTokenizedMessage::GetSeverityText(Message.Severity).ToString(), *LexToString(Message)));
	}

	return FString::Join(MessageStrings, TEXT("; "));
}

#undef LOCTEXT_NAMESPACE
