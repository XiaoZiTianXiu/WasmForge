// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"

#include "Editor.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorResult.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeState.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::StateTree::Tests
{

struct FStateTreeTest_EditorResult_CompilerVerdict : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		FStateTreeCompilerLog Log;
		Log.Report(EMessageSeverity::Warning, FStateTreeBindableStructDesc(), FText::FromString(TEXT("Warning")));
		FStateTreeEditorResult Result = FStateTreeEditorResult::MakeFromLog(true, Log);
		AITEST_TRUE(TEXT("Warnings preserve a successful compiler verdict"), Result.bSuccess);
		AITEST_EQUAL(TEXT("Warnings are retained"), Result.Messages.Num(), 1);

		Log.Report(EMessageSeverity::Error, FStateTreeBindableStructDesc(), FText::FromString(TEXT("Post-compile diagnostic")));
		Result = FStateTreeEditorResult::MakeFromLog(true, Log);
		AITEST_TRUE(TEXT("Diagnostics do not override the compiler verdict"), Result.bSuccess);
		AITEST_EQUAL(TEXT("All compiler diagnostics are retained"), Result.Messages.Num(), 2);

		Result = FStateTreeEditorResult::MakeFromLog(false, Log);
		AITEST_FALSE(TEXT("A failed compiler verdict remains a failure"), Result.bSuccess);
		AITEST_EQUAL(TEXT("A diagnosed failure needs no fallback"), Result.Messages.Num(), 2);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_EditorResult_CompilerVerdict, "System.StateTree.EditorResult.CompilerVerdict");

struct FStateTreeTest_EditorResult_EmptyLog : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FStateTreeCompilerLog Log;
		const FStateTreeEditorResult Success = FStateTreeEditorResult::MakeFromLog(true, Log);
		AITEST_TRUE(TEXT("An empty successful compile succeeds"), Success.bSuccess);
		AITEST_TRUE(TEXT("Success does not invent a diagnostic"), Success.Messages.IsEmpty());

		const FStateTreeEditorResult Failure = FStateTreeEditorResult::MakeFromLog(false, Log);
		AITEST_FALSE(TEXT("An empty failed compile fails"), Failure.bSuccess);
		AITEST_EQUAL(TEXT("An unexplained failure receives one diagnostic"), Failure.Messages.Num(), 1);
		AITEST_TRUE(TEXT("The fallback is an error"), Failure.Messages[0].Severity == EMessageSeverity::Error);
		AITEST_FALSE(TEXT("The fallback explains the failure"), Failure.Messages[0].Message.IsEmpty());
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_EditorResult_EmptyLog, "System.StateTree.EditorResult.EmptyLog");

struct FStateTreeTest_EditorResult_NullAsset : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_NOT_NULL(TEXT("The editor is available"), GEditor);
		UStateTreeEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>();
		AITEST_NOT_NULL(TEXT("The StateTree editing subsystem is available"), Subsystem);
		const FStateTreeEditorResult Result = Subsystem->CompileStateTreeWithResult(nullptr);
		AITEST_FALSE(TEXT("A null asset cannot compile"), Result.bSuccess);
		AITEST_EQUAL(TEXT("A null asset has one diagnostic"), Result.Messages.Num(), 1);
		AITEST_FALSE(TEXT("A null asset diagnostic is not empty"), Result.Messages[0].Message.IsEmpty());

		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const bool bLegacyResult = Subsystem->K2_CompileStateTree(nullptr);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		AITEST_FALSE(TEXT("The legacy bool API still reports failure"), bLegacyResult);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_EditorResult_NullAsset, "System.StateTree.EditorResult.NullAsset");

struct FStateTreeTest_EditorResult_MessageContext : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTreeState* State = NewObject<UStateTreeState>();
		State->Name = FName("ResultState");
		FStateTreeBindableStructDesc Item;
		Item.ID = FGuid::NewGuid();
		Item.Name = FName("ResultTask");
		Item.DataSource = EStateTreeBindableStructSource::Task;
		const FStateTreeEditorResult Result = FStateTreeEditorResult::MakeFailure(Item, FText::FromString(TEXT("Refused")), State);
		AITEST_FALSE(TEXT("A refusal is a failure"), Result.bSuccess);
		AITEST_EQUAL(TEXT("The diagnostic retains its state"), Result.Messages[0].State.Get(), State);
		AITEST_TRUE(TEXT("The diagnostic retains its item"), Result.Messages[0].Item.ID == Item.ID);
		const FString Message = Result.ToString();
		AITEST_TRUE(TEXT("Text output includes severity"), Message.Contains(FTokenizedMessage::GetSeverityText(EMessageSeverity::Error).ToString()));
		AITEST_TRUE(TEXT("Text output includes the state"), Message.Contains(State->Name.ToString()));
		AITEST_TRUE(TEXT("Text output includes the item"), Message.Contains(Item.Name.ToString()));
		AITEST_TRUE(TEXT("Text output includes the diagnostic"), Message.Contains(TEXT("Refused")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_EditorResult_MessageContext, "System.StateTree.EditorResult.MessageContext");

struct FStateTreeTest_EditorResult_ReflectedDiagnostics : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const UScriptStruct* ResultStruct = FStateTreeEditorResult::StaticStruct();
		const FArrayProperty* Messages = FindFProperty<FArrayProperty>(ResultStruct, FName("Messages"));
		AITEST_NOT_NULL(TEXT("Messages remain accessible through reflection"), Messages);
		const FStructProperty* MessageType = CastField<FStructProperty>(Messages->Inner);
		AITEST_NOT_NULL(TEXT("Messages remain structured diagnostics"), MessageType);
		AITEST_TRUE(TEXT("The reflected message payload is unchanged"), MessageType->Struct == FStateTreeCompilerLogMessage::StaticStruct());
		AITEST_NOT_NULL(TEXT("The compiler verdict remains reflected"), FindFProperty<FBoolProperty>(ResultStruct, FName("bSuccess")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_EditorResult_ReflectedDiagnostics, "System.StateTree.EditorResult.ReflectedDiagnostics");

}
