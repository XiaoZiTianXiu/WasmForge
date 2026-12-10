// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveTableToolset.h"

#include "Curves/SimpleCurve.h"
#include "Engine/CurveTable.h"
#include "Factories/CSVImportFactory.h"
#include "ImportTestHelpers.h"
#include "Kismet/DataTableFunctionLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CurveTableToolsetTest
{
	FSimpleCurveKey MakeKey(float Time, float Value)
	{
		FSimpleCurveKey Key;
		Key.Time = Time;
		Key.Value = Value;
		return Key;
	}

	FString WriteCsvFile(const FString& Content)
	{
		return UE::EditorToolset::Testing::WriteTempFile(TEXT("CurveTableToolsetSpec-"), TEXT(".csv"), Content);
	}

	class FCurveTableAssetSandbox : public FTestAssetSandbox
	{
	public:
		FCurveTableAssetSandbox() : FTestAssetSandbox(TEXT("CurveTableToolsetSpecTemp")) {}

		UCurveTable* CreateTable(const TCHAR* Prefix = TEXT("Table"))
		{
			UCurveTable* Table = UCurveTableToolset::Create(Folder(), UniqueName(Prefix));
			return Table;
		}

		UAsyncImportResult* ImportFile(const FString& SourceFile, ERichCurveInterpMode InterpMode)
		{
			return UCurveTableToolset::ImportFile(
				Folder(), UniqueName(TEXT("Imported")), SourceFile, InterpMode);
		}

		// Imports a cubic CSV directly via the factory, bypassing UCurveTableToolset::ImportFile's
		// own rejection of cubic interpolation, to build a genuine RichCurves-mode fixture.
		UCurveTable* CreateRichCurveTable()
		{
			UCSVImportFactory* Factory = NewObject<UCSVImportFactory>();
			Factory->AutomatedImportSettings.ImportType = ECSVImportType::ECSV_CurveTable;
			Factory->AutomatedImportSettings.ImportCurveInterpMode = RCIM_Cubic;
			const FString Path = FPaths::CreateTempFilename(
				*FPaths::ProjectIntermediateDir(), TEXT("CurveTableToolsetSpecRich-"), TEXT(".csv"));
			FFileHelper::SaveStringToFile(TEXT("---,0.0,1.0\nRow,1.0,2.0\n"), *Path);
			UAsyncImportResult* Result =
				UE::ToolsetRegistry::ImportAsset(Folder(), UniqueName(TEXT("Rich")), Path, Factory);
			UCurveTable* Table = Result->Value.IsEmpty() ? nullptr : Cast<UCurveTable>(Result->Value[0].Get());
			return Table;
		}
	};
}

BEGIN_DEFINE_SPEC(FCurveTableToolsetSpec, "AIAssistant.Toolsets.EditorToolset.CurveTableToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	void ImportFileThen(
		const FString& SourceFile, ERichCurveInterpMode InterpMode, TFunction<void(UAsyncImportResult*)> Body)
	{
		TStrongObjectPtr<UAsyncImportResult> StrongResult(Sandbox->ImportFile(SourceFile, InterpMode));
		AddCommand(new FFunctionLatentCommand([this, StrongResult, Body]() mutable -> bool
		{
			if (!StrongResult->bIsComplete)
			{
				return false;
			}
			Body(StrongResult.Get());
			return true;
		}));
	}

	TUniquePtr<CurveTableToolsetTest::FCurveTableAssetSandbox> Sandbox;

END_DEFINE_SPEC(FCurveTableToolsetSpec)

void FCurveTableToolsetSpec::Define()
{
	using namespace CurveTableToolsetTest;
	using namespace UE::EditorToolset::Testing;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FCurveTableAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("Create / AddRow / RemoveRow / RenameRow"), [this]()
	{
		It(TEXT("creates a table"), [this]()
		{
			// A freshly-created CurveTable already seeds one placeholder row (named "Curve"
			// with no keys), so this only checks the type.
			UCurveTable* Table = Sandbox->CreateTable();
			TestNotNull(TEXT("Table created"), Table);
		});

		It(TEXT("list_rows reflects rows that have been added"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			const int32 InitialCount = UCurveTableToolset::ListRows(Table).Num();
			UCurveTableToolset::AddRow(Table, TEXT("TestRow"), TOptional<float>());
			const TArray<FString> Rows = UCurveTableToolset::ListRows(Table);
			TestTrue(TEXT("Contains new row"), Rows.Contains(TEXT("TestRow")));
			TestEqual(TEXT("Count increased by one"), Rows.Num(), InitialCount + 1);
		});

		It(TEXT("adds a row with a default value"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			Table->GetOutermost()->SetDirtyFlag(false);
			UCurveTableToolset::AddRow(Table, TEXT("TestRow"), TOptional<float>(5.0f));
			TestTrue(TEXT("Marked dirty"), Table->GetOutermost()->IsDirty());
			float OutXY = 0.0f;
			TEnumAsByte<EEvaluateCurveTableResult::Type> OutResult;
			UDataTableFunctionLibrary::EvaluateCurveTableRow(
				Table, TEXT("TestRow"), 999.0f, OutResult, OutXY, TEXT(""));
			TestEqual(TEXT("Default value applied"), OutXY, 5.0f);
		});

		It(TEXT("raises when adding a duplicate row"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			UCurveTableToolset::AddRow(Table, TEXT("TestRow"), TOptional<float>());
			const int32 NumRowsBefore = UCurveTableToolset::ListRows(Table).Num();
			const FString Error = CaptureError([&]()
			{
				UCurveTableToolset::AddRow(Table, TEXT("TestRow"), TOptional<float>());
			});
			TestTrue(TEXT("Duplicate row raises"), Error.Contains(TEXT("already exists")));
			TestEqual(TEXT("Row count unchanged"), UCurveTableToolset::ListRows(Table).Num(), NumRowsBefore);
		});

		It(TEXT("removes a row"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			UCurveTableToolset::AddRow(Table, TEXT("TestRow"), TOptional<float>());
			Table->GetOutermost()->SetDirtyFlag(false);
			UCurveTableToolset::RemoveRow(Table, TEXT("TestRow"));
			TestTrue(TEXT("Marked dirty"), Table->GetOutermost()->IsDirty());
			TestFalse(TEXT("Row removed"), UCurveTableToolset::ListRows(Table).Contains(TEXT("TestRow")));
		});

		It(TEXT("raises when removing a nonexistent row"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			const FString Error = CaptureError([&]()
			{
				UCurveTableToolset::RemoveRow(Table, TEXT("DoesNotExist"));
			});
			TestTrue(TEXT("Nonexistent row raises"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("renames a row and preserves its keys"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			UCurveTableToolset::AddRow(Table, TEXT("OldName"), TOptional<float>());
			UCurveTableToolset::AddKey(Table, TEXT("OldName"), MakeKey(0.0f, 42.0f));
			Table->GetOutermost()->SetDirtyFlag(false);
			UCurveTableToolset::RenameRow(Table, TEXT("OldName"), TEXT("NewName"));
			TestTrue(TEXT("Marked dirty"), Table->GetOutermost()->IsDirty());
			const TArray<FString> Rows = UCurveTableToolset::ListRows(Table);
			TestTrue(TEXT("New name present"), Rows.Contains(TEXT("NewName")));
			TestFalse(TEXT("Old name gone"), Rows.Contains(TEXT("OldName")));
			TestEqual(TEXT("Key preserved"), UCurveTableToolset::GetKeys(Table, TEXT("NewName")).Num(), 1);
		});

		It(TEXT("raises when renaming a nonexistent row"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			const FString Error = CaptureError([&]()
			{
				UCurveTableToolset::RenameRow(Table, TEXT("DoesNotExist"), TEXT("NewName"));
			});
			TestTrue(TEXT("Nonexistent source row raises"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("raises when renaming to a name that already exists"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			UCurveTableToolset::AddRow(Table, TEXT("Row1"), TOptional<float>());
			UCurveTableToolset::AddRow(Table, TEXT("Row2"), TOptional<float>());
			const FString Error = CaptureError([&]()
			{
				UCurveTableToolset::RenameRow(Table, TEXT("Row1"), TEXT("Row2"));
			});
			TestTrue(TEXT("Duplicate target name raises"), Error.Contains(TEXT("already exists")));
		});

		It(TEXT("rejects operations on a RichCurves-mode table instead of crashing"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateRichCurveTable();
			if (TestNotNull(TEXT("Rich table created"), Table))
			{
				const TArray<FString> RowsBefore = UCurveTableToolset::ListRows(Table);
				const FString AddError = CaptureError([&]()
				{
					UCurveTableToolset::AddRow(Table, TEXT("NewRow"), TOptional<float>());
				});
				TestTrue(TEXT("AddRow raises on rich table"), AddError.Contains(TEXT("rich curves")));
				const FString SetError = CaptureError([&]()
				{
					UCurveTableToolset::SetKeys(Table, RowsBefore[0], {MakeKey(0.0f, 1.0f)});
				});
				TestTrue(TEXT("SetKeys raises on rich table"), SetError.Contains(TEXT("rich curves")));
				TestEqual(TEXT("Rows unchanged"), UCurveTableToolset::ListRows(Table), RowsBefore);
			}
		});
	});

	Describe(TEXT("AddKey / SetKeys / GetKeys"), [this]()
	{
		It(TEXT("adds and reads back keys"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			UCurveTableToolset::AddRow(Table, TEXT("TestRow"), TOptional<float>());
			Table->GetOutermost()->SetDirtyFlag(false);
			TestTrue(TEXT("Key added"), UCurveTableToolset::AddKey(Table, TEXT("TestRow"), MakeKey(0.0f, 1.0f)));
			TestTrue(TEXT("Marked dirty"), Table->GetOutermost()->IsDirty());
			UCurveTableToolset::AddKey(Table, TEXT("TestRow"), MakeKey(1.0f, 2.0f));
			const TArray<FSimpleCurveKey> Keys = UCurveTableToolset::GetKeys(Table, TEXT("TestRow"));
			TestEqual(TEXT("Two keys"), Keys.Num(), 2);
		});

		It(TEXT("SetKeys replaces all keys in a row"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			UCurveTableToolset::AddRow(Table, TEXT("TestRow"), TOptional<float>());
			UCurveTableToolset::AddKey(Table, TEXT("TestRow"), MakeKey(0.0f, 1.0f));
			Table->GetOutermost()->SetDirtyFlag(false);
			TestTrue(TEXT("SetKeys succeeded"), UCurveTableToolset::SetKeys(
				Table, TEXT("TestRow"), {MakeKey(2.0f, 3.0f), MakeKey(4.0f, 5.0f)}));
			TestTrue(TEXT("Marked dirty"), Table->GetOutermost()->IsDirty());
			const TArray<FSimpleCurveKey> Keys = UCurveTableToolset::GetKeys(Table, TEXT("TestRow"));
			TestEqual(TEXT("Two keys"), Keys.Num(), 2);
			TestFalse(TEXT("Old key gone"), Keys.ContainsByPredicate(
				[](const FSimpleCurveKey& Key) { return FMath::IsNearlyEqual(Key.Time, 0.0f); }));
		});

		It(TEXT("raises when adding a key to a nonexistent row"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			const FString Error = CaptureError([&]()
			{
				UCurveTableToolset::AddKey(Table, TEXT("DoesNotExist"), MakeKey(0.0f, 1.0f));
			});
			TestTrue(TEXT("Nonexistent row raises"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("raises when setting keys on a nonexistent row"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			const FString Error = CaptureError([&]()
			{
				UCurveTableToolset::SetKeys(Table, TEXT("DoesNotExist"), {MakeKey(0.0f, 1.0f)});
			});
			TestTrue(TEXT("Nonexistent row raises"), Error.Contains(TEXT("does not exist")));
		});

		It(TEXT("GetKeys returns an empty list for a row with no keys"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			UCurveTableToolset::AddRow(Table, TEXT("TestRow"), TOptional<float>());
			TestEqual(TEXT("No keys"), UCurveTableToolset::GetKeys(Table, TEXT("TestRow")).Num(), 0);
		});

		It(TEXT("raises when getting keys for a nonexistent row"), [this]()
		{
			UCurveTable* Table = Sandbox->CreateTable();
			const FString Error = CaptureError([&]()
			{
				UCurveTableToolset::GetKeys(Table, TEXT("DoesNotExist"));
			});
			TestTrue(TEXT("Nonexistent row raises"), Error.Contains(TEXT("does not exist")));
		});
	});

	Describe(TEXT("ImportFile"), [this]()
	{
		It(TEXT("populates a CurveTable from CSV times and values"), [this]()
		{
			const FString Path = FPaths::CreateTempFilename(
				*FPaths::ProjectIntermediateDir(), TEXT("CurveTableToolsetSpec-"), TEXT(".csv"));
			FFileHelper::SaveStringToFile(
				TEXT("---,0.0,1.0,2.0\nCurveA,10.0,20.0,30.0\nCurveB,5.0,15.0,25.0\n"), *Path);
			ImportFileThen(Path, RCIM_Linear, [this](UAsyncImportResult* Result)
			{
				TestTrue(TEXT("No error"), Result->Error.IsEmpty());
				if (TestEqual(TEXT("One asset produced"), Result->Value.Num(), 1))
				{
					UCurveTable* Table = Cast<UCurveTable>(Result->Value[0].Get());
					if (TestNotNull(TEXT("Is a CurveTable"), Table))
					{
						const TArray<FString> Rows = UCurveTableToolset::ListRows(Table);
						TestEqual(TEXT("Two rows"), Rows.Num(), 2);
						TestTrue(TEXT("Contains CurveA"), Rows.Contains(TEXT("CurveA")));
						TestTrue(TEXT("Contains CurveB"), Rows.Contains(TEXT("CurveB")));
						const TArray<FSimpleCurveKey> KeysA = UCurveTableToolset::GetKeys(Table, TEXT("CurveA"));
						if (TestEqual(TEXT("Three keys"), KeysA.Num(), 3))
						{
							TestEqual(TEXT("First key time"), KeysA[0].Time, 0.0f);
							TestEqual(TEXT("First key value"), KeysA[0].Value, 10.0f);
							TestEqual(TEXT("Last key time"), KeysA[2].Time, 2.0f);
							TestEqual(TEXT("Last key value"), KeysA[2].Value, 30.0f);
						}
					}
				}
			});
		});

		It(TEXT("carries an error instead of raising when interp mode is cubic"), [this]()
		{
			const FString Path = FPaths::CreateTempFilename(
				*FPaths::ProjectIntermediateDir(), TEXT("CurveTableToolsetSpecCubic-"), TEXT(".csv"));
			FFileHelper::SaveStringToFile(TEXT("---,0.0,1.0\nRow,1.0,2.0\n"), *Path);
			ImportFileThen(Path, RCIM_Cubic, [this](UAsyncImportResult* Result)
			{
				TestFalse(TEXT("Error is set"), Result->Error.IsEmpty());
			});
		});

		It(TEXT("carries an error instead of raising for an unsupported file extension"), [this]()
		{
			const FString Path = FPaths::CreateTempFilename(
				*FPaths::ProjectIntermediateDir(), TEXT("CurveTableToolsetSpecUnsupported-"), TEXT(".json"));
			FFileHelper::SaveStringToFile(TEXT("{}"), *Path);
			ImportFileThen(Path, RCIM_Linear, [this](UAsyncImportResult* Result)
			{
				TestFalse(TEXT("Error is set"), Result->Error.IsEmpty());
			});
		});

		// CurveTable imports pin a factory, so each result below is already complete when
		// ImportFile returns.
		It(TEXT("fails on an existing name unless bReplaceExisting is set, and replaces in place"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Replace"));
			UAsyncImportResult* First = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteCsvFile(TEXT("---,0.0\nOld,1.0\n")), RCIM_Linear);
			UCurveTable* Original = First->Value.IsEmpty() ? nullptr : Cast<UCurveTable>(First->Value[0].Get());
			if (!TestNotNull(TEXT("First import succeeds"), Original))
			{
				return;
			}

			const FString NewCsv = WriteCsvFile(TEXT("---,0.0\nNew,2.0\n"));
			UAsyncImportResult* Blocked = UCurveTableToolset::ImportFile(Sandbox->Folder(), AssetName, NewCsv, RCIM_Linear);
			TestTrue(TEXT("Second import without the flag fails"), Blocked->Error.Contains(TEXT("already exists")));
			TestTrue(TEXT("Error names the flag"), Blocked->Error.Contains(TEXT("bReplaceExisting")));

			UAsyncImportResult* Replaced = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, NewCsv, RCIM_Linear, /*bReplaceExisting=*/true);
			TestTrue(TEXT("Import with the flag succeeds"), Replaced->Error.IsEmpty());
			if (TestEqual(TEXT("One asset produced"), Replaced->Value.Num(), 1))
			{
				TestTrue(TEXT("Same object, so references stay valid"), Replaced->Value[0].Get() == Original);
				TestEqual(TEXT("Rows come from the new file"), UCurveTableToolset::ListRows(Original), TArray<FString>{TEXT("New")});
			}
		});

		It(TEXT("keeps an existing table's rows when the replacement file is invalid"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("BadReplace"));
			UAsyncImportResult* First = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteCsvFile(TEXT("---,0.0\nKept,1.0\n")), RCIM_Linear);
			UCurveTable* Original = First->Value.IsEmpty() ? nullptr : Cast<UCurveTable>(First->Value[0].Get());
			if (!TestNotNull(TEXT("First import succeeds"), Original))
			{
				return;
			}

			UAsyncImportResult* Replaced = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteCsvFile(TEXT("")), RCIM_Linear, /*bReplaceExisting=*/true);
			TestTrue(TEXT("Invalid file fails"), Replaced->Error.Contains(TEXT("Cannot import")));
			TestEqual(TEXT("Existing rows are untouched"), UCurveTableToolset::ListRows(Original), TArray<FString>{TEXT("Kept")});
		});

		It(TEXT("creates no table for an invalid file"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Invalid"));
			UAsyncImportResult* Result = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteCsvFile(TEXT("")), RCIM_Linear);
			TestTrue(TEXT("Invalid file fails"), Result->Error.Contains(TEXT("Cannot import")));
			TestFalse(TEXT("No table is created"),
				UE::ToolsetRegistry::GetEditorAssetSubsystem()->DoesAssetExist(Sandbox->Folder() / AssetName));
		});

		It(TEXT("refuses to replace an existing asset of another class"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Clash"));
			if (!TestNotNull(TEXT("Blocking Blueprint created"), CreateBlockingBlueprint(Sandbox->Folder(), AssetName)))
			{
				return;
			}

			UAsyncImportResult* Result = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteCsvFile(TEXT("---,0.0\nRow,1.0\n")), RCIM_Linear, /*bReplaceExisting=*/true);
			TestTrue(TEXT("Class clash raises"), Result->Error.Contains(TEXT("cannot replace")));
		});

		It(TEXT("leaves the asset unsaved by default and saves it when bSave is set"), [this]()
		{
			const FString Csv = WriteCsvFile(TEXT("---,0.0\nRow,1.0\n"));

			UAsyncImportResult* Unsaved = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Unsaved")), Csv, RCIM_Linear);
			if (TestEqual(TEXT("Unsaved import succeeds"), Unsaved->Value.Num(), 1))
			{
				TestTrue(TEXT("Left dirty"), Unsaved->Value[0]->GetPackage()->IsDirty());
			}

			UAsyncImportResult* Saved = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Saved")), Csv, RCIM_Linear,
				/*bReplaceExisting=*/false, /*bSave=*/true);
			if (TestEqual(TEXT("Saved import succeeds"), Saved->Value.Num(), 1))
			{
				UPackage* Package = Saved->Value[0]->GetPackage();
				TestFalse(TEXT("Not dirty"), Package->IsDirty());
				TestTrue(TEXT("On disk"), FPackageName::DoesPackageExist(Package->GetName()));
			}
		});

		It(TEXT("reports a failed save and leaves the import in memory"), [this]()
		{
			AddExpectedSaveFailureErrors(*this);
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("SaveFails"));
			const FString Csv = WriteCsvFile(TEXT("---,0.0\nRow,1.0\n"));
			UAsyncImportResult* First = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, Csv, RCIM_Linear, /*bReplaceExisting=*/false, /*bSave=*/true);
			if (!TestEqual(TEXT("First import produces one asset"), First->Value.Num(), 1))
			{
				return;
			}
			UObject* Table = First->Value[0].Get();
			if (!TestTrue(TEXT("Package file made read-only"), SetPackageFileReadOnly(Table, true)))
			{
				return;
			}

			UAsyncImportResult* Second = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, Csv, RCIM_Linear, /*bReplaceExisting=*/true, /*bSave=*/true);
			SetPackageFileReadOnly(Table, false);
			TestTrue(TEXT("Save failure raises"), Second->Error.Contains(TEXT("failed to save")));
			TestTrue(TEXT("Import is left unsaved in memory"), Table->GetPackage()->IsDirty());
		});

		It(TEXT("refuses to import over a folder of the same name"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Folder"));
			if (!TestTrue(TEXT("Blocking folder created"), CreateBlockingFolder(Sandbox->Folder(), AssetName)))
			{
				return;
			}

			UAsyncImportResult* Result = UCurveTableToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteCsvFile(TEXT("---,0.0\nRow,1.0\n")), RCIM_Linear, /*bReplaceExisting=*/true);
			TestTrue(TEXT("Folder clash raises"), Result->Error.Contains(TEXT("already exists as a folder")));
		});

		It(TEXT("carries an error for a source file that does not exist"), [this]()
		{
			ImportFileThen(FPaths::ProjectIntermediateDir() / TEXT("CurveTableToolsetSpecDoesNotExist.csv"), RCIM_Linear,
				[this](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Missing source raises"), Result->Error.Contains(TEXT("not found")));
				});
		});
	});

	Describe(TEXT("Diff"), [this]()
	{
		It(TEXT("returns an empty diff for identical tables"), [this]()
		{
			UCurveTable* A = Sandbox->CreateTable();
			UCurveTable* B = Sandbox->CreateTable();
			for (UCurveTable* Table : {A, B})
			{
				UCurveTableToolset::AddRow(Table, TEXT("Row"), TOptional<float>());
				UCurveTableToolset::AddKey(Table, TEXT("Row"), MakeKey(0.0f, 1.0f));
			}
			TestEqual(TEXT("Empty diff"), UCurveTableToolset::Diff(A->GetPathName(), B->GetPathName()), FString());
		});

		It(TEXT("mentions an added row, removed row, and a changed key value"), [this]()
		{
			UCurveTable* Old = Sandbox->CreateTable(TEXT("Old"));
			UCurveTable* New = Sandbox->CreateTable(TEXT("New"));
			UCurveTableToolset::AddRow(Old, TEXT("RowA"), TOptional<float>());
			UCurveTableToolset::AddKey(Old, TEXT("RowA"), MakeKey(0.0f, 1.0f));
			UCurveTableToolset::AddRow(Old, TEXT("RowB"), TOptional<float>());
			UCurveTableToolset::AddKey(Old, TEXT("RowB"), MakeKey(0.0f, 5.0f));
			UCurveTableToolset::AddRow(New, TEXT("RowB"), TOptional<float>());
			UCurveTableToolset::AddKey(New, TEXT("RowB"), MakeKey(0.0f, 99.0f));
			UCurveTableToolset::AddRow(New, TEXT("RowC"), TOptional<float>());
			UCurveTableToolset::AddKey(New, TEXT("RowC"), MakeKey(0.0f, 7.0f));

			const FString Diff = UCurveTableToolset::Diff(Old->GetPathName(), New->GetPathName());
			TestTrue(TEXT("Mentions removed row"), Diff.Contains(TEXT("RowA")));
			TestTrue(TEXT("Mentions added row"), Diff.Contains(TEXT("RowC")));
			TestTrue(TEXT("Mentions old value of modified row"), Diff.Contains(TEXT("5")));
			TestTrue(TEXT("Mentions new value of modified row"), Diff.Contains(TEXT("99")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
