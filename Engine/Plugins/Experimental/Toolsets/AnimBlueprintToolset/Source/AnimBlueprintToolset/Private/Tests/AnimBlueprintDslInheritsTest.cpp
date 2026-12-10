// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"

#include "Animation/AnimSequence.h"
#include "Misc/AutomationTest.h"

namespace AnimBlueprintDslInheritsTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// A child of the Animation Blueprint, made the way the editor makes a child.
	UAnimBlueprint* CreateChild(UAnimBlueprint& Parent, UPackage* Package, const TCHAR* Name)
	{
		UAnimBlueprint* Child = CastChecked<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(
			Parent.GeneratedClass, Package, FName(Name), BPTYPE_Normal,
			UAnimBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()));
		Child->bIsTemplate = true;
		Child->TargetSkeleton = nullptr;
		return Child;
	}

	// How an override names the sequence player in the Idle state of the parent's machine.
	FString IdlePlayerPath(const FMachineFixture& Parent)
	{
		return FString::Printf(TEXT("AnimGraph/%s/Idle/%s"), *Parent.Machine()->GetName(), *BindNameFor(Parent.Player()));
	}
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslInheritsSpec, "GraphDsl.AnimBlueprint.Inherits", AnimBlueprintDslInheritsTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslTestKit::FMachineFixture> Parent;
	TUniquePtr<UE::GraphDsl::TestKit::TGraphDslAssetFixture<UAnimBlueprint>> Child;
END_DEFINE_SPEC(FAnimBlueprintDslInheritsSpec)

void FAnimBlueprintDslInheritsSpec::Define()
{
	using namespace AnimBlueprintDslInheritsTestScope;

	BeforeEach([this]()
	{
		Parent = MakeUnique<FMachineFixture>(UniquePackageName(TEXT("AnimBlueprintDslInheritsParent")));
		Child = MakeUnique<TestKit::TGraphDslAssetFixture<UAnimBlueprint>>(*UniquePackageName(TEXT("AnimBlueprintDslInheritsChild")), TEXT("ABP_DslChild"),
			[this](UPackage* Package, const TCHAR* Name) { return CreateChild(*Parent->Asset, Package, Name); });
		Child->Package->ClearFlags(RF_Transient);
	});
	AfterEach([this]()
	{
		Child.Reset();
		Parent.Reset();
	});

	It("reads a child with no overrides as an inherits form that names the parent", [this]()
	{
		const FString Text = RaisedText(*this, Child->Path);
		TestTrue(TEXT("the text opens an inherits form"), Text.StartsWith(TEXT("(inherits ")));
		TestTrue(TEXT("the form names the parent"), Text.Contains(Parent->Asset->GetPathName()));
		TestFalse(TEXT("the form holds no override"), Text.Contains(TEXT("(override ")));
	});

	It("reads an override with the parent node and the replacement asset", [this]()
	{
		UAnimSequence* Replacement = NewObject<UAnimSequence>(Child->Package);
		Child->Asset->ParentAssetOverrides.Add(FAnimParentNodeAssetOverride(Parent->Player()->NodeGuid, Replacement));
		TestTrue(TEXT("the override names the node by its graphs and bind, and the asset"),
			RaisedText(*this, Child->Path).Contains(FString::Printf(TEXT("(override \"%s\" \"%s\")"), *IdlePlayerPath(*Parent), *Replacement->GetPathName())));
	});

	It("reads an override of a node in a grandparent", [this]()
	{
		TestKit::TGraphDslAssetFixture<UAnimBlueprint> Grandchild(*UniquePackageName(TEXT("AnimBlueprintDslInheritsGrandchild")), TEXT("ABP_DslGrandchild"),
			[this](UPackage* Package, const TCHAR* Name) { return CreateChild(*Child->Asset, Package, Name); });
		Grandchild.Package->ClearFlags(RF_Transient);
		UAnimSequence* Replacement = NewObject<UAnimSequence>(Grandchild.Package);
		Grandchild.Asset->ParentAssetOverrides.Add(FAnimParentNodeAssetOverride(Parent->Player()->NodeGuid, Replacement));
		TestTrue(TEXT("the override names the grandparent node"), RaisedText(*this, Grandchild.Path).Contains(FString::Printf(TEXT("(override \"%s\""), *IdlePlayerPath(*Parent))));
	});

	It("reads an override of a node no parent holds by its guid, and accepts it back", [this]()
	{
		const FGuid Missing = FGuid::NewGuid();
		Child->Asset->ParentAssetOverrides.Add(FAnimParentNodeAssetOverride(Missing, NewObject<UAnimSequence>(Child->Package)));
		const FString Text = RaisedText(*this, Child->Path);
		TestTrue(TEXT("the override names the node by its guid"), Text.Contains(FString::Printf(TEXT("(override \"%s\""), *Missing.ToString())));
		WriteOk(*this, Child->Path, Text);
	});

	It("reads an override with no replacement asset as an empty string", [this]()
	{
		Child->Asset->ParentAssetOverrides.Add(FAnimParentNodeAssetOverride(Parent->Player()->NodeGuid, nullptr));
		TestTrue(TEXT("the asset is an empty string"), RaisedText(*this, Child->Path).Contains(FString::Printf(TEXT("(override \"%s\" \"\")"), *IdlePlayerPath(*Parent))));
	});

	It("accepts the text it read, and keeps the override", [this]()
	{
		UAnimSequence* Replacement = NewObject<UAnimSequence>(Child->Package);
		Child->Asset->ParentAssetOverrides.Add(FAnimParentNodeAssetOverride(Parent->Player()->NodeGuid, Replacement));
		const FString Before = RaisedText(*this, Child->Path);
		if (WriteOk(*this, Child->Path, Before))
		{
			TestEqual(TEXT("the text reads the same after the write"), RaisedText(*this, Child->Path), Before);
			if (TestEqual(TEXT("the override is kept"), Child->Asset->ParentAssetOverrides.Num(), 1))
			{
				TestTrue(TEXT("the override keeps its asset"), Child->Asset->ParentAssetOverrides[0].NewAsset == Replacement);
				TestTrue(TEXT("the override keeps its node"), Child->Asset->ParentAssetOverrides[0].ParentNodeGuid == Parent->Player()->NodeGuid);
			}
		}
	});

	It("refuses text that changes the replacement asset", [this]()
	{
		UAnimSequence* Replacement = NewObject<UAnimSequence>(Child->Package);
		Child->Asset->ParentAssetOverrides.Add(FAnimParentNodeAssetOverride(Parent->Player()->NodeGuid, Replacement));
		const FString Edited = RaisedText(*this, Child->Path).Replace(*Replacement->GetPathName(), TEXT("/Engine/Transient.Other"));
		ExpectRefusedUnchanged(*this, Child->Path, Edited, Codes::InheritsReadOnly, "an edited override");
	});

	It("refuses text that changes the parent", [this]()
	{
		const FString Edited = RaisedText(*this, Child->Path).Replace(*Parent->Asset->GetPathName(), TEXT("/Engine/Transient.Other"));
		ExpectRefusedUnchanged(*this, Child->Path, Edited, Codes::InheritsReadOnly, "an edited parent");
	});

	It("refuses text that drops an override", [this]()
	{
		Child->Asset->ParentAssetOverrides.Add(FAnimParentNodeAssetOverride(Parent->Player()->NodeGuid, NewObject<UAnimSequence>(Child->Package)));
		const FString Dropped = FString::Printf(TEXT("(inherits \"%s\")\n"), *Parent->Asset->GetPathName());
		ExpectRefusedUnchanged(*this, Child->Path, Dropped, Codes::InheritsReadOnly, "a dropped override");
	});

	It("refuses an inherits form for an Animation Blueprint that is not a child", [this]()
	{
		ExpectRefusedUnchanged(*this, Parent->Path, TEXT("(inherits \"/Engine/Transient.Other\")\n"), Codes::InheritsReadOnly, "an inherits form on a parent");
	});

	It("reads no inherits form for an Animation Blueprint that has no parent Animation Blueprint", [this]()
	{
		const FString Text = RaisedText(*this, Parent->Path);
		TestFalse(TEXT("the text holds no inherits form"), Text.Contains(TEXT("(inherits")));
		TestTrue(TEXT("the text still holds the AnimGraph"), Text.Contains(TEXT("(animgraph ")));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
