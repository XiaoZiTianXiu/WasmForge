// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

#include "Engine/UserDefinedEnum.h"
#include "UserDefinedEnumToolset.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UserDefinedEnumToolsetTest
{
	class FEnumAssetSandbox : public FTestAssetSandbox
	{
	public:
		FEnumAssetSandbox() : FTestAssetSandbox(TEXT("EnumToolsetTest")) {}

		/** Creates an empty enum asset and tracks it for cleanup. */
		UUserDefinedEnum* CreateEnum()
		{
			UUserDefinedEnum* Enum = UUserDefinedEnumToolset::Create(Folder(), UniqueName(TEXT("Enum")));
			return Enum;
		}
	};
}

BEGIN_DEFINE_SPEC(FUserDefinedEnumToolsetSpec, "AIAssistant.Toolsets.EditorToolset.UserDefinedEnumToolset",
	EAutomationTestFlags::EditorContext
	| EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// One sandbox for the whole run, so enum deletion batches at AfterAll instead of costing a
	// UTransBuffer::Reset per test.
	TUniquePtr<UserDefinedEnumToolsetTest::FEnumAssetSandbox> Sandbox;

END_DEFINE_SPEC(FUserDefinedEnumToolsetSpec)

void FUserDefinedEnumToolsetSpec::Define()
{
	using namespace UserDefinedEnumToolsetTest;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FEnumAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("Create"), [this]()
	{
		It(TEXT("creates an empty user-defined enum"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			TestNotNull(TEXT("Enum is created"), Enum);
			if (Enum)
			{
				TestEqual(TEXT("New enum has no enumerators"),
					UUserDefinedEnumToolset::GetEnumerators(Enum).Num(), 0);
			}
		});

		It(TEXT("raises when the asset name is empty"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::Create(Sandbox->Folder(), TEXT(""));
			});
			TestTrue(TEXT("Empty name raises"), Error.Contains(TEXT("must not be empty")));
		});

		It(TEXT("raises when an asset already exists at the path"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			if (TestNotNull(TEXT("First create succeeds"), Enum))
			{
				const FString Name = Enum->GetName();
				const FString Error = CaptureError([&]()
				{
					UUserDefinedEnumToolset::Create(Sandbox->Folder(), Name);
				});
				TestTrue(TEXT("Duplicate path raises"), Error.Contains(TEXT("already exists")));
			}
		});
	});

	Describe(TEXT("AddEnumerator"), [this]()
	{
		It(TEXT("appends an enumerator with the given display name"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			const FUserDefinedEnumerator Added = UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			TestEqual(TEXT("Index is 0"), Added.Index, 0);
			TestEqual(TEXT("Display name matches"), Added.DisplayName, FString(TEXT("Red")));
			TestEqual(TEXT("Enum now has one enumerator"),
				UUserDefinedEnumToolset::GetEnumerators(Enum).Num(), 1);
		});

		It(TEXT("uses a default display name when none is given"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			const FUserDefinedEnumerator Added = UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT(""));
			TestFalse(TEXT("Default display name is non-empty"), Added.DisplayName.IsEmpty());
		});

		It(TEXT("assigns sequential values to appended enumerators"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			const FUserDefinedEnumerator Second = UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Green"));
			TestEqual(TEXT("Second index is 1"), Second.Index, 1);
			TestEqual(TEXT("Second value is 1"), (int32)Second.Value, 1);
		});

		It(TEXT("raises on a duplicate display name and leaves the enum unchanged"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			});
			TestTrue(TEXT("Duplicate display name raises"), Error.Contains(TEXT("valid display name")));
			TestEqual(TEXT("Enum still has one enumerator after rollback"),
				UUserDefinedEnumToolset::GetEnumerators(Enum).Num(), 1);
		});

		It(TEXT("raises when the enum is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::AddEnumerator(nullptr, TEXT("Red"));
			});
			TestTrue(TEXT("Null enum raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("GetEnumerators"), [this]()
	{
		It(TEXT("returns enumerators in order"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Green"));
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Blue"));

			const TArray<FUserDefinedEnumerator> Entries = UUserDefinedEnumToolset::GetEnumerators(Enum);
			TestEqual(TEXT("Three enumerators"), Entries.Num(), 3);
			TestEqual(TEXT("First is Red"), Entries[0].DisplayName, FString(TEXT("Red")));
			TestEqual(TEXT("Second is Green"), Entries[1].DisplayName, FString(TEXT("Green")));
			TestEqual(TEXT("Third is Blue"), Entries[2].DisplayName, FString(TEXT("Blue")));
		});

		It(TEXT("raises when the enum is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::GetEnumerators(nullptr);
			});
			TestTrue(TEXT("Null enum raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("RemoveEnumerator"), [this]()
	{
		It(TEXT("removes the enumerator and shifts later ones down"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Green"));
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Blue"));

			UUserDefinedEnumToolset::RemoveEnumerator(Enum, 1);

			const TArray<FUserDefinedEnumerator> Entries = UUserDefinedEnumToolset::GetEnumerators(Enum);
			TestEqual(TEXT("Two enumerators remain"), Entries.Num(), 2);
			TestEqual(TEXT("First is still Red"), Entries[0].DisplayName, FString(TEXT("Red")));
			TestEqual(TEXT("Blue shifted to index 1"), Entries[1].DisplayName, FString(TEXT("Blue")));
			TestEqual(TEXT("Blue value re-indexed to 1"), (int32)Entries[1].Value, 1);
		});

		It(TEXT("raises when the index is out of range"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::RemoveEnumerator(Enum, 5);
			});
			TestTrue(TEXT("Out-of-range index raises"), Error.Contains(TEXT("out of range")));
		});

		It(TEXT("raises when the enum is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::RemoveEnumerator(nullptr, 0);
			});
			TestTrue(TEXT("Null enum raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("SetDisplayName"), [this]()
	{
		It(TEXT("updates the display name"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			UUserDefinedEnumToolset::SetDisplayName(Enum, 0, TEXT("Crimson"));
			TestEqual(TEXT("Display name updated"),
				UUserDefinedEnumToolset::GetEnumerators(Enum)[0].DisplayName, FString(TEXT("Crimson")));
		});

		It(TEXT("raises when the index is out of range"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::SetDisplayName(Enum, 0, TEXT("Crimson"));
			});
			TestTrue(TEXT("Out-of-range index raises"), Error.Contains(TEXT("out of range")));
		});

		It(TEXT("raises on a duplicate display name"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Green"));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::SetDisplayName(Enum, 1, TEXT("Red"));
			});
			TestTrue(TEXT("Duplicate display name raises"), Error.Contains(TEXT("valid display name")));
		});

		It(TEXT("raises when the enum is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::SetDisplayName(nullptr, 0, TEXT("Crimson"));
			});
			TestTrue(TEXT("Null enum raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("MoveEnumerator"), [this]()
	{
		It(TEXT("reorders enumerators"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Green"));
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Blue"));

			UUserDefinedEnumToolset::MoveEnumerator(Enum, 0, 2);

			const TArray<FUserDefinedEnumerator> Entries = UUserDefinedEnumToolset::GetEnumerators(Enum);
			TestEqual(TEXT("Green is now first"), Entries[0].DisplayName, FString(TEXT("Green")));
			TestEqual(TEXT("Blue is now second"), Entries[1].DisplayName, FString(TEXT("Blue")));
			TestEqual(TEXT("Red moved to last"), Entries[2].DisplayName, FString(TEXT("Red")));
		});

		It(TEXT("raises when an index is out of range"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			UUserDefinedEnumToolset::AddEnumerator(Enum, TEXT("Red"));
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::MoveEnumerator(Enum, 0, 3);
			});
			TestTrue(TEXT("Out-of-range index raises"), Error.Contains(TEXT("in range")));
		});

		It(TEXT("raises when the enum is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::MoveEnumerator(nullptr, 0, 1);
			});
			TestTrue(TEXT("Null enum raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("Bitflags"), [this]()
	{
		It(TEXT("round-trips the bitflags state"), [this]()
		{
			UUserDefinedEnum* Enum = Sandbox->CreateEnum();
			TestFalse(TEXT("Not a bitflags type by default"), UUserDefinedEnumToolset::IsBitflags(Enum));

			UUserDefinedEnumToolset::SetBitflags(Enum, true);
			TestTrue(TEXT("Bitflags enabled"), UUserDefinedEnumToolset::IsBitflags(Enum));

			UUserDefinedEnumToolset::SetBitflags(Enum, false);
			TestFalse(TEXT("Bitflags disabled"), UUserDefinedEnumToolset::IsBitflags(Enum));
		});

		It(TEXT("IsBitflags raises when the enum is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::IsBitflags(nullptr);
			});
			TestTrue(TEXT("Null enum raises"), Error.Contains(TEXT("must not be null")));
		});

		It(TEXT("SetBitflags raises when the enum is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UUserDefinedEnumToolset::SetBitflags(nullptr, true);
			});
			TestTrue(TEXT("Null enum raises"), Error.Contains(TEXT("must not be null")));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
