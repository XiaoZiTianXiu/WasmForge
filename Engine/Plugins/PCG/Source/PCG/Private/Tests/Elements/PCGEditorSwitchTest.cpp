// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "PCGCommon.h"
#include "PCGContext.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "Elements/PCGTransformPoints.h"
#include "Elements/ControlFlow/PCGEditorSwitch.h"
#include "Graph/PCGGraphCompiler.h"
#include "Tests/PCGTestsCommon.h"

namespace PCGEditorSwitchTest
{
    static UPCGNode* AddGatedTransformNode(UPCGGraph* Graph, UPCGNode* SourceNode, UPCGNode* SwitchNode, FName SwitchPinLabel)
    {
        UPCGTransformPointsSettings* Settings = nullptr;
        UPCGNode* Node = Graph->AddNodeOfType<UPCGTransformPointsSettings>(Settings);
        Settings->bExecutionDependencyRequired = true;
        // Pin status is baked during node creation, so refresh to make the execution dependency pin Required.
        Node->UpdateAfterSettingsChangeDuringCreation();

        Graph->AddEdge(SourceNode, PCGPinConstants::DefaultOutputLabel, Node, PCGPinConstants::DefaultInputLabel);
        Graph->AddEdge(SwitchNode, SwitchPinLabel, Node, PCGPinConstants::DefaultExecutionDependencyLabel);

        return Node;
    }

    static bool ContainsNode(const TArray<FPCGGraphTask>& Tasks, const UPCGNode* Node)
    {
        return Tasks.ContainsByPredicate([Node](const FPCGGraphTask& Task) { return Task.Node == Node; });
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCGEditorSwitchTest_EditorCompileCulls, "Plugins.PCG.EditorSwitch.EditorCompileCulls", PCGTestsCommon::TestFlags)

bool FPCGEditorSwitchTest_EditorCompileCulls::RunTest(const FString& Parameters)
{
    UPCGGraph* Graph = NewObject<UPCGGraph>(GetTransientPackage(), NAME_None, RF_Transient);
    Graph->DisableNotificationsForEditor();

    const FTransform PointTransform = FTransform::Identity;
    UPCGNode* CreatePointsNode = PCGTestsCommon::AddCreatePointsNode(Graph, MakeArrayView(&PointTransform, 1));

    UPCGEditorSwitchSettings* SwitchSettings = nullptr;
    UPCGNode* SwitchNode = Graph->AddNodeOfType<UPCGEditorSwitchSettings>(SwitchSettings);

    UTEST_TRUE("With Editor pin is statically active in the editor", SwitchSettings->IsPinStaticallyActive(PCGEditorSwitchConstants::WithEditorLabel));
    UTEST_FALSE("Standalone pin is statically inactive in the editor", SwitchSettings->IsPinStaticallyActive(PCGEditorSwitchConstants::StandaloneLabel));

    UPCGNode* WithEditorNode = PCGEditorSwitchTest::AddGatedTransformNode(Graph, CreatePointsNode, SwitchNode, PCGEditorSwitchConstants::WithEditorLabel);
    UPCGNode* StandaloneNode = PCGEditorSwitchTest::AddGatedTransformNode(Graph, CreatePointsNode, SwitchNode, PCGEditorSwitchConstants::StandaloneLabel);

    FPCGGraphCompiler Compiler;
    FPCGStackContext StackContext;
    const TArray<FPCGGraphTask> Tasks = Compiler.GetCompiledTasks(Graph, PCGHiGenGrid::UninitializedGridSize(), StackContext, /*bIsTopGraph=*/true);

    UTEST_TRUE("Compiled tasks not empty", !Tasks.IsEmpty());
    UTEST_TRUE("Switch node compiled", PCGEditorSwitchTest::ContainsNode(Tasks, SwitchNode));
    UTEST_TRUE("Node gated by With Editor kept", PCGEditorSwitchTest::ContainsNode(Tasks, WithEditorNode));
    UTEST_FALSE("Node gated by Standalone culled", PCGEditorSwitchTest::ContainsNode(Tasks, StandaloneNode));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCGEditorSwitchTest_Passthrough, "Plugins.PCG.EditorSwitch.Passthrough", PCGTestsCommon::TestFlags)

bool FPCGEditorSwitchTest_Passthrough::RunTest(const FString& Parameters)
{
    PCGTestsCommon::FTestData TestData;
    UPCGEditorSwitchSettings* TestSettings = PCGTestsCommon::GenerateSettings<UPCGEditorSwitchSettings>(TestData);
    const FPCGElementPtr TestElement = TestSettings->GetElement();
    UTEST_TRUE("Test element created and valid", TestElement.IsValid());

    FPCGTaggedData& InputTaggedData = TestData.InputData.TaggedData.Emplace_GetRef();
    InputTaggedData.Data = PCGTestsCommon::CreateEmptyPointData();
    InputTaggedData.Pin = PCGPinConstants::DefaultInputLabel;

    const TUniquePtr<FPCGContext> TestContext = TestData.InitializeTestContext();
    UTEST_TRUE("Test context created and valid", TestContext.IsValid());

    while (!TestElement->Execute(TestContext.Get()))
    {
    }

    const TArray<FPCGTaggedData> WithEditorOutput = TestContext->OutputData.GetInputsByPin(PCGEditorSwitchConstants::WithEditorLabel);
    const TArray<FPCGTaggedData> StandaloneOutput = TestContext->OutputData.GetInputsByPin(PCGEditorSwitchConstants::StandaloneLabel);

    UTEST_EQUAL("Input forwarded to With Editor", WithEditorOutput.Num(), 1);
    UTEST_TRUE("Nothing forwarded to Standalone", StandaloneOutput.IsEmpty());

    return true;
}

#endif // WITH_EDITOR
