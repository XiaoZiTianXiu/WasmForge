// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslTextEdits.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FDslTextEditsSpec, "GraphDsl.TextEdits", GraphDslTest::Flags)
END_DEFINE_SPEC(FDslTextEditsSpec)

void FDslTextEditsSpec::Define()
{
	Describe(TEXT("ApplyTextEdits"), [this]()
	{
		It(TEXT("applies edits in order, each seeing the previous result"), [this]()
		{
			const TArray<FDslTextEdit> Edits = {
				{ TEXT("alpha"), TEXT("beta"), false },
				{ TEXT("beta gamma"), TEXT("done"), false },
			};
			TValueOrError<FString, FDslTextEditError> Result = ApplyTextEdits(TEXT("alpha gamma"), Edits);
			TestTrue(TEXT("succeeded"), Result.IsValid());
			if (Result.IsValid())
			{
				TestEqual(TEXT("result"), Result.GetValue(), FString(TEXT("done")));
			}
		});

		It(TEXT("requires a unique match when replace_all is false"), [this]()
		{
			const TArray<FDslTextEdit> Edits = { { TEXT("x"), TEXT("y"), false } };
			TValueOrError<FString, FDslTextEditError> Result = ApplyTextEdits(TEXT("x x x"), Edits);
			TestTrue(TEXT("failed"), Result.HasError());
			if (Result.HasError())
			{
				TestEqual(TEXT("failing index"), Result.GetError().EditIndex, 0);
				TestTrue(TEXT("mentions not unique"), Result.GetError().Message.Contains(TEXT("not unique")));
			}
		});

		It(TEXT("replaces all occurrences when replace_all is true"), [this]()
		{
			const TArray<FDslTextEdit> Edits = { { TEXT("x"), TEXT("z"), true } };
			TValueOrError<FString, FDslTextEditError> Result = ApplyTextEdits(TEXT("x x x"), Edits);
			TestTrue(TEXT("succeeded"), Result.IsValid());
			if (Result.IsValid())
			{
				TestEqual(TEXT("all replaced"), Result.GetValue(), FString(TEXT("z z z")));
			}
		});

		It(TEXT("is all-or-nothing: a later miss aborts the batch with nothing applied"), [this]()
		{
			// First edit would match; second does not. The whole batch fails and returns index 1.
			const TArray<FDslTextEdit> Edits = {
				{ TEXT("alpha"), TEXT("beta"), false },
				{ TEXT("nowhere"), TEXT("x"), false },
			};
			TValueOrError<FString, FDslTextEditError> Result = ApplyTextEdits(TEXT("alpha"), Edits);
			TestTrue(TEXT("failed"), Result.HasError());
			if (Result.HasError())
			{
				TestEqual(TEXT("failing index"), Result.GetError().EditIndex, 1);
				TestTrue(TEXT("names not found"), Result.GetError().Message.Contains(TEXT("not found")));
			}
		});

		It(TEXT("skips a no-op edit whose old_string equals new_string"), [this]()
		{
			const TArray<FDslTextEdit> Edits = {
				{ TEXT("same"), TEXT("same"), false },
				{ TEXT("keep"), TEXT("changed"), false },
			};
			TValueOrError<FString, FDslTextEditError> Result = ApplyTextEdits(TEXT("same keep"), Edits);
			TestTrue(TEXT("succeeded"), Result.IsValid());
			if (Result.IsValid())
			{
				TestEqual(TEXT("result"), Result.GetValue(), FString(TEXT("same changed")));
			}
		});

		It(TEXT("rejects an empty edit list"), [this]()
		{
			TValueOrError<FString, FDslTextEditError> Result = ApplyTextEdits(TEXT("anything"), {});
			TestTrue(TEXT("failed"), Result.HasError());
			if (Result.HasError())
			{
				TestEqual(TEXT("batch-level index"), Result.GetError().EditIndex, (int32)INDEX_NONE);
			}
		});

		It(TEXT("rejects an empty old_string with its index"), [this]()
		{
			const TArray<FDslTextEdit> Edits = { { TEXT(""), TEXT("x"), false } };
			TValueOrError<FString, FDslTextEditError> Result = ApplyTextEdits(TEXT("text"), Edits);
			TestTrue(TEXT("failed"), Result.HasError());
			if (Result.HasError())
			{
				TestEqual(TEXT("failing index"), Result.GetError().EditIndex, 0);
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
