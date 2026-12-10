// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Dataflow/DataflowEditorBlueprintLibrary.h"
#include "Dataflow/DataflowObject.h"
#include "Dataflow/DataflowScriptingSubsystem.h"
#include "Editor.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

namespace UE::DataflowEditorBlueprintLibrary::Tests
{
	UDataflow* CreateTransientDataflow()
	{
		return NewObject<UDataflow>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	}

	UDataflowScriptingSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UDataflowScriptingSubsystem>() : nullptr;
	}

	const FDataflowPropertyInfo* FindProperty(const FDataflowNodeInfo& Node, const FString& PropertyName)
	{
		return Node.Properties.FindByPredicate([&PropertyName](const FDataflowPropertyInfo& Property)
		{
			return Property.Name == PropertyName;
		});
	}
}

// The library calls UDataflowScriptingSubsystem for the functions they share; this checks that they still do their job.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowEditorBlueprintLibraryTest, "Plugins.Dataflow.EditorBlueprintLibrary", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowEditorBlueprintLibraryTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowEditorBlueprintLibrary::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();

	const FName First = UDataflowEditorBlueprintLibrary::AddDataflowNode(Dataflow, TEXT("FDataflowMathAddNode"), TEXT("Add_1"), FVector2D(0.0, 0.0));
	const FName Second = UDataflowEditorBlueprintLibrary::AddDataflowNode(Dataflow, TEXT("FDataflowMathAddNode"), TEXT("Add_2"), FVector2D(300.0, 0.0));
	TestEqual(TEXT("AddDataflowNode returns the node name"), First, FName(TEXT("Add_1")));

	TestTrue(TEXT("ConnectDataflowNodes links the pins"), UDataflowEditorBlueprintLibrary::ConnectDataflowNodes(Dataflow, First, TEXT("Result"), Second, TEXT("A")));
	TestEqual(TEXT("The link is in the graph"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Links.Num(), 1);

	TestTrue(TEXT("SetDataflowNodeProperty sets the property"), UDataflowEditorBlueprintLibrary::SetDataflowNodeProperty(Dataflow, Second, TEXT("B"), TEXT("(Value=3.000000)")));
	const FDataflowNodeInfo SecondInfo = Subsystem->GetNodeInfo(Dataflow, Second.ToString());
	const FDataflowPropertyInfo* PropertyB = FindProperty(SecondInfo, TEXT("B"));
	TestTrue(TEXT("The property value reaches the node"), PropertyB && PropertyB->Value.Contains(TEXT("3.0")));

	UGeometryCollection* Asset = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	TestTrue(TEXT("SetDataflowFromTemplate embeds a copy of the template"), UDataflowEditorBlueprintLibrary::SetDataflowFromTemplate(Dataflow, Asset));
	const UDataflow* Embedded = Subsystem->GetDataflowFromAsset(Asset);
	TestTrue(TEXT("The embedded graph has the template's nodes"), Embedded && Embedded != Dataflow && Subsystem->GetGraphInfo(const_cast<UDataflow*>(Embedded), TEXT("")).Nodes.Num() == 2);

	AddExpectedErrorPlain(TEXT("[NotFound:NodeType]"));
	TestEqual(TEXT("AddDataflowNode returns None for an unknown type"), UDataflowEditorBlueprintLibrary::AddDataflowNode(Dataflow, TEXT("FNotADataflowNode"), NAME_None, FVector2D::ZeroVector), FName(NAME_None));
	AddExpectedErrorPlain(TEXT("[NotFound:Missing]"));
	TestFalse(TEXT("SetDataflowNodeProperty returns false for an unknown property"), UDataflowEditorBlueprintLibrary::SetDataflowNodeProperty(Dataflow, Second, TEXT("Missing"), TEXT("1")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
