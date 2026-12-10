// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGEditorSubsystem.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGSettings.h"
#include "Elements/PCGAttributeNoise.h"
#include "Misc/AutomationTest.h"
#include "Tests/PCGEditorScriptingTestFixture.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FPCGEditorScriptingCommentBoxSpec, "Plugins.PCG.Editor.Scripting.CommentBox", PCGEditorScriptingTest::Flags)
	PCG_TEST_EXCEPTION_HELPERS()

	TStrongObjectPtr<UPCGGraph> Graph;
	TStrongObjectPtr<UPCGNode> SeedNode;
END_DEFINE_SPEC(FPCGEditorScriptingCommentBoxSpec)

void FPCGEditorScriptingCommentBoxSpec::Define()
{
	BeforeEach([this]()
	{
		ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		Graph.Reset(PCGEditorScriptingTest::MakeTransientGraph());
		UPCGSettings* IgnoredDefaults = nullptr;
		SeedNode.Reset(Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults));
	});

	AfterEach([this]()
	{
		Graph.Reset();
		SeedNode.Reset();
		if (ExceptionHandler.IsValid())
		{
			ExpectNoException();
		}
	});

	Describe(TEXT("AddCommentBox"), [this]()
	{
		It(TEXT("returns a guid that exists on the graph"), [this]()
		{
			FString CommentId;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				CommentId = PCGEditorScriptingTest::GetSubsystem().AddCommentBox(Graph.Get(), {SeedNode.Get()}, TEXT("first"));
			});
			TestFalse(TEXT("AddCommentBox returned an id"), CommentId.IsEmpty());

			const TArray<FPCGGraphCommentNodeData>& Comments = Graph->GetCommentNodes();
			const bool bFound = Comments.ContainsByPredicate(
				[&](const FPCGGraphCommentNodeData& C) { return C.GUID.ToString() == CommentId; });
			TestTrue(TEXT("Graph contains the new comment box"), bFound);
		});
	});

	Describe(TEXT("UpdateCommentBox"), [this]()
	{
		It(TEXT("changes the comment text"), [this]()
		{
			FString CommentId;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				CommentId = PCGEditorScriptingTest::GetSubsystem().AddCommentBox(Graph.Get(), {SeedNode.Get()}, TEXT("old"));
			});
			if (!TestFalse(TEXT("AddCommentBox returned an id"), CommentId.IsEmpty()))
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().UpdateCommentBox(Graph.Get(), CommentId, {}, TEXT("new"));
			});

			const TArray<FPCGGraphCommentNodeData>& Comments = Graph->GetCommentNodes();
			const FPCGGraphCommentNodeData* Found = Comments.FindByPredicate(
				[&](const FPCGGraphCommentNodeData& C) { return C.GUID.ToString() == CommentId; });
			TestNotNull(TEXT("Comment still on graph"), Found);
			if (Found == nullptr)
			{
				return;
			}

			{
				TestEqual(TEXT("Comment text"), Found->NodeComment, TEXT("new"));
			}
		});

		It(TEXT("rejects a non-existent comment id"), [this]()
		{
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().UpdateCommentBox(Graph.Get(),
					TEXT("00000000-0000-0000-0000-000000000000"), {}, TEXT("new"));
			});

			ExpectExceptionContains(TEXT("No Comment with the given id"));
		});
	});

	Describe(TEXT("RemoveCommentBox"), [this]()
	{
		It(TEXT("removes a comment box from the graph"), [this]()
		{
			FString CommentId;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				CommentId = PCGEditorScriptingTest::GetSubsystem().AddCommentBox(Graph.Get(), {SeedNode.Get()}, TEXT("doomed"));
			});
			if (!TestFalse(TEXT("AddCommentBox returned an id"), CommentId.IsEmpty()))
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().RemoveCommentBox(Graph.Get(), CommentId);
			});

			const TArray<FPCGGraphCommentNodeData>& Comments = Graph->GetCommentNodes();
			const bool bStillThere = Comments.ContainsByPredicate(
				[&](const FPCGGraphCommentNodeData& C) { return C.GUID.ToString() == CommentId; });
			TestFalse(TEXT("Comment removed from graph"), bStillThere);
		});

		It(TEXT("rejects a non-existent comment id"), [this]()
		{
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().RemoveCommentBox(Graph.Get(),
					TEXT("00000000-0000-0000-0000-000000000000"));
			});

			ExpectExceptionContains(TEXT("No Comment with the given id"));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
