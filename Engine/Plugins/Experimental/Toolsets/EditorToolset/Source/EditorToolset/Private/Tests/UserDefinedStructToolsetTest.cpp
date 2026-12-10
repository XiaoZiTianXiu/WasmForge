// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

#include "StructUtils/UserDefinedStruct.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UserDefinedStructToolset.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UserDefinedStructToolsetTest
{
	class FStructAssetSandbox : public FTestAssetSandbox
	{
	public:
		FStructAssetSandbox() : FTestAssetSandbox(TEXT("StructToolsetTest")) {}

		UUserDefinedStruct* CreateStruct()
		{
			UUserDefinedStruct* Struct = UUserDefinedStructToolset::Create(Folder(), UniqueName(TEXT("Struct")));
			return Struct;
		}
	};

	/* The engine's CreateUserDefinedStruct() seeds the new asset with one default bool variable,
	 * so this is the baseline variable count immediately after Create.
	 */
	constexpr int32 DefaultVariableCount = 1;
}

BEGIN_DEFINE_SPEC(FUserDefinedStructToolsetSpec, "AIAssistant.Toolsets.EditorToolset.UserDefinedStructToolset",
	EAutomationTestFlags::EditorContext
	| EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// One sandbox for the whole run, so struct deletion batches at AfterAll instead of costing
	// a UTransBuffer::Reset per test.
	TUniquePtr<UserDefinedStructToolsetTest::FStructAssetSandbox> Sandbox;

	// Returns the variable info for the named friendly name, or a default-constructed one if absent.
	FUserDefinedStructVariableInfo FindVariable(UUserDefinedStruct* Struct, const FString& Name)
	{
		for (const FUserDefinedStructVariableInfo& V : UUserDefinedStructToolset::ListVariables(Struct))
		{
			if (V.Name == Name)
			{
				return V;
			}
		}
		return {};
	}

	// Convenience builder for a minimal spec used by most tests.
	static FUserDefinedStructVariableInfo SpecNamed(const FString& Name)
	{
		FUserDefinedStructVariableInfo Spec;
		Spec.Name = Name;
		return Spec;
	}

END_DEFINE_SPEC(FUserDefinedStructToolsetSpec)

void FUserDefinedStructToolsetSpec::Define()
{
	using namespace UserDefinedStructToolsetTest;

	BeforeAll([this]()
	{
		// Creating/compiling a UserDefinedStruct walks every loaded UClass to force-create CDOs. Flush
		// async loading up front so nothing is still mid-registration by the time this spec's tests
		// start compiling structs, regardless of what ran before it.
		FlushAsyncLoading();

		Sandbox = MakeUnique<FStructAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("Create"), [this]()
	{
		It(TEXT("creates a struct with the engine's default bool variable"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			TestNotNull(TEXT("Struct is created"), Struct);
			if (Struct)
			{
				const auto Vars = UUserDefinedStructToolset::ListVariables(Struct);
				TestEqual(TEXT("New struct starts with one variable"), Vars.Num(), DefaultVariableCount);
			}
		});

		It(TEXT("raises when the asset name is empty"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::Create(Sandbox->Folder(), TEXT(""));
			});
			TestTrue(TEXT("Empty name raises"), Error.Contains(TEXT("must not be empty")));
		});

		It(TEXT("raises when an asset already exists at the path"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			if (TestNotNull(TEXT("First create succeeds"), Struct))
			{
				const FString Name = Struct->GetName();
				const FString Error = CaptureError([&]()
				{
					UUserDefinedStructToolset::Create(Sandbox->Folder(), Name);
				});
				TestTrue(TEXT("Duplicate path raises"), Error.Contains(TEXT("already exists")));
			}
		});
	});

	Describe(TEXT("Tooltip"), [this]()
	{
		It(TEXT("round-trips the struct-level tooltip"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::SetTooltip(Struct, TEXT("Position and rotation of a thing."));
			TestEqual(TEXT("Tooltip round-trips"),
				UUserDefinedStructToolset::GetTooltip(Struct),
				FString(TEXT("Position and rotation of a thing.")));
		});

		It(TEXT("re-setting the same struct tooltip is a silent no-op"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::SetTooltip(Struct, TEXT("doc"));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::SetTooltip(Struct, TEXT("doc"));
			});
			TestEqual(TEXT("Idempotent re-set raises no error"), Error, FString());
		});

		It(TEXT("raises when the struct is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::GetTooltip(nullptr);
			});
			TestTrue(TEXT("Null struct raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("AddVariable"), [this]()
	{
		It(TEXT("appends a primitive variable with the requested name and type"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Health")));

			const FUserDefinedStructVariableInfo Info = FindVariable(Struct, TEXT("Health"));
			TestEqual(TEXT("Name matches"), Info.Name, FString(TEXT("Health")));
			TestEqual(TEXT("Element type is Integer"), Info.ElementType, FString(TEXT("Integer")));
			TestTrue(TEXT("Container is None"),
				Info.ContainerType == EPinContainerType::None);
		});

		It(TEXT("distinguishes float and double precision in the element type"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("float"), SpecNamed(TEXT("Speed")));
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("double"), SpecNamed(TEXT("Mass")));
			TestTrue(TEXT("Speed reports single precision"),
				FindVariable(Struct, TEXT("Speed")).ElementType.Contains(TEXT("single")));
			TestTrue(TEXT("Mass reports double precision"),
				FindVariable(Struct, TEXT("Mass")).ElementType.Contains(TEXT("double")));
		});

		It(TEXT("supports the named struct shortcuts"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("Vector"), SpecNamed(TEXT("Position")));
			TestEqual(TEXT("Position element type is Vector"),
				FindVariable(Struct, TEXT("Position")).ElementType, FString(TEXT("Vector")));
		});

		It(TEXT("supports Array container"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			FUserDefinedStructVariableInfo Spec;
			Spec.Name = TEXT("Tags");
			Spec.ContainerType = EPinContainerType::Array;
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("name"), Spec);
			const FUserDefinedStructVariableInfo Info = FindVariable(Struct, TEXT("Tags"));
			TestEqual(TEXT("Tags element type is Name"), Info.ElementType, FString(TEXT("Name")));
			TestTrue(TEXT("Tags container is Array"),
				Info.ContainerType == EPinContainerType::Array);
		});

		It(TEXT("supports Set container"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			FUserDefinedStructVariableInfo Spec;
			Spec.Name = TEXT("Ids");
			Spec.ContainerType = EPinContainerType::Set;
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), Spec);
			TestTrue(TEXT("Ids container is Set"),
				FindVariable(Struct, TEXT("Ids")).ContainerType == EPinContainerType::Set);
		});

		It(TEXT("supports Map container keyed by string with reported value type"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			FUserDefinedStructVariableInfo Spec;
			Spec.Name = TEXT("Scores");
			Spec.ContainerType = EPinContainerType::Map;
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), Spec);
			const FUserDefinedStructVariableInfo Info = FindVariable(Struct, TEXT("Scores"));
			TestEqual(TEXT("Scores element type is the value type (Integer)"),
				Info.ElementType, FString(TEXT("Integer")));
			TestTrue(TEXT("Scores container is Map"),
				Info.ContainerType == EPinContainerType::Map);
		});

		It(TEXT("applies default value, tooltip, and flags in a single call"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			FUserDefinedStructVariableInfo Spec;
			Spec.Name = TEXT("Health");
			Spec.DefaultValue = TEXT("42");
			Spec.Tooltip = TEXT("How much health.");
			Spec.bEditableOnInstance = false;
			Spec.bSaveGame = true;
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), Spec);

			const FUserDefinedStructVariableInfo Info = FindVariable(Struct, TEXT("Health"));
			TestEqual(TEXT("Default value applied"), Info.DefaultValue, FString(TEXT("42")));
			TestEqual(TEXT("Tooltip applied"), Info.Tooltip, FString(TEXT("How much health.")));
			TestFalse(TEXT("Editable-on-instance applied"), Info.bEditableOnInstance);
			TestTrue(TEXT("Save-game applied"), Info.bSaveGame);
		});

		It(TEXT("rolls back the added variable when the default value is rejected"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const int32 PriorCount = UUserDefinedStructToolset::ListVariables(Struct).Num();
			FUserDefinedStructVariableInfo Spec;
			Spec.Name = TEXT("Health");
			Spec.DefaultValue = TEXT("not-a-number");
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), Spec);
			});
			TestTrue(TEXT("Invalid default value raises"),
				Error.Contains(TEXT("default value")));
			TestEqual(TEXT("Variable was rolled back"),
				UUserDefinedStructToolset::ListVariables(Struct).Num(), PriorCount);
		});

		It(TEXT("raises on an unknown type name"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::AddVariable(Struct, TEXT("widget"), SpecNamed(TEXT("Foo")));
			});
			TestTrue(TEXT("Unknown type raises"), Error.Contains(TEXT("Unknown type name")));
		});

		It(TEXT("raises on duplicate variable name"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Foo")));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::AddVariable(Struct, TEXT("bool"), SpecNamed(TEXT("Foo")));
			});
			TestTrue(TEXT("Duplicate name raises"), Error.Contains(TEXT("already exists")));
		});

		It(TEXT("raises on empty variable name"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("")));
			});
			TestTrue(TEXT("Empty name raises"), Error.Contains(TEXT("must not be empty")));
		});
	});

	Describe(TEXT("AddStructVariable"), [this]()
	{
		It(TEXT("appends a script-struct-typed variable"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddStructVariable(
				Struct, TBaseStructure<FTransform>::Get(), SpecNamed(TEXT("Xform")));
			TestEqual(TEXT("Xform element type is Transform"),
				FindVariable(Struct, TEXT("Xform")).ElementType, FString(TEXT("Transform")));
		});

		It(TEXT("raises when the struct type is null"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::AddStructVariable(Struct, nullptr, SpecNamed(TEXT("Foo")));
			});
			TestTrue(TEXT("Null struct type raises"), Error.Contains(TEXT("must not be null")));
		});

		It(TEXT("raises when the variable would be of the struct's own type"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::AddStructVariable(Struct, Struct, SpecNamed(TEXT("Self")));
			});
			TestTrue(TEXT("Recursive type raises"), Error.Contains(TEXT("own type")));
		});
	});

	Describe(TEXT("AddObjectVariable"), [this]()
	{
		It(TEXT("appends a UObject-reference variable"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddObjectVariable(
				Struct, UObject::StaticClass(), SpecNamed(TEXT("Owner")));
			TestTrue(TEXT("Owner element type mentions Object"),
				FindVariable(Struct, TEXT("Owner")).ElementType.Contains(TEXT("Object")));
		});

		It(TEXT("raises when the object class is null"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::AddObjectVariable(Struct, nullptr, SpecNamed(TEXT("Foo")));
			});
			TestTrue(TEXT("Null object class raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("RemoveVariable"), [this]()
	{
		It(TEXT("removes the named variable"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Foo")));
			UUserDefinedStructToolset::RemoveVariable(Struct, TEXT("Foo"));
			TestTrue(TEXT("Foo is gone"), FindVariable(Struct, TEXT("Foo")).Name.IsEmpty());
		});

		It(TEXT("raises when the variable does not exist"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::RemoveVariable(Struct, TEXT("Nope"));
			});
			TestTrue(TEXT("Missing variable raises"), Error.Contains(TEXT("No variable named")));
		});
	});

	Describe(TEXT("RenameVariable"), [this]()
	{
		It(TEXT("renames the variable"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Foo")));
			UUserDefinedStructToolset::RenameVariable(Struct, TEXT("Foo"), TEXT("Bar"));
			TestEqual(TEXT("Renamed variable is present"),
				FindVariable(Struct, TEXT("Bar")).Name, FString(TEXT("Bar")));
			TestTrue(TEXT("Old name is gone"), FindVariable(Struct, TEXT("Foo")).Name.IsEmpty());
		});

		It(TEXT("raises when the new name conflicts with an existing variable"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Foo")));
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Bar")));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::RenameVariable(Struct, TEXT("Foo"), TEXT("Bar"));
			});
			TestTrue(TEXT("Conflict raises"), Error.Contains(TEXT("already exists")));
		});

		It(TEXT("raises when the old name does not exist"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::RenameVariable(Struct, TEXT("Nope"), TEXT("New"));
			});
			TestTrue(TEXT("Missing variable raises"), Error.Contains(TEXT("No variable named")));
		});

		It(TEXT("raises when the new name is empty"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Foo")));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::RenameVariable(Struct, TEXT("Foo"), TEXT(""));
			});
			TestTrue(TEXT("Empty new name raises"), Error.Contains(TEXT("must not be empty")));
		});
	});

	Describe(TEXT("SetVariableDefaultValue"), [this]()
	{
		It(TEXT("round-trips an int default value"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Health")));
			UUserDefinedStructToolset::SetVariableDefaultValue(Struct, TEXT("Health"), TEXT("42"));
			TestEqual(TEXT("Default value round-trips"),
				FindVariable(Struct, TEXT("Health")).DefaultValue, FString(TEXT("42")));
		});

		It(TEXT("raises when the variable does not exist"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::SetVariableDefaultValue(Struct, TEXT("Nope"), TEXT("1"));
			});
			TestTrue(TEXT("Missing variable raises"), Error.Contains(TEXT("No variable named")));
		});

		It(TEXT("raises when the value cannot be parsed for the variable's type"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Health")));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::SetVariableDefaultValue(
					Struct, TEXT("Health"), TEXT("not-a-number"));
			});
			TestTrue(TEXT("Invalid default value raises"),
				Error.Contains(TEXT("default value")));
		});

		It(TEXT("re-setting the same default value is a silent no-op"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Health")));
			UUserDefinedStructToolset::SetVariableDefaultValue(Struct, TEXT("Health"), TEXT("42"));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::SetVariableDefaultValue(Struct, TEXT("Health"), TEXT("42"));
			});
			TestEqual(TEXT("Idempotent re-set raises no error"), Error, FString());
		});
	});

	Describe(TEXT("Variable metadata setters"), [this]()
	{
		It(TEXT("round-trips tooltip, editable-on-instance, and save-game via the per-field setters"),
			[this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Foo")));

			UUserDefinedStructToolset::SetVariableTooltip(Struct, TEXT("Foo"), TEXT("How foo-like"));
			UUserDefinedStructToolset::SetVariableEditableOnInstance(Struct, TEXT("Foo"), false);
			UUserDefinedStructToolset::SetVariableSaveGame(Struct, TEXT("Foo"), true);

			const FUserDefinedStructVariableInfo Info = FindVariable(Struct, TEXT("Foo"));
			TestEqual(TEXT("Tooltip round-trips"), Info.Tooltip, FString(TEXT("How foo-like")));
			TestFalse(TEXT("Editable-on-instance disabled"), Info.bEditableOnInstance);
			TestTrue(TEXT("Save-game enabled"), Info.bSaveGame);
		});

		It(TEXT("each per-field setter raises when the variable does not exist"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			const auto ExpectMissing = [this](TFunction<void()> Body)
			{
				UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
				Handler.CaptureErrorsIn(MoveTemp(Body));
				TestTrue(TEXT("Missing variable raises"),
					Handler.GetException().Contains(TEXT("No variable named")));
			};
			ExpectMissing([Struct]()
			{
				UUserDefinedStructToolset::SetVariableTooltip(Struct, TEXT("Nope"), TEXT("x"));
			});
			ExpectMissing([Struct]()
			{
				UUserDefinedStructToolset::SetVariableEditableOnInstance(Struct, TEXT("Nope"), false);
			});
			ExpectMissing([Struct]()
			{
				UUserDefinedStructToolset::SetVariableSaveGame(Struct, TEXT("Nope"), true);
			});
		});

		It(TEXT("each per-field setter is a silent no-op when re-set to the same value"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Foo")));
			UUserDefinedStructToolset::SetVariableTooltip(Struct, TEXT("Foo"), TEXT("note"));
			UUserDefinedStructToolset::SetVariableEditableOnInstance(Struct, TEXT("Foo"), false);
			UUserDefinedStructToolset::SetVariableSaveGame(Struct, TEXT("Foo"), true);

			const auto ExpectQuiet = [this](TFunction<void()> Body)
			{
				UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
				Handler.CaptureErrorsIn(MoveTemp(Body));
				TestEqual(TEXT("Idempotent re-set raises no error"),
					Handler.GetException(), FString());
			};
			ExpectQuiet([Struct]()
			{
				UUserDefinedStructToolset::SetVariableTooltip(Struct, TEXT("Foo"), TEXT("note"));
			});
			ExpectQuiet([Struct]()
			{
				UUserDefinedStructToolset::SetVariableEditableOnInstance(Struct, TEXT("Foo"), false);
			});
			ExpectQuiet([Struct]()
			{
				UUserDefinedStructToolset::SetVariableSaveGame(Struct, TEXT("Foo"), true);
			});
		});
	});

	Describe(TEXT("MoveVariable"), [this]()
	{
		It(TEXT("moves a variable above another"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("A")));
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("B")));
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("C")));

			UUserDefinedStructToolset::MoveVariable(Struct, TEXT("C"), TEXT("A"), /*bAbove=*/true);

			TArray<FString> OrderedNames;
			for (const auto& V : UUserDefinedStructToolset::ListVariables(Struct))
			{
				OrderedNames.Add(V.Name);
			}
			const int32 IndexA = OrderedNames.IndexOfByKey(FString(TEXT("A")));
			const int32 IndexC = OrderedNames.IndexOfByKey(FString(TEXT("C")));
			TestTrue(TEXT("C is above A"), IndexC >= 0 && IndexA >= 0 && IndexC < IndexA);
		});

		It(TEXT("moves a variable below another"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("A")));
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("B")));
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("C")));

			UUserDefinedStructToolset::MoveVariable(Struct, TEXT("A"), TEXT("C"), /*bAbove=*/false);

			TArray<FString> OrderedNames;
			for (const auto& V : UUserDefinedStructToolset::ListVariables(Struct))
			{
				OrderedNames.Add(V.Name);
			}
			const int32 IndexA = OrderedNames.IndexOfByKey(FString(TEXT("A")));
			const int32 IndexC = OrderedNames.IndexOfByKey(FString(TEXT("C")));
			TestTrue(TEXT("A is below C"), IndexA >= 0 && IndexC >= 0 && IndexA > IndexC);
		});

		It(TEXT("raises when the names are equal"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("Foo")));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::MoveVariable(Struct, TEXT("Foo"), TEXT("Foo"), true);
			});
			TestTrue(TEXT("Same-name move raises"), Error.Contains(TEXT("must differ")));
		});

		It(TEXT("raises when either variable name is missing"), [this]()
		{
			UUserDefinedStruct* Struct = Sandbox->CreateStruct();
			UUserDefinedStructToolset::AddVariable(Struct, TEXT("int"), SpecNamed(TEXT("A")));
			const FString MovedError = CaptureError([&]()
			{
				UUserDefinedStructToolset::MoveVariable(Struct, TEXT("Nope"), TEXT("A"), true);
			});
			TestTrue(TEXT("Missing moved variable raises"),
				MovedError.Contains(TEXT("No variable named")));
			const FString AnchorError = CaptureError([&]()
			{
				UUserDefinedStructToolset::MoveVariable(Struct, TEXT("A"), TEXT("Nope"), true);
			});
			TestTrue(TEXT("Missing anchor variable raises"),
				AnchorError.Contains(TEXT("No variable named")));
		});
	});

	Describe(TEXT("ListVariables"), [this]()
	{
		It(TEXT("raises when the struct is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedStructToolset::ListVariables(nullptr);
			});
			TestTrue(TEXT("Null struct raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("Null Struct guard"), [this]()
	{
		// Every method that accepts a Struct argument raises the same "Struct must not be null."
		// error when given nullptr. Cover all of them here to avoid 11 near-identical It blocks.
		const auto Expect = [this](const TCHAR* Label, TFunction<void()> Body)
		{
			const FString Error = CaptureError(MoveTemp(Body));
			TestTrue(FString::Printf(TEXT("%s raises on null struct"), Label),
				Error.Contains(TEXT("must not be null")));
		};

		It(TEXT("every Struct-accepting method raises on nullptr"),
			[this, Expect]()
		{
			Expect(TEXT("SetTooltip"),
				[]() { UUserDefinedStructToolset::SetTooltip(nullptr, TEXT("x")); });
			Expect(TEXT("AddVariable"),
				[]() { UUserDefinedStructToolset::AddVariable(nullptr, TEXT("int"), {}); });
			Expect(TEXT("AddStructVariable"), []()
			{
				UUserDefinedStructToolset::AddStructVariable(
					nullptr, TBaseStructure<FVector>::Get(), {});
			});
			Expect(TEXT("AddObjectVariable"), []()
			{
				UUserDefinedStructToolset::AddObjectVariable(
					nullptr, UObject::StaticClass(), {});
			});
			Expect(TEXT("RemoveVariable"),
				[]() { UUserDefinedStructToolset::RemoveVariable(nullptr, TEXT("x")); });
			Expect(TEXT("RenameVariable"), []()
			{
				UUserDefinedStructToolset::RenameVariable(nullptr, TEXT("a"), TEXT("b"));
			});
			Expect(TEXT("SetVariableDefaultValue"), []()
			{
				UUserDefinedStructToolset::SetVariableDefaultValue(nullptr, TEXT("x"), TEXT("0"));
			});
			Expect(TEXT("SetVariableTooltip"), []()
			{
				UUserDefinedStructToolset::SetVariableTooltip(nullptr, TEXT("x"), TEXT("y"));
			});
			Expect(TEXT("SetVariableEditableOnInstance"), []()
			{
				UUserDefinedStructToolset::SetVariableEditableOnInstance(nullptr, TEXT("x"), false);
			});
			Expect(TEXT("SetVariableSaveGame"), []()
			{
				UUserDefinedStructToolset::SetVariableSaveGame(nullptr, TEXT("x"), true);
			});
			Expect(TEXT("MoveVariable"), []()
			{
				UUserDefinedStructToolset::MoveVariable(nullptr, TEXT("a"), TEXT("b"), true);
			});
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
