// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EngineTestMetaSoundBuilder.h"
#include "MetasoundAssetBase.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendDocumentBuilder.h"
#include "MetasoundUObjectRegistry.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace EngineTestMetaSoundModifyContextPrivate
{
	// Graph input "Frequency" connectable to a Sine node's "Frequency" input. Modify context is reset on return.
	struct FModifyContextTestGraph
	{
		UMetaSoundPatchBuilder* Builder = nullptr;
		FMetaSoundBuilderNodeOutputHandle InputNodeOutput;
		FMetaSoundBuilderNodeInputHandle OscNodeInput;

		// False when setup failed. Edge validity is checkf'd in AddEdge, so tests must bail rather than continue.
		bool IsValid() const
		{
			return Builder && InputNodeOutput.IsSet() && OscNodeInput.IsSet();
		}

		FMetaSoundFrontendDocumentBuilder& GetDocBuilder() const
		{
			return Builder->GetBuilder();
		}

		FMetasoundFrontendDocumentModifyContext& GetModifyContext() const
		{
			UObject& MetaSound = GetDocBuilder().CastDocumentObjectChecked<UObject>();
			FMetasoundAssetBase* MetaSoundAsset = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(&MetaSound);
			check(MetaSoundAsset);
			return MetaSoundAsset->GetModifyContext();
		}

		FMetasoundFrontendEdge MakeEdge() const
		{
			return FMetasoundFrontendEdge { InputNodeOutput.NodeID, InputNodeOutput.VertexID, OscNodeInput.NodeID, OscNodeInput.VertexID };
		}
	};

	FModifyContextTestGraph CreateTestGraph(FAutomationTestBase& Test, FName BuilderName)
	{
		using namespace EngineTestMetaSoundPatchBuilderPrivate;
		using namespace Metasound;

		FModifyContextTestGraph Graph;
		Graph.Builder = &CreatePatchBuilderChecked(Test, BuilderName, { });

		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		const FMetaSoundNodeHandle OscNode = Graph.Builder->AddNodeByClassName({ "UE", "Sine", "Audio" }, Result, 1);
		Test.AddErrorIfFalse(Result == EMetaSoundBuilderResult::Succeeded && OscNode.IsSet(), TEXT("Failed to add Sine node"));

		FMetasoundFrontendLiteral Literal;
		Literal.Set(100.0f);
		Graph.InputNodeOutput = Graph.Builder->AddGraphInputNode("Frequency", GetMetasoundDataTypeName<float>(), Literal, Result);
		Test.AddErrorIfFalse(Result == EMetaSoundBuilderResult::Succeeded && Graph.InputNodeOutput.IsSet(), TEXT("Failed to add graph input"));

		Graph.OscNodeInput = Graph.Builder->FindNodeInputByName(OscNode, "Frequency", Result);
		Test.AddErrorIfFalse(Result == EMetaSoundBuilderResult::Succeeded && Graph.OscNodeInput.IsSet(), TEXT("Failed to find Sine node input"));

		Graph.GetModifyContext().Reset();
		return Graph;
	}

	void TestContextClean(FAutomationTestBase& Test, const FMetasoundFrontendDocumentModifyContext& Context)
	{
		Test.TestFalse(TEXT("Document modified"), Context.GetDocumentModified());
		Test.TestTrue(TEXT("No nodes modified"), Context.GetNodeIDsModified().IsEmpty());
	}
} // namespace EngineTestMetaSoundModifyContextPrivate

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioMetaSoundModifyContextAddEdge, "Audio.Metasound.FrontendDocumentBuilder.AddEdgeMarksBothNodesModified", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAudioMetaSoundModifyContextAddEdge::RunTest(const FString& Parameters)
{
	using namespace EngineTestMetaSoundModifyContextPrivate;

	const FModifyContextTestGraph Graph = CreateTestGraph(*this, "ModifyContextAddEdge_Test");
	if (!Graph.IsValid())
	{
		return false;
	}

	Graph.GetDocBuilder().AddEdge(Graph.MakeEdge());

	const FMetasoundFrontendDocumentModifyContext& Context = Graph.GetModifyContext();
	TestTrue(TEXT("Document modified"), Context.GetDocumentModified());
	TestTrue(TEXT("Output node modified"), Context.GetNodeIDsModified().Contains(Graph.InputNodeOutput.NodeID));
	TestTrue(TEXT("Input node modified"), Context.GetNodeIDsModified().Contains(Graph.OscNodeInput.NodeID));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioMetaSoundModifyContextRemoveEdge, "Audio.Metasound.FrontendDocumentBuilder.RemoveEdgeMarksBothNodesModified", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAudioMetaSoundModifyContextRemoveEdge::RunTest(const FString& Parameters)
{
	using namespace EngineTestMetaSoundModifyContextPrivate;

	const FModifyContextTestGraph Graph = CreateTestGraph(*this, "ModifyContextRemoveEdge_Test");
	if (!Graph.IsValid())
	{
		return false;
	}

	Graph.GetDocBuilder().AddEdge(Graph.MakeEdge());
	Graph.GetModifyContext().Reset();

	TestTrue(TEXT("Edge removed"), Graph.GetDocBuilder().RemoveEdge(Graph.MakeEdge()));

	const FMetasoundFrontendDocumentModifyContext& Context = Graph.GetModifyContext();
	TestTrue(TEXT("Document modified"), Context.GetDocumentModified());
	TestTrue(TEXT("Output node modified"), Context.GetNodeIDsModified().Contains(Graph.InputNodeOutput.NodeID));
	TestTrue(TEXT("Input node modified"), Context.GetNodeIDsModified().Contains(Graph.OscNodeInput.NodeID));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioMetaSoundModifyContextRemoveMissingEdge, "Audio.Metasound.FrontendDocumentBuilder.RemoveMissingEdgeLeavesContextClean", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAudioMetaSoundModifyContextRemoveMissingEdge::RunTest(const FString& Parameters)
{
	using namespace EngineTestMetaSoundModifyContextPrivate;

	const FModifyContextTestGraph Graph = CreateTestGraph(*this, "ModifyContextRemoveMissingEdge_Test");
	if (!Graph.IsValid())
	{
		return false;
	}

	TestFalse(TEXT("Edge removed"), Graph.GetDocBuilder().RemoveEdge(Graph.MakeEdge()));
	TestContextClean(*this, Graph.GetModifyContext());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioMetaSoundModifyContextSetNodeComment, "Audio.Metasound.FrontendDocumentBuilder.SetNodeCommentMarksNodeModified", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAudioMetaSoundModifyContextSetNodeComment::RunTest(const FString& Parameters)
{
	using namespace EngineTestMetaSoundModifyContextPrivate;

	const FModifyContextTestGraph Graph = CreateTestGraph(*this, "ModifyContextSetNodeComment_Test");
	if (!Graph.IsValid())
	{
		return false;
	}

	const FGuid& NodeID = Graph.OscNodeInput.NodeID;

	TestTrue(TEXT("Comment set"), Graph.GetDocBuilder().SetNodeComment(NodeID, TEXT("Comment")));
	TestTrue(TEXT("Node modified after SetNodeComment"), Graph.GetModifyContext().GetNodeIDsModified().Contains(NodeID));

	Graph.GetModifyContext().Reset();
	TestTrue(TEXT("Case-only comment change set"), Graph.GetDocBuilder().SetNodeComment(NodeID, TEXT("COMMENT")));
	TestTrue(TEXT("Node modified after case-only SetNodeComment"), Graph.GetModifyContext().GetNodeIDsModified().Contains(NodeID));

	Graph.GetModifyContext().Reset();
	TestTrue(TEXT("Comment visibility set"), Graph.GetDocBuilder().SetNodeCommentVisible(NodeID, true));
	TestTrue(TEXT("Node modified after SetNodeCommentVisible"), Graph.GetModifyContext().GetNodeIDsModified().Contains(NodeID));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioMetaSoundModifyContextSetSameNodeComment, "Audio.Metasound.FrontendDocumentBuilder.SetSameNodeCommentLeavesContextClean", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAudioMetaSoundModifyContextSetSameNodeComment::RunTest(const FString& Parameters)
{
	using namespace EngineTestMetaSoundModifyContextPrivate;

	const FModifyContextTestGraph Graph = CreateTestGraph(*this, "ModifyContextSetSameNodeComment_Test");
	if (!Graph.IsValid())
	{
		return false;
	}

	const FGuid& NodeID = Graph.OscNodeInput.NodeID;
	Graph.GetDocBuilder().SetNodeComment(NodeID, TEXT("Comment"));
	Graph.GetDocBuilder().SetNodeCommentVisible(NodeID, true);
	Graph.GetModifyContext().Reset();

	TestTrue(TEXT("Same comment set"), Graph.GetDocBuilder().SetNodeComment(NodeID, TEXT("Comment")));
	TestTrue(TEXT("Same comment visibility set"), Graph.GetDocBuilder().SetNodeCommentVisible(NodeID, true));
	TestContextClean(*this, Graph.GetModifyContext());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioMetaSoundModifyContextSetUnknownNodeComment, "Audio.Metasound.FrontendDocumentBuilder.SetUnknownNodeCommentLeavesContextClean", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAudioMetaSoundModifyContextSetUnknownNodeComment::RunTest(const FString& Parameters)
{
	using namespace EngineTestMetaSoundModifyContextPrivate;

	const FModifyContextTestGraph Graph = CreateTestGraph(*this, "ModifyContextSetUnknownNodeComment_Test");
	if (!Graph.IsValid())
	{
		return false;
	}

	const FGuid UnknownNodeID = FGuid::NewGuid();

	TestFalse(TEXT("Comment set"), Graph.GetDocBuilder().SetNodeComment(UnknownNodeID, TEXT("Comment")));
	TestFalse(TEXT("Comment visibility set"), Graph.GetDocBuilder().SetNodeCommentVisible(UnknownNodeID, true));
	TestContextClean(*this, Graph.GetModifyContext());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
