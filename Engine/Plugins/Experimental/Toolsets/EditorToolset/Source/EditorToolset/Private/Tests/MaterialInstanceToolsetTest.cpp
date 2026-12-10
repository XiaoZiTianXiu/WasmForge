// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialInstanceToolset.h"

#include "AssetCompilingManager.h"
#include "DiffTestHelpers.h"
#include "Editor.h"
#include "Engine/Texture.h"
#include "MaterialAssetSandbox.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MaterialInstanceToolsetTest
{
	class FMaterialInstanceAssetSandbox : public MaterialToolsetTest::FMaterialAssetSandbox
	{
	public:
		FMaterialInstanceAssetSandbox() : FMaterialAssetSandbox(TEXT("MaterialInstanceToolsetSpecTemp")) {}

		UMaterialInstanceConstant* CreateInstance(UMaterialInterface* Parent, const TCHAR* Prefix = TEXT("Inst"))
		{
			UMaterialInstanceConstant* Instance = UMaterialInstanceToolset::Create(Folder(), UniqueName(Prefix), Parent);
			return Instance;
		}

		/* As CreateMaterial, plus a Texture parameter whose own default is explicitly null (unlike
		 * CreateMaterialWithAllParams's TestTexture, whose node constructor always assigns a
		 * non-null engine default) - needed to exercise Diff/Canonicalize's null-texture path. */
		UMaterial* CreateMaterialWithNullTextureDefault(const TCHAR* Prefix = TEXT("Mat"))
		{
			UMaterial* Material = CreateMaterial(Prefix);
			UMaterialExpressionTextureObjectParameter* TextureParam = Cast<UMaterialExpressionTextureObjectParameter>(
				UMaterialToolset::AddExpression(Material, UMaterialExpressionTextureObjectParameter::StaticClass(), -400, 200));
			TextureParam->ParameterName = TEXT("TestTexture");
			TextureParam->Texture = nullptr;
			UMaterialToolset::Recompile(Material);
			return Material;
		}
	};
}

BEGIN_DEFINE_SPEC(FMaterialInstanceToolsetSpec, "AIAssistant.Toolsets.EditorToolset.MaterialInstanceToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	TUniquePtr<MaterialInstanceToolsetTest::FMaterialInstanceAssetSandbox> Sandbox;

END_DEFINE_SPEC(FMaterialInstanceToolsetSpec)

void FMaterialInstanceToolsetSpec::Define()
{
	using namespace MaterialInstanceToolsetTest;
	using namespace UE::EditorToolset::Testing;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FMaterialInstanceAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("Create"), [this]()
	{
		It(TEXT("creates a MaterialInstanceConstant with the correct parent"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			if (TestNotNull(TEXT("Created"), Instance))
			{
				TestEqual(TEXT("Correct parent"), Instance->GetBaseMaterial(), Parent);
			}
		});
	});

	Describe(TEXT("ListParameters"), [this]()
	{
		It(TEXT("returns all parameters with correct names and types"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			const TArray<FMaterialParameter> Params = UMaterialInstanceToolset::ListParameters(Parent);
			TMap<FString, EMaterialInstanceParameterType> ByName;
			for (const FMaterialParameter& Param : Params)
			{
				ByName.Add(Param.Name, Param.Type);
			}
			const EMaterialInstanceParameterType* ScalarType = ByName.Find(TEXT("TestScalar"));
			const EMaterialInstanceParameterType* VectorType = ByName.Find(TEXT("TestVector"));
			if (TestNotNull(TEXT("Has TestScalar"), ScalarType))
			{
				TestTrue(TEXT("Is Scalar"), *ScalarType == EMaterialInstanceParameterType::Scalar);
			}
			if (TestNotNull(TEXT("Has TestVector"), VectorType))
			{
				TestTrue(TEXT("Is Vector"), *VectorType == EMaterialInstanceParameterType::Vector);
			}
		});
	});

	Describe(TEXT("Parameter access"), [this]()
	{
		It(TEXT("raises when getting a parameter with the wrong type"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			const FString Error = CaptureError([&]()
			{
				UMaterialInstanceToolset::GetVectorParameter(Instance, TEXT("TestScalar"));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a Vector parameter")));
		});

		It(TEXT("raises when getting a nonexistent parameter"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			const FString Error = CaptureError([&]()
			{
				UMaterialInstanceToolset::GetScalarParameter(Instance, TEXT("DoesNotExist"));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a Scalar parameter")));
		});

		It(TEXT("raises when setting a parameter with the wrong type"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			const FString Error = CaptureError([&]()
			{
				UMaterialInstanceToolset::SetVectorParameter(Instance, TEXT("TestScalar"), FLinearColor(1, 0, 0, 1));
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a Vector parameter")));
		});

		It(TEXT("raises when setting a nonexistent parameter"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			const FString Error = CaptureError([&]()
			{
				UMaterialInstanceToolset::SetScalarParameter(Instance, TEXT("DoesNotExist"), 1.0f);
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not a Scalar parameter")));
		});

		It(TEXT("writes and reads back a scalar parameter"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			UMaterialInstanceToolset::SetScalarParameter(Instance, TEXT("TestScalar"), 0.75f);
			TestEqual(TEXT("Round-trips"), UMaterialInstanceToolset::GetScalarParameter(Instance, TEXT("TestScalar")), 0.75f);
		});

		It(TEXT("writes and reads back a vector parameter"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			const FLinearColor Color(0.1f, 0.2f, 0.3f, 1.0f);
			UMaterialInstanceToolset::SetVectorParameter(Instance, TEXT("TestVector"), Color);
			const FLinearColor Result = UMaterialInstanceToolset::GetVectorParameter(Instance, TEXT("TestVector"));
			TestEqual(TEXT("R"), Result.R, 0.1f, 0.00001f);
			TestEqual(TEXT("G"), Result.G, 0.2f, 0.00001f);
			TestEqual(TEXT("B"), Result.B, 0.3f, 0.00001f);
		});
	});

	Describe(TEXT("Instance management"), [this]()
	{
		It(TEXT("changes the parent and marks the package dirty"), [this]()
		{
			UMaterial* MatA = Sandbox->CreateMaterialWithParams(TEXT("MatA"));
			UMaterial* MatB = Sandbox->CreateMaterialWithParams(TEXT("MatB"));
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(MatA);
			Instance->GetOutermost()->SetDirtyFlag(false);
			UMaterialInstanceToolset::SetParent(Instance, MatB);
			TestTrue(TEXT("Marked dirty"), Instance->GetOutermost()->IsDirty());
			UMaterialInterface* ActualParent = Instance->Parent.Get();
			UMaterialInterface* ExpectedParent = MatB;
			TestEqual(TEXT("New parent"), ActualParent, ExpectedParent);
		});

		It(TEXT("clears all instance overrides and marks the package dirty"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			UMaterialInstanceToolset::SetScalarParameter(Instance, TEXT("TestScalar"), 0.99f);
			Instance->GetOutermost()->SetDirtyFlag(false);
			UMaterialInstanceToolset::ClearParameters(Instance);
			TestTrue(TEXT("Marked dirty"), Instance->GetOutermost()->IsDirty());
			TestEqual(TEXT("No scalar overrides"), Instance->ScalarParameterValues.Num(), 0);
		});

		It(TEXT("raises when overriding a parameter not in the hierarchy"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			const FString Error = CaptureError([&]()
			{
				UMaterialInstanceToolset::SetParameterOverride(Instance, TEXT("DoesNotExist"), true);
			});
			TestTrue(TEXT("Raises"), Error.Contains(TEXT("not found in this material instance's hierarchy")));
		});

		It(TEXT("enables an override for an existing parameter"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			const FString Error = CaptureError([&]()
			{
				UMaterialInstanceToolset::SetParameterOverride(Instance, TEXT("TestScalar"), true);
			});
			TestTrue(TEXT("No error"), Error.IsEmpty());
		});
	});

	Describe(TEXT("Diff"), [this]()
	{
		It(TEXT("returns an empty diff for identical instances"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* A = Sandbox->CreateInstance(Parent, TEXT("InstA"));
			UMaterialInstanceConstant* B = Sandbox->CreateInstance(Parent, TEXT("InstB"));
			TestEqual(TEXT("Empty diff"), UMaterialInstanceToolset::Diff(A->GetPathName(), B->GetPathName()), FString());
		});

		It(TEXT("diffs a changed scalar parameter with the exact expected text"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Old = Sandbox->CreateInstance(Parent, TEXT("OldExact"));
			UMaterialInstanceConstant* New = Sandbox->CreateInstance(Parent, TEXT("NewExact"));
			UMaterialInstanceToolset::SetScalarParameter(New, TEXT("TestScalar"), 0.99f);

			const FString Diff = UMaterialInstanceToolset::Diff(Old->GetPathName(), New->GetPathName());

			// As with the equivalent DiffMaterial/DiffFunction exact-text tests in
			// MaterialToolsetTest.cpp, assert the diff engine's exact current output (not just a
			// Contains() substring) - this is the C++ equivalent of the deleted Python
			// test_diff_changed_scalar_override, which did a full assertEqual against the whole
			// diff string.
			const FString Expected =
				TEXT("~ [ LINE | LINE ]\n")
				+ FString::Printf(TEXT("%*s"), 22, TEXT("")) + TEXT("\"Scalar.TestScalar\": 0.5")
				+ FString::Printf(TEXT("%*s"), 16, TEXT("")) + TEXT(",\n")
				+ FString::Printf(TEXT("%*s"), 45, TEXT("")) + TEXT("~~~~~~~~~~~~~~~~~")
				+ FString::Printf(TEXT("%*s"), 1, TEXT("")) + TEXT("\n")
				+ FString::Printf(TEXT("%*s"), 22, TEXT("")) + TEXT("\"Scalar.TestScalar\": 0.99000000953674316,\n");
			TestEqual(TEXT("Exact diff text"), NormalizeDiffForComparison(Diff), Expected);
		});

		It(TEXT("mentions both parent paths when parents differ"), [this]()
		{
			UMaterial* MatA = Sandbox->CreateMaterialWithParams(TEXT("MatA"));
			UMaterial* MatB = Sandbox->CreateMaterialWithParams(TEXT("MatB"));
			UMaterialInstanceConstant* Old = Sandbox->CreateInstance(MatA, TEXT("Old"));
			UMaterialInstanceConstant* New = Sandbox->CreateInstance(MatB, TEXT("New"));

			const FString Diff = UMaterialInstanceToolset::Diff(Old->GetPathName(), New->GetPathName());
			TestTrue(TEXT("Mentions old parent"), Diff.Contains(MatA->GetPathName()));
			TestTrue(TEXT("Mentions new parent"), Diff.Contains(MatB->GetPathName()));
		});
	});

	Describe(TEXT("Texture and StaticSwitch parameters"), [this]()
	{
		AfterEach([this]()
		{
			// A static permutation still compiling on a worker thread when the sandbox's final
			// delete_directory (in its destructor) triggers GC would assert in
			// FMaterial::~FMaterial. Block until every compile job and its render-thread
			// followup has drained before the next test creates another instance.
			FAssetCompilingManager::Get().FinishAllCompilation();
		});

		It(TEXT("writes and reads back a texture parameter"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithAllParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			UTexture* Texture = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineMaterials/DefaultDiffuse"));
			UMaterialInstanceToolset::SetTextureParameter(Instance, TEXT("TestTexture"), Texture);
			TestEqual(TEXT("Round-trips"),
				UMaterialInstanceToolset::GetTextureParameter(Instance, TEXT("TestTexture")), Texture);
		});

		It(TEXT("writes and reads back a static switch parameter"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithAllParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			UMaterialInstanceToolset::SetStaticSwitchParameter(Instance, TEXT("TestSwitch"), true);
			TestTrue(TEXT("Round-trips"),
				UMaterialInstanceToolset::GetStaticSwitchParameter(Instance, TEXT("TestSwitch")));
		});

		It(TEXT("diffs an unset texture parameter as JSON null, not an empty string"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithNullTextureDefault();
			UMaterialInstanceConstant* Old = Sandbox->CreateInstance(Parent, TEXT("Old"));
			UMaterialInstanceConstant* New = Sandbox->CreateInstance(Parent, TEXT("New"));
			UTexture* Texture = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineMaterials/DefaultDiffuse"));
			UMaterialInstanceToolset::SetTextureParameter(New, TEXT("TestTexture"), Texture);

			const FString Diff = UMaterialInstanceToolset::Diff(Old->GetPathName(), New->GetPathName());
			TestTrue(TEXT("Mentions parameter key"), Diff.Contains(TEXT("Texture.TestTexture")));
			TestTrue(TEXT("Unset old value serializes as JSON null"),
				Diff.Contains(TEXT("\"Texture.TestTexture\": null")));
			TestFalse(TEXT("Unset old value does not serialize as an empty string"),
				Diff.Contains(TEXT("\"Texture.TestTexture\": \"\"")));
			TestTrue(TEXT("Mentions new texture name"), Diff.Contains(Texture->GetName()));
		});
	});

	// Undo rolls back exactly what a transaction recorded, so each edit made inside one must
	// come back out when it is undone.
	Describe(TEXT("transaction recording"), [this]()
	{
		It(TEXT("records setting a scalar parameter"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			UMaterialInstanceToolset::SetScalarParameter(Instance, TEXT("TestScalar"), 0.25f);
			{
				FScopedTransaction Transaction(
					FText::FromString(TEXT("MaterialInstanceToolsetSpec")));
				UMaterialInstanceToolset::SetScalarParameter(Instance, TEXT("TestScalar"), 0.75f);
			}
			GEditor->UndoTransaction(/*bCanRedo=*/false);
			TestEqual(
				TEXT("Scalar value"),
				UMaterialInstanceToolset::GetScalarParameter(Instance, TEXT("TestScalar")), 0.25f);
		});

		It(TEXT("records clearing the parameters"), [this]()
		{
			UMaterial* Parent = Sandbox->CreateMaterialWithParams();
			UMaterialInstanceConstant* Instance = Sandbox->CreateInstance(Parent);
			UMaterialInstanceToolset::SetScalarParameter(Instance, TEXT("TestScalar"), 0.25f);
			{
				FScopedTransaction Transaction(
					FText::FromString(TEXT("MaterialInstanceToolsetSpec")));
				UMaterialInstanceToolset::ClearParameters(Instance);
			}
			GEditor->UndoTransaction(/*bCanRedo=*/false);
			TestEqual(
				TEXT("Scalar value"),
				UMaterialInstanceToolset::GetScalarParameter(Instance, TEXT("TestScalar")), 0.25f);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
