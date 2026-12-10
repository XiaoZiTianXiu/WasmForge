// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CQTest.h"

#include "Editor.h"
#include "LiveCodingToolset.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "UObject/StrongObjectPtr.h"

TEST_CLASS(LiveCodingToolsetTest, "AIAssistant.Toolsets.LiveCodingToolset")
{
	TEST_METHOD(Subsystem_IsAvailable)
	{
		ULiveCodingToolset* Subsystem = GEditor->GetEditorSubsystem<ULiveCodingToolset>();
		ASSERT_THAT(IsNotNull(Subsystem));
	}

	TEST_METHOD(Subsystem_RegistersToolsetByDefault)
	{
		// The subsystem registers itself in Initialize when the
		// LiveCodingToolset.Enable CVar is true (the default).
		ASSERT_THAT(IsTrue(UToolsetRegistry::IsToolsetClassRegistered(ULiveCodingToolset::StaticClass())));
	}

	TEST_METHOD(CompileLiveCoding_EventuallyResolvesWithResult)
	{
		UAsyncFunctionResultString* Result = ULiveCodingToolset::CompileLiveCoding();
		ASSERT_THAT(IsNotNull(Result));

		TStrongObjectPtr<UAsyncFunctionResultString> ResultRef(Result);
		TestCommandBuilder
			.StartWhen([ResultRef]() { return ResultRef->bIsComplete; }, FTimespan::FromSeconds(60))
			.Then([this, ResultRef]()
			{
				ASSERT_THAT(IsFalse(ResultRef->Error.IsEmpty() && ResultRef->Value.IsEmpty()));
			});
	}

	TEST_METHOD(TryTimeout_ResolvesErrorWhenStillPending)
	{
		TStrongObjectPtr<UAsyncFunctionResultString> ResultRef(NewObject<UAsyncFunctionResultString>());

		const bool bTimedOut = ULiveCodingToolset::TryTimeout(*ResultRef);

		ASSERT_THAT(IsTrue(bTimedOut));
		ASSERT_THAT(IsTrue(ResultRef->bIsComplete));
		ASSERT_THAT(IsFalse(ResultRef->Error.IsEmpty()));
	}

	TEST_METHOD(TryTimeout_LeavesAlreadyCompletedResultUntouched)
	{
		TStrongObjectPtr<UAsyncFunctionResultString> ResultRef(NewObject<UAsyncFunctionResultString>());
		ResultRef->SetValue(TEXT("already done"));

		const bool bTimedOut = ULiveCodingToolset::TryTimeout(*ResultRef);

		ASSERT_THAT(IsFalse(bTimedOut));
		ASSERT_THAT(IsTrue(ResultRef->Error.IsEmpty()));
		ASSERT_THAT(IsTrue(ResultRef->Value == TEXT("already done")));
	}
};
