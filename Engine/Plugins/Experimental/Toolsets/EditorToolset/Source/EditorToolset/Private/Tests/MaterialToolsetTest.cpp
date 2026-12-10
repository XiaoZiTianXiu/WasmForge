// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialToolset.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "DiffTestHelpers.h"
#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "GameFramework/Actor.h"
#include "MaterialAssetSandbox.h"
#include "MaterialEditingLibrary.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant4Vector.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionParameter.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FMaterialToolsetSpec, "AIAssistant.Toolsets.EditorToolset.MaterialToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	TUniquePtr<MaterialToolsetTest::FMaterialAssetSandbox> Sandbox;

END_DEFINE_SPEC(FMaterialToolsetSpec)

void FMaterialToolsetSpec::Define()
{
	using namespace MaterialToolsetTest;
	using namespace UE::EditorToolset::Testing;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FMaterialAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("CreateMaterial / CreateFunction / CreateParameterCollection"), [this]()
	{
		It(TEXT("creates a Material"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			TestNotNull(TEXT("Material created"), Material);
		});

		It(TEXT("creates a MaterialFunction"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			TestNotNull(TEXT("Function created"), Function);
		});

		It(TEXT("creates an empty MaterialParameterCollection"), [this]()
		{
			UMaterialParameterCollection* Mpc = UMaterialToolset::CreateParameterCollection(
				Sandbox->Folder(), Sandbox->UniqueName(TEXT("Mpc")));
			if (TestNotNull(TEXT("Mpc created"), Mpc))
			{
				TestEqual(TEXT("No scalar parameters"), Mpc->ScalarParameters.Num(), 0);
				TestEqual(TEXT("No vector parameters"), Mpc->VectorParameters.Num(), 0);
			}
		});
	});

	Describe(TEXT("ListExpressionClasses"), [this]()
	{
		It(TEXT("returns a non-empty list for a Material"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			TestTrue(TEXT("Non-empty"), UMaterialToolset::ListExpressionClasses(Material).Num() > 0);
		});

		It(TEXT("narrows results with a search filter"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			const TArray<FSoftClassPath> All = UMaterialToolset::ListExpressionClasses(Material);
			const TArray<FSoftClassPath> Filtered = UMaterialToolset::ListExpressionClasses(Material, TEXT("Multiply"));
			TestTrue(TEXT("Filtered is smaller"), Filtered.Num() > 0 && Filtered.Num() < All.Num());
			for (const FSoftClassPath& ClassPath : Filtered)
			{
				TestTrue(TEXT("Matches filter"), ClassPath.ToString().Contains(TEXT("Multiply")));
			}
		});

		It(TEXT("excludes FunctionInput/Output for a Material"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			const TArray<FSoftClassPath> Classes = UMaterialToolset::ListExpressionClasses(Material);
			for (const FSoftClassPath& ClassPath : Classes)
			{
				TestFalse(TEXT("No FunctionInput"), ClassPath.ToString().Contains(TEXT("FunctionInput")));
				TestFalse(TEXT("No FunctionOutput"), ClassPath.ToString().Contains(TEXT("FunctionOutput")));
			}
		});

		It(TEXT("includes FunctionInput/Output for a MaterialFunction"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			const TArray<FSoftClassPath> Classes = UMaterialToolset::ListExpressionClasses(Function);
			TestTrue(TEXT("Includes FunctionInput"), Classes.ContainsByPredicate(
				[](const FSoftClassPath& C) { return C.ToString().Contains(TEXT("FunctionInput")); }));
			TestTrue(TEXT("Includes FunctionOutput"), Classes.ContainsByPredicate(
				[](const FSoftClassPath& C) { return C.ToString().Contains(TEXT("FunctionOutput")); }));
		});

		It(TEXT("raises for a non-Material/MaterialFunction"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::ListExpressionClasses(Sandbox->CreateFunction()->GetOuter());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Expected a Material or MaterialFunction")));
		});
	});

	Describe(TEXT("AddExpression / DeleteExpression / GetExpressions"), [this]()
	{
		It(TEXT("adds an expression node to a Material"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Expr = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionConstant::StaticClass());
			TestTrue(TEXT("Correct type"), Expr && Expr->IsA(UMaterialExpressionConstant::StaticClass()));
		});

		It(TEXT("adds an expression node to a MaterialFunction"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialExpression* Expr = UMaterialToolset::AddExpression(
				Function, UMaterialExpressionConstant::StaticClass());
			TestTrue(TEXT("Correct type"), Expr && Expr->IsA(UMaterialExpressionConstant::StaticClass()));
		});

		It(TEXT("applies the X/Y position to the created node"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Expr = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionConstant::StaticClass(), -300, 150);
			if (TestNotNull(TEXT("Created"), Expr))
			{
				TestEqual(TEXT("X"), Expr->MaterialExpressionEditorX, -300);
				TestEqual(TEXT("Y"), Expr->MaterialExpressionEditorY, 150);
			}
		});

		It(TEXT("raises for a non-MaterialExpression class"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::AddExpression(Material, AActor::StaticClass());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a MaterialExpression subclass")));
		});

		It(TEXT("applies the X/Y position to the created node (MaterialFunction)"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialExpression* Expr = UMaterialToolset::AddExpression(
				Function, UMaterialExpressionConstant::StaticClass(), -300, 150);
			if (TestNotNull(TEXT("Created"), Expr))
			{
				TestEqual(TEXT("X"), Expr->MaterialExpressionEditorX, -300);
				TestEqual(TEXT("Y"), Expr->MaterialExpressionEditorY, 150);
			}
		});

		It(TEXT("raises for a non-MaterialExpression class (MaterialFunction)"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::AddExpression(Function, AActor::StaticClass());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a MaterialExpression subclass")));
		});

		It(TEXT("raises when a function-only expression is added to a Material"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			for (UClass* Cls : {(UClass*)UMaterialExpressionFunctionInput::StaticClass(), (UClass*)UMaterialExpressionFunctionOutput::StaticClass()})
			{
				const FString Error = CaptureError([&]()
				{
					UMaterialToolset::AddExpression(Material, Cls);
				});
				TestTrue(TEXT("Raises"), Error.Contains(TEXT("can only be added to a MaterialFunction")));
			}
		});

		It(TEXT("GetExpressions returns all added nodes"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			TestTrue(TEXT("At least 2"), UMaterialToolset::GetExpressions(Material).Num() >= 2);
		});

		It(TEXT("GetExpressions raises for a non-Material/MaterialFunction"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::GetExpressions(Sandbox->CreateMaterial()->GetOuter());
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("Expected a Material or MaterialFunction")));
		});

		It(TEXT("DeleteExpression removes the node from the graph"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Expr = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionConstant::StaticClass());
			const int32 CountBefore = UMaterialToolset::GetExpressions(Material).Num();
			UMaterialToolset::DeleteExpression(Material, Expr);
			TestEqual(TEXT("One fewer"), UMaterialToolset::GetExpressions(Material).Num(), CountBefore - 1);
		});

		It(TEXT("GetExpressions returns all added nodes (MaterialFunction)"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialToolset::AddExpression(Function, UMaterialExpressionConstant::StaticClass());
			UMaterialToolset::AddExpression(Function, UMaterialExpressionConstant::StaticClass());
			TestTrue(TEXT("At least 2"), UMaterialToolset::GetExpressions(Function).Num() >= 2);
		});

		It(TEXT("DeleteExpression removes the node from the graph (MaterialFunction)"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialExpression* Expr = UMaterialToolset::AddExpression(
				Function, UMaterialExpressionConstant::StaticClass());
			const int32 CountBefore = UMaterialToolset::GetExpressions(Function).Num();
			UMaterialToolset::DeleteExpression(Function, Expr);
			TestEqual(TEXT("One fewer"), UMaterialToolset::GetExpressions(Function).Num(), CountBefore - 1);
		});
	});

	Describe(TEXT("AddExpression FunctionInput / FunctionOutput"), [this]()
	{
		It(TEXT("creates a nameable FunctionInput node"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialExpression* Expr = UMaterialToolset::AddExpression(
				Function, UMaterialExpressionFunctionInput::StaticClass());
			if (UMaterialExpressionFunctionInput* Input = Cast<UMaterialExpressionFunctionInput>(Expr))
			{
				Input->InputName = TEXT("BaseColor");
				TestEqual(TEXT("Name round-trips"), Input->InputName.ToString(), FString(TEXT("BaseColor")));
			}
			else
			{
				AddError(TEXT("Expected a MaterialExpressionFunctionInput"));
			}
		});

		It(TEXT("creates a nameable FunctionOutput node"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialExpression* Expr = UMaterialToolset::AddExpression(
				Function, UMaterialExpressionFunctionOutput::StaticClass());
			if (UMaterialExpressionFunctionOutput* Output = Cast<UMaterialExpressionFunctionOutput>(Expr))
			{
				Output->OutputName = TEXT("Result");
				TestEqual(TEXT("Name round-trips"), Output->OutputName.ToString(), FString(TEXT("Result")));
			}
			else
			{
				AddError(TEXT("Expected a MaterialExpressionFunctionOutput"));
			}
		});
	});

	Describe(TEXT("ListParameterGroups / RenameParameterGroup / DeleteParameterGroup"), [this]()
	{
		It(TEXT("returns the unique sorted group names"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Material, UMaterialExpressionScalarParameter::StaticClass()))->Group = TEXT("Surface");
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Material, UMaterialExpressionVectorParameter::StaticClass()))->Group = TEXT("Details");
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Material, UMaterialExpressionScalarParameter::StaticClass()))->Group = TEXT("Surface");
			TestEqual(TEXT("Sorted unique groups"), UMaterialToolset::ListParameterGroups(Material),
				TArray<FString>({TEXT("Details"), TEXT("Surface")}));
		});

		It(TEXT("excludes ungrouped parameters"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialToolset::AddExpression(Material, UMaterialExpressionScalarParameter::StaticClass());
			TestFalse(TEXT("No None"), UMaterialToolset::ListParameterGroups(Material).Contains(TEXT("None")));
		});

		It(TEXT("excludes non-parameter expressions"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			TestEqual(TEXT("Empty"), UMaterialToolset::ListParameterGroups(Material).Num(), 0);
		});

		It(TEXT("reassigns all parameters in the renamed group"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Material, UMaterialExpressionScalarParameter::StaticClass()))->Group = TEXT("Surface");
			UMaterialToolset::RenameParameterGroup(Material, TEXT("Surface"), TEXT("Appearance"));
			const TArray<FString> Groups = UMaterialToolset::ListParameterGroups(Material);
			TestTrue(TEXT("Has Appearance"), Groups.Contains(TEXT("Appearance")));
			TestFalse(TEXT("No Surface"), Groups.Contains(TEXT("Surface")));
		});

		It(TEXT("raises when renaming a nonexistent group"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::RenameParameterGroup(Material, TEXT("DoesNotExist"), TEXT("NewName"));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not found")));
		});

		It(TEXT("raises when renaming a group to \"None\" or empty"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			for (const TCHAR* NewName : {TEXT("None"), TEXT("")})
			{
				const FString Error = CaptureError([&]()
				{
					UMaterialToolset::RenameParameterGroup(Material, TEXT("Surface"), NewName);
				});
				TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a valid parameter group name")));
			}
		});

		It(TEXT("removes the group from all parameters"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Material, UMaterialExpressionScalarParameter::StaticClass()))->Group = TEXT("Surface");
			UMaterialToolset::DeleteParameterGroup(Material, TEXT("Surface"));
			TestFalse(TEXT("No Surface"), UMaterialToolset::ListParameterGroups(Material).Contains(TEXT("Surface")));
		});

		It(TEXT("raises when deleting a nonexistent group"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::DeleteParameterGroup(Material, TEXT("DoesNotExist"));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not found")));
		});
	});

	// The MaterialFunction branch of RenameGroup calls RenameMaterialFunctionParameterGroup
	// instead of RenameMaterialParameterGroup - a genuinely different engine entry point from
	// the Material branch exercised above, so it needs its own dedicated coverage.
	Describe(TEXT("ListParameterGroups / RenameParameterGroup / DeleteParameterGroup (MaterialFunction)"), [this]()
	{
		It(TEXT("returns the unique sorted group names"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Function, UMaterialExpressionScalarParameter::StaticClass()))->Group = TEXT("Surface");
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Function, UMaterialExpressionVectorParameter::StaticClass()))->Group = TEXT("Details");
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Function, UMaterialExpressionScalarParameter::StaticClass()))->Group = TEXT("Surface");
			TestEqual(TEXT("Sorted unique groups"), UMaterialToolset::ListParameterGroups(Function),
				TArray<FString>({TEXT("Details"), TEXT("Surface")}));
		});

		It(TEXT("excludes ungrouped parameters"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialToolset::AddExpression(Function, UMaterialExpressionScalarParameter::StaticClass());
			TestFalse(TEXT("No None"), UMaterialToolset::ListParameterGroups(Function).Contains(TEXT("None")));
		});

		It(TEXT("excludes non-parameter expressions"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialToolset::AddExpression(Function, UMaterialExpressionAdd::StaticClass());
			TestEqual(TEXT("Empty"), UMaterialToolset::ListParameterGroups(Function).Num(), 0);
		});

		It(TEXT("reassigns all parameters in the renamed group"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Function, UMaterialExpressionScalarParameter::StaticClass()))->Group = TEXT("Surface");
			UMaterialToolset::RenameParameterGroup(Function, TEXT("Surface"), TEXT("Appearance"));
			const TArray<FString> Groups = UMaterialToolset::ListParameterGroups(Function);
			TestTrue(TEXT("Has Appearance"), Groups.Contains(TEXT("Appearance")));
			TestFalse(TEXT("No Surface"), Groups.Contains(TEXT("Surface")));
		});

		It(TEXT("raises when renaming a nonexistent group"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::RenameParameterGroup(Function, TEXT("DoesNotExist"), TEXT("NewName"));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not found")));
		});

		It(TEXT("raises when renaming a group to \"None\" or empty"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			for (const TCHAR* NewName : {TEXT("None"), TEXT("")})
			{
				const FString Error = CaptureError([&]()
				{
					UMaterialToolset::RenameParameterGroup(Function, TEXT("Surface"), NewName);
				});
				TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a valid parameter group name")));
			}
		});

		It(TEXT("removes the group from all parameters"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			Cast<UMaterialExpressionParameter>(UMaterialToolset::AddExpression(
				Function, UMaterialExpressionScalarParameter::StaticClass()))->Group = TEXT("Surface");
			UMaterialToolset::DeleteParameterGroup(Function, TEXT("Surface"));
			TestFalse(TEXT("No Surface"), UMaterialToolset::ListParameterGroups(Function).Contains(TEXT("Surface")));
		});

		It(TEXT("raises when deleting a nonexistent group"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::DeleteParameterGroup(Function, TEXT("DoesNotExist"));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not found")));
		});
	});

	Describe(TEXT("GetExpressionInputNames / GetExpressionOutputNames"), [this]()
	{
		It(TEXT("returns input pin names"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Add = UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			const TArray<FString> Names = UMaterialToolset::GetExpressionInputNames(Add);
			TestTrue(TEXT("Has A"), Names.Contains(TEXT("A")));
			TestTrue(TEXT("Has B"), Names.Contains(TEXT("B")));
		});

		It(TEXT("returns named outputs and per-channel masks"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Vector = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionVectorParameter::StaticClass());
			const TArray<FString> Names = UMaterialToolset::GetExpressionOutputNames(Vector);
			for (const TCHAR* Expected : {TEXT("RGB"), TEXT("R"), TEXT("G"), TEXT("B"), TEXT("A")})
			{
				TestTrue(FString::Printf(TEXT("Has %s"), Expected), Names.Contains(Expected));
			}
		});

		It(TEXT("returns the default unnamed output as an empty string"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionConstant::StaticClass());
			TestEqual(TEXT("Empty string output"), UMaterialToolset::GetExpressionOutputNames(Const), TArray<FString>({TEXT("")}));
		});
	});

	Describe(TEXT("ConnectExpressions / DisconnectExpressions / GetExpressionInputs"), [this]()
	{
		It(TEXT("wires two nodes and marks the package dirty"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Add = UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			Material->GetOutermost()->SetDirtyFlag(false);
			UMaterialToolset::ConnectExpressions(Const, TEXT(""), Add, TEXT("A"));
			TestTrue(TEXT("Marked dirty"), Material->GetOutermost()->IsDirty());
			TestTrue(TEXT("Wired"), UMaterialEditingLibrary::GetInputsForMaterialExpression(Material, Add).Contains(Const));
		});

		It(TEXT("raises for a nonexistent input pin"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Add = UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::ConnectExpressions(Const, TEXT(""), Add, TEXT("DoesNotExist"));
			});
			TestTrue(TEXT("Raises"), !Error.IsEmpty());
		});

		It(TEXT("breaks a connection and marks the package dirty"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Add = UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			UMaterialToolset::ConnectExpressions(Const, TEXT(""), Add, TEXT("A"));
			Material->GetOutermost()->SetDirtyFlag(false);
			UMaterialToolset::DisconnectExpressions(Add, TEXT("A"));
			TestTrue(TEXT("Marked dirty"), Material->GetOutermost()->IsDirty());
			TestFalse(TEXT("Unwired"), UMaterialEditingLibrary::GetInputsForMaterialExpression(Material, Add).Contains(Const));
		});

		It(TEXT("raises when disconnecting an already-disconnected pin"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Add = UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::DisconnectExpressions(Add, TEXT("A"));
			});
			TestTrue(TEXT("Raises"), !Error.IsEmpty());
		});

		It(TEXT("reports a wired input pin's source expression"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Add = UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			UMaterialToolset::ConnectExpressions(Const, TEXT(""), Add, TEXT("A"));
			const TArray<FMaterialInputSource> Wiring = UMaterialToolset::GetExpressionInputs(Material, Add);
			const FMaterialInputSource* EntryA = Wiring.FindByPredicate(
				[](const FMaterialInputSource& S) { return S.InputName == TEXT("A"); });
			if (TestNotNull(TEXT("Found A"), EntryA))
			{
				TestEqual(TEXT("Source"), EntryA->Expression.Get(), Const);
				TestEqual(TEXT("Output name"), EntryA->OutputName, FString());
			}
		});

		It(TEXT("reports an unwired input pin as null"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Add = UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			const TArray<FMaterialInputSource> Wiring = UMaterialToolset::GetExpressionInputs(Material, Add);
			for (const FMaterialInputSource& Entry : Wiring)
			{
				TestNull(TEXT("Unwired"), Entry.Expression.Get());
				TestEqual(TEXT("Empty output"), Entry.OutputName, FString());
			}
		});

		It(TEXT("reports the source's named output pin"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Vector = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionVectorParameter::StaticClass());
			UMaterialExpression* Mask = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionComponentMask::StaticClass());
			UMaterialToolset::ConnectExpressions(Vector, TEXT("RGB"), Mask, TEXT(""));
			const TArray<FMaterialInputSource> Wiring = UMaterialToolset::GetExpressionInputs(Material, Mask);
			if (TestEqual(TEXT("One entry"), Wiring.Num(), 1))
			{
				TestEqual(TEXT("Source"), Wiring[0].Expression.Get(), Vector);
				TestEqual(TEXT("Output"), Wiring[0].OutputName, FString(TEXT("RGB")));
			}
		});

		It(TEXT("reports wiring and marks dirty inside a MaterialFunction graph"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Function, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Output = UMaterialToolset::AddExpression(
				Function, UMaterialExpressionFunctionOutput::StaticClass());
			Function->GetOutermost()->SetDirtyFlag(false);
			UMaterialToolset::ConnectExpressions(Const, TEXT(""), Output, TEXT(""));
			TestTrue(TEXT("Marked dirty"), Function->GetOutermost()->IsDirty());
			const TArray<FMaterialInputSource> Wiring = UMaterialToolset::GetExpressionInputs(Function, Output);
			if (TestEqual(TEXT("One entry"), Wiring.Num(), 1))
			{
				TestEqual(TEXT("Source"), Wiring[0].Expression.Get(), Const);
			}
			Function->GetOutermost()->SetDirtyFlag(false);
			UMaterialToolset::DisconnectExpressions(Output, TEXT(""));
			TestTrue(TEXT("Marked dirty again"), Function->GetOutermost()->IsDirty());
		});
	});

	Describe(TEXT("ConnectToOutput / DisconnectFromOutput / GetPropertyInput"), [this]()
	{
		It(TEXT("connects an expression to a material output property and marks dirty"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			Material->GetOutermost()->SetDirtyFlag(false);
			UMaterialToolset::ConnectToOutput(Const, TEXT(""), MP_Roughness);
			TestTrue(TEXT("Marked dirty"), Material->GetOutermost()->IsDirty());
			TestEqual(TEXT("Connected"), UMaterialEditingLibrary::GetMaterialPropertyInputNode(Material, MP_Roughness), Const);
		});

		It(TEXT("raises for a nonexistent output pin"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::ConnectToOutput(Const, TEXT("DoesNotExist"), MP_Roughness);
			});
			TestTrue(TEXT("Raises"), !Error.IsEmpty());
		});

		It(TEXT("removes the connection to a material property and marks dirty"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialToolset::ConnectToOutput(Const, TEXT(""), MP_Roughness);
			Material->GetOutermost()->SetDirtyFlag(false);
			UMaterialToolset::DisconnectFromOutput(Material, MP_Roughness);
			TestTrue(TEXT("Marked dirty"), Material->GetOutermost()->IsDirty());
			TestNull(TEXT("Disconnected"), UMaterialEditingLibrary::GetMaterialPropertyInputNode(Material, MP_Roughness));
		});

		It(TEXT("raises when disconnecting an already-disconnected property"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::DisconnectFromOutput(Material, MP_Roughness);
			});
			TestTrue(TEXT("Raises"), !Error.IsEmpty());
		});

		It(TEXT("GetPropertyInput reports the connected node"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialToolset::ConnectToOutput(Const, TEXT(""), MP_Roughness);
			const FMaterialInputSource Source = UMaterialToolset::GetPropertyInput(Material, MP_Roughness);
			TestEqual(TEXT("Source"), Source.Expression.Get(), Const);
			TestEqual(TEXT("Empty output"), Source.OutputName, FString());
		});

		It(TEXT("GetPropertyInput reports disconnected as null"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			const FMaterialInputSource Source = UMaterialToolset::GetPropertyInput(Material, MP_Roughness);
			TestNull(TEXT("Disconnected"), Source.Expression.Get());
		});

		It(TEXT("GetPropertyInput reports the named output pin"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Vector = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionVectorParameter::StaticClass());
			UMaterialToolset::ConnectToOutput(Vector, TEXT("RGB"), MP_BaseColor);
			const FMaterialInputSource Source = UMaterialToolset::GetPropertyInput(Material, MP_BaseColor);
			TestEqual(TEXT("Source"), Source.Expression.Get(), Vector);
			TestEqual(TEXT("Output"), Source.OutputName, FString(TEXT("RGB")));
		});
	});

	Describe(TEXT("LayoutExpressions"), [this]()
	{
		It(TEXT("repositions nodes and marks the package dirty (Material)"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionConstant::StaticClass(), 0, 0);
			UMaterialToolset::ConnectToOutput(Const, TEXT(""), MP_Roughness);
			Material->GetOutermost()->SetDirtyFlag(false);
			UMaterialToolset::LayoutExpressions(Material);
			TestTrue(TEXT("Marked dirty"), Material->GetOutermost()->IsDirty());
			TestTrue(TEXT("Moved"), Const->MaterialExpressionEditorX != 0 || Const->MaterialExpressionEditorY != 0);
		});

		It(TEXT("does not raise on a MaterialFunction and marks dirty"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialToolset::AddExpression(Function, UMaterialExpressionConstant::StaticClass(), 0, 0);
			Function->GetOutermost()->SetDirtyFlag(false);
			UMaterialToolset::LayoutExpressions(Function);
			TestTrue(TEXT("Marked dirty"), Function->GetOutermost()->IsDirty());
		});
	});

	Describe(TEXT("DeleteUnusedExpressions"), [this]()
	{
		It(TEXT("removes expressions with no path to a material output"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Unused = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Connected = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialToolset::ConnectToOutput(Connected, TEXT(""), MP_Roughness);
			UMaterialToolset::DeleteUnusedExpressions(Material);
			const TArray<UMaterialExpression*> Exprs = UMaterialToolset::GetExpressions(Material);
			TestFalse(TEXT("Unused removed"), Exprs.Contains(Unused));
			TestTrue(TEXT("Connected kept"), Exprs.Contains(Connected));
		});

		It(TEXT("preserves expressions reachable only transitively"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Upstream = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Downstream = UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			UMaterialToolset::ConnectExpressions(Upstream, TEXT(""), Downstream, TEXT("A"));
			UMaterialToolset::ConnectToOutput(Downstream, TEXT(""), MP_Roughness);
			UMaterialToolset::DeleteUnusedExpressions(Material);
			const TArray<UMaterialExpression*> Exprs = UMaterialToolset::GetExpressions(Material);
			TestTrue(TEXT("Upstream kept"), Exprs.Contains(Upstream));
			TestTrue(TEXT("Downstream kept"), Exprs.Contains(Downstream));
		});

		It(TEXT("does not raise on an empty graph"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialToolset::DeleteUnusedExpressions(Material);
			TestEqual(TEXT("Still empty"), UMaterialToolset::GetExpressions(Material).Num(), 0);
		});
	});

	Describe(TEXT("Recompile"), [this]()
	{
		It(TEXT("flushes expression property changes into the material's cache"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpressionScalarParameter* Scalar = Cast<UMaterialExpressionScalarParameter>(
				UMaterialToolset::AddExpression(Material, UMaterialExpressionScalarParameter::StaticClass()));
			Scalar->ParameterName = TEXT("RecompileTest");
			Scalar->DefaultValue = 0.42f;
			UMaterialToolset::ConnectToOutput(Scalar, TEXT(""), MP_Roughness);
			Scalar->DefaultValue = 0.99f;
			UMaterialToolset::Recompile(Material);
			const float Value = UMaterialEditingLibrary::GetMaterialDefaultScalarParameterValue(Material, TEXT("RecompileTest"));
			TestTrue(TEXT("Value flushed"), FMath::IsNearlyEqual(Value, 0.99f, 0.001f));
		});

		It(TEXT("raises when a material fails to compile"), [this]()
		{
			// Under -nullrhi shader compilation is skipped entirely, so a bad-HLSL Custom node
			// never actually reaches the shader compiler and this test would silently pass
			// either way - skip it there rather than assert on a code path that never runs.
			if (!FApp::CanEverRender())
			{
				return;
			}
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpressionCustom* Custom = Cast<UMaterialExpressionCustom>(
				UMaterialToolset::AddExpression(Material, UMaterialExpressionCustom::StaticClass()));
			Custom->Code = TEXT("this is not valid hlsl");
			UMaterialToolset::ConnectToOutput(Custom, TEXT(""), MP_BaseColor);
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::Recompile(Material);
			});
			TestTrue(TEXT("Raises"), !Error.IsEmpty());
		});

		It(TEXT("names the specific failing node in a compile error"), [this]()
		{
			if (!FApp::CanEverRender())
			{
				return;
			}
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Scalar = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Vec4 = UMaterialToolset::AddExpression(Material, UMaterialExpressionConstant4Vector::StaticClass());
			UMaterialExpression* Append = UMaterialToolset::AddExpression(Material, UMaterialExpressionAppendVector::StaticClass());
			// float + float4 exceeds four components, so AppendVector fails to compile.
			UMaterialToolset::ConnectExpressions(Scalar, TEXT(""), Append, TEXT("A"));
			UMaterialToolset::ConnectExpressions(Vec4, TEXT(""), Append, TEXT("B"));
			UMaterialToolset::ConnectToOutput(Append, TEXT(""), MP_BaseColor);
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::Recompile(Material);
			});
			TestTrue(TEXT("Names the node"), Error.Contains(Append->GetPathName()));
		});

		It(TEXT("completes without error on a MaterialFunction"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			UMaterialToolset::AddExpression(Function, UMaterialExpressionFunctionInput::StaticClass());
			UMaterialToolset::AddExpression(Function, UMaterialExpressionFunctionOutput::StaticClass());
			const FString Error = CaptureError([&]()
			{
				UMaterialToolset::Recompile(Function);
			});
			TestTrue(TEXT("No error"), Error.IsEmpty());
		});
	});

	Describe(TEXT("GetStatistics"), [this]()
	{
		It(TEXT("returns statistics without raising"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterialWithParams();
			const FString Error = CaptureError([&]()
			{
				const TMap<FString, int32> Stats = UMaterialToolset::GetStatistics(Material);
				TestTrue(TEXT("Has expected key"), Stats.Contains(TEXT("num_samplers")));
			});
			if (FApp::CanEverRender())
			{
				TestTrue(TEXT("No error"), Error.IsEmpty());
			}
			else
			{
				// Without a renderer materials are never compiled, so the statistics would all be zero: the call says so.
				TestTrue(TEXT("Raises that the editor has no renderer"), Error.Contains(TEXT("no renderer")));
			}
		});
	});

	Describe(TEXT("GetReferencingMaterials"), [this]()
	{
		It(TEXT("returns materials that reference the function"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction(TEXT("RefFunc"));
			UMaterial* Material = Sandbox->CreateMaterial(TEXT("RefMat"));
			UMaterialExpressionMaterialFunctionCall* Call = Cast<UMaterialExpressionMaterialFunctionCall>(
				UMaterialToolset::AddExpression(Material, UMaterialExpressionMaterialFunctionCall::StaticClass()));
			Call->SetMaterialFunction(Function);
			UMaterialToolset::Recompile(Material);

			// On projects with AssetReferenceRestrictions enabled, save validation ensures
			// because the automation sandbox folder isn't a configured domain. The
			// cross-reference is structural to this test, so suppress the resulting errors.
			AddExpectedErrorPlain(TEXT("didn't match any domain"), EAutomationExpectedErrorFlags::Contains, -1);
			AddExpectedErrorPlain(TEXT("illegally references"), EAutomationExpectedErrorFlags::Contains, -1);
			AddExpectedErrorPlain(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, -1);

			UEditorAssetLibrary::SaveLoadedAsset(Function, false);
			UEditorAssetLibrary::SaveLoadedAsset(Material, false);
			IAssetRegistry::GetChecked().ScanPathsSynchronous({Sandbox->Folder()}, /*bForceRescan=*/true);

			const TArray<FAssetData> Result = UMaterialToolset::GetReferencingMaterials(Function);
			TestEqual(TEXT("One reference"), Result.Num(), 1);
			if (Result.Num() == 1)
			{
				TestEqual(TEXT("Correct asset"), Result[0].AssetName, Material->GetFName());
			}
		});
	});

	Describe(TEXT("DiffMaterial / DiffFunction"), [this]()
	{
		It(TEXT("returns an empty diff for identical materials"), [this]()
		{
			UMaterial* A = Sandbox->CreateMaterial();
			UMaterial* B = Sandbox->CreateMaterial();
			TestEqual(TEXT("Empty diff"), UMaterialToolset::DiffMaterial(A->GetPathName(), B->GetPathName()), FString());
		});

		It(TEXT("mentions a changed scalar parameter's old and new values"), [this]()
		{
			UMaterial* Old = Sandbox->CreateMaterial(TEXT("Old"));
			UMaterial* New = Sandbox->CreateMaterial(TEXT("New"));
			UMaterialExpressionScalarParameter* OldScalar = Cast<UMaterialExpressionScalarParameter>(
				UMaterialToolset::AddExpression(Old, UMaterialExpressionScalarParameter::StaticClass()));
			OldScalar->ParameterName = TEXT("Shared");
			OldScalar->DefaultValue = 0.5f;
			UMaterialExpressionScalarParameter* NewScalar = Cast<UMaterialExpressionScalarParameter>(
				UMaterialToolset::AddExpression(New, UMaterialExpressionScalarParameter::StaticClass()));
			NewScalar->ParameterName = TEXT("Shared");
			NewScalar->DefaultValue = 0.99f;

			const FString Diff = UMaterialToolset::DiffMaterial(Old->GetPathName(), New->GetPathName());

			// UKismetStringLibrary::DiffString (the engine's line/token diff underlying
			// DiffMaterial) emits one "~ [ line | line ]" block for the single property line
			// that changed, followed by the old text, a token-diff annotation line, and the
			// new text. Asserting the exact bytes here - not just Contains() substrings - keeps
			// this a real regression test on the diff engine's actual current output.
			const FString Expected =
				TEXT("~ [ LINE | LINE ]\n")
				+ FString::Printf(TEXT("%*s"), 26, TEXT("")) + TEXT("\"defaultValue\": \"{\\\"defaultValue\\\":0.5")
				+ FString::Printf(TEXT("%*s"), 16, TEXT("")) + TEXT("}\",\n")
				+ FString::Printf(TEXT("%*s"), 63, TEXT("")) + TEXT("~~~~~~~~~~~~~~~~~")
				+ FString::Printf(TEXT("%*s"), 3, TEXT("")) + TEXT("\n")
				+ FString::Printf(TEXT("%*s"), 26, TEXT("")) + TEXT("\"defaultValue\": \"{\\\"defaultValue\\\":0.99000000953674316}\",\n");
			TestEqual(TEXT("Exact diff text"), NormalizeDiffForComparison(Diff), Expected);
		});

		It(TEXT("returns an empty diff for identical functions"), [this]()
		{
			UMaterialFunction* A = Sandbox->CreateFunction();
			UMaterialFunction* B = Sandbox->CreateFunction();
			TestEqual(TEXT("Empty diff"), UMaterialToolset::DiffFunction(A->GetPathName(), B->GetPathName()), FString());
		});

		It(TEXT("mentions a changed FunctionOutput property"), [this]()
		{
			UMaterialFunction* Old = Sandbox->CreateFunction(TEXT("Old"));
			UMaterialFunction* New = Sandbox->CreateFunction(TEXT("New"));
			UMaterialExpressionFunctionOutput* OldOutput = Cast<UMaterialExpressionFunctionOutput>(
				UMaterialToolset::AddExpression(Old, UMaterialExpressionFunctionOutput::StaticClass()));
			UMaterialExpressionFunctionOutput* NewOutput = Cast<UMaterialExpressionFunctionOutput>(
				UMaterialToolset::AddExpression(New, UMaterialExpressionFunctionOutput::StaticClass()));
			OldOutput->Description = TEXT("");
			NewOutput->Description = TEXT("CustomDescription");

			const FString Diff = UMaterialToolset::DiffFunction(Old->GetPathName(), New->GetPathName());

			// See the equivalent DiffMaterial test above for why this asserts the diff engine's
			// exact current output rather than a Contains() substring.
			const FString Expected =
				TEXT("~ [ LINE | LINE ]\n")
				+ FString::Printf(TEXT("%*s"), 26, TEXT("")) + TEXT("\"description\": \"{\\\"description\\\":\\\"\\\"}\",")
				+ FString::Printf(TEXT("%*s"), 22, TEXT("")) + TEXT("\n")
				+ FString::Printf(TEXT("%*s"), 56, TEXT("")) + TEXT("~~~~~~~~~~vvvvvvvvvvvvvvvvvvvvvv")
				+ TEXT("\n")
				+ FString::Printf(TEXT("%*s"), 26, TEXT("")) + TEXT("\"description\": \"{\\\"description\\\":\\\"")
				+ FString::Printf(TEXT("%*s"), 5, TEXT("")) + TEXT("CustomDescription\\\"}\",\n");
			TestEqual(TEXT("Exact diff text"), NormalizeDiffForComparison(Diff), Expected);
		});
	});

	// Undo rolls back exactly what a transaction recorded, so each edit made inside one must
	// come back out when it is undone.
	Describe(TEXT("transaction recording"), [this]()
	{
		It(TEXT("records adding an expression to a Material"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			const int32 OriginalCount = Material->GetExpressions().Num();
			{
				FScopedTransaction Transaction(FText::FromString(TEXT("MaterialToolsetSpec")));
				UMaterialToolset::AddExpression(
					Material, UMaterialExpressionConstant::StaticClass());
			}
			GEditor->UndoTransaction(/*bCanRedo=*/false);
			TestEqual(TEXT("Expression count"), Material->GetExpressions().Num(), OriginalCount);
		});

		It(TEXT("records adding an expression to a MaterialFunction"), [this]()
		{
			UMaterialFunction* Function = Sandbox->CreateFunction();
			const int32 OriginalCount = Function->GetExpressions().Num();
			{
				FScopedTransaction Transaction(FText::FromString(TEXT("MaterialToolsetSpec")));
				UMaterialToolset::AddExpression(
					Function, UMaterialExpressionConstant::StaticClass());
			}
			GEditor->UndoTransaction(/*bCanRedo=*/false);
			TestEqual(TEXT("Expression count"), Function->GetExpressions().Num(), OriginalCount);
		});

		It(TEXT("records deleting an expression"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionConstant::StaticClass());
			{
				FScopedTransaction Transaction(FText::FromString(TEXT("MaterialToolsetSpec")));
				UMaterialToolset::DeleteExpression(Material, Const);
			}
			GEditor->UndoTransaction(/*bCanRedo=*/false);
			TestTrue(TEXT("Expression restored"), Material->GetExpressions().Contains(Const));
		});

		It(TEXT("records connecting two expressions"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionConstant::StaticClass());
			UMaterialExpression* Add =
				UMaterialToolset::AddExpression(Material, UMaterialExpressionAdd::StaticClass());
			{
				FScopedTransaction Transaction(FText::FromString(TEXT("MaterialToolsetSpec")));
				UMaterialToolset::ConnectExpressions(Const, TEXT(""), Add, TEXT("A"));
			}
			GEditor->UndoTransaction(/*bCanRedo=*/false);
			TestFalse(
				TEXT("Wired"),
				UMaterialEditingLibrary::GetInputsForMaterialExpression(Material, Add)
					.Contains(Const));
		});

		It(TEXT("records connecting an expression to a material output property"), [this]()
		{
			UMaterial* Material = Sandbox->CreateMaterial();
			UMaterialExpression* Const = UMaterialToolset::AddExpression(
				Material, UMaterialExpressionConstant::StaticClass());
			{
				FScopedTransaction Transaction(FText::FromString(TEXT("MaterialToolsetSpec")));
				UMaterialToolset::ConnectToOutput(Const, TEXT(""), MP_Roughness);
			}
			GEditor->UndoTransaction(/*bCanRedo=*/false);
			TestNull(
				TEXT("Connected"),
				UMaterialEditingLibrary::GetMaterialPropertyInputNode(Material, MP_Roughness));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
