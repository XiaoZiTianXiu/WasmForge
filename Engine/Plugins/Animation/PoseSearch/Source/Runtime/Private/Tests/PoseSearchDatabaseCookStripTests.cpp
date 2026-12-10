// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Animation/AnimSequence.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Misc/Optional.h"
#include "PoseSearch/Chooser/PoseSearchChooserColumn.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Serialization/ArchiveSavePackageDataBuffer.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Templates/Function.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::PoseSearch::Private::DatabaseCookStripTests
{
	enum class ESaveKind : uint8
	{
		// A save for the editor: nothing is stripped
		Editor,
		// A cook save, with the archive flags of the package writer
		Cook,
		// A cook save, with the archive flags of the package harvester that collects the cooked package imports
		CookHarvest,
	};

	struct FSaveOptions
	{
		ESaveKind Kind = ESaveKind::Cook;
		bool bUnversioned = true;
	};

	/** Saving archive that records the objects it writes, and calls OnObjectReference before writing each of them. */
	class FRecordingObjectWriter final : public FObjectWriter
	{
	public:
		FRecordingObjectWriter(TArray<uint8>& InBytes, const FSaveOptions& Options, FArchiveSavePackageData* SavePackageData)
			: FObjectWriter(InBytes)
		{
			SetUseUnversionedPropertySerialization(Options.bUnversioned);
			if (SavePackageData)
			{
				SetFilterEditorOnly(true);
				SetSavePackageData(SavePackageData);
			}
			if (Options.Kind == ESaveKind::CookHarvest)
			{
				SetIsPersistent(true);
				ArIsObjectReferenceCollector = true;
			}
		}

		using FObjectWriter::operator<<;

		virtual FArchive& operator<<(UObject*& Value) override
		{
			RecordReference(Value);
			return FObjectWriter::operator<<(Value);
		}

		virtual FArchive& operator<<(FObjectPtr& Value) override
		{
			RecordReference(Value.Get());
			return FObjectWriter::operator<<(Value);
		}

		TSet<const UObject*> ReferencedObjects;
		TFunction<void()> OnObjectReference;

	private:
		void RecordReference(const UObject* Object)
		{
			if (OnObjectReference)
			{
				OnObjectReference();
			}
			if (Object)
			{
				ReferencedObjects.Add(Object);
			}
		}
	};

	/** Reader for the bytes FRecordingObjectWriter wrote with the same options. */
	class FMatchingObjectReader final : public FObjectReader
	{
	public:
		FMatchingObjectReader(const TArray<uint8>& InBytes, const FSaveOptions& Options)
			: FObjectReader(InBytes)
		{
			SetUseUnversionedPropertySerialization(Options.bUnversioned);
			SetFilterEditorOnly(Options.Kind != ESaveKind::Editor);
		}
	};

	/**
	 * Sets OutSavePackageData to cook data for the running platform, unless Options is an editor save.
	 * Returns false if a cook save has no platform to cook for.
	 */
	static bool EmplaceSavePackageData(FAutomationTestBase& Test, const FSaveOptions& Options, TOptional<FArchiveSavePackageDataBuffer>& OutSavePackageData)
	{
		if (Options.Kind == ESaveKind::Editor)
		{
			return true;
		}

		const ITargetPlatform* TargetPlatform = GetTargetPlatformManagerRef().GetRunningTargetPlatform();
		if (!TargetPlatform)
		{
			Test.AddError(TEXT("No running target platform to cook for"));
			return false;
		}

		// Emplaced, not returned: the buffer points into itself
		OutSavePackageData.Emplace(TargetPlatform, GetTransientPackage());
		return true;
	}

	struct FSaveResult
	{
		TArray<uint8> Bytes;
		TSet<const UObject*> ReferencedObjects;
		bool bSaved = false;
	};

	static FSaveResult SaveObject(FAutomationTestBase& Test, UObject& Object, const FSaveOptions& Options, TFunction<void()> OnObjectReference = nullptr)
	{
		FSaveResult Result;
		TOptional<FArchiveSavePackageDataBuffer> SavePackageData;
		if (!EmplaceSavePackageData(Test, Options, SavePackageData))
		{
			return Result;
		}

		FRecordingObjectWriter Writer(Result.Bytes, Options, SavePackageData.GetPtrOrNull());
		if (Options.Kind != ESaveKind::Editor && !Writer.IsCooking())
		{
			Test.AddError(TEXT("The cook save archive is not cooking"));
			return Result;
		}
		Writer.OnObjectReference = MoveTemp(OnObjectReference);
		Object.Serialize(Writer);
		Result.ReferencedObjects = MoveTemp(Writer.ReferencedObjects);
		Result.bSaved = !Writer.IsError();
		return Result;
	}

	/** Transient database with an enabled and a disabled entry, each referencing its own sequence. */
	struct FTestDatabase
	{
		TStrongObjectPtr<UAnimSequence> EnabledSequence;
		TStrongObjectPtr<UAnimSequence> DisabledSequence;
		TStrongObjectPtr<UPoseSearchDatabase> Database;

		FTestDatabase()
			: EnabledSequence(NewObject<UAnimSequence>(GetTransientPackage()))
			, DisabledSequence(NewObject<UAnimSequence>(GetTransientPackage()))
		{
			AddEntries(true);
		}

		// Uses the sequences of Other, so both databases write the same object references. bDisabledEntryHasAsset false
		// builds the database the way the cook writes Other.
		FTestDatabase(const FTestDatabase& Other, bool bDisabledEntryHasAsset)
			: EnabledSequence(Other.EnabledSequence)
			, DisabledSequence(Other.DisabledSequence)
		{
			AddEntries(bDisabledEntryHasAsset);
		}

		void AddEntries(bool bDisabledEntryHasAsset)
		{
			Database.Reset(NewObject<UPoseSearchDatabase>(GetTransientPackage()));

			FPoseSearchDatabaseAnimationAsset EnabledEntry;
			EnabledEntry.AnimAsset = EnabledSequence.Get();
			Database->AddAnimationAsset(EnabledEntry);

			FPoseSearchDatabaseAnimationAsset DisabledEntry;
			DisabledEntry.AnimAsset = bDisabledEntryHasAsset ? DisabledSequence.Get() : nullptr;
			DisabledEntry.bEnabled = false;
			Database->AddAnimationAsset(DisabledEntry);
		}

		TArray<FPoseSearchDatabaseAnimationAsset> CopyEntries() const
		{
			TArray<FPoseSearchDatabaseAnimationAsset> Entries;
			for (int32 Index = 0; Index < Database->GetNumAnimationAssets(); ++Index)
			{
				if (const FPoseSearchDatabaseAnimationAsset* Entry = Database->GetDatabaseAnimationAsset(Index))
				{
					Entries.Add(*Entry);
				}
			}
			return Entries;
		}
	};

	/** Loads Bytes, saved from a test database with Options, into a new database and returns its entries. Not for unversioned cook saves. */
	static TArray<FPoseSearchDatabaseAnimationAsset> LoadEntries(const TArray<uint8>& Bytes, const FSaveOptions& Options)
	{
		TStrongObjectPtr<UPoseSearchDatabase> LoadedDatabase(NewObject<UPoseSearchDatabase>(GetTransientPackage()));
		FMatchingObjectReader Reader(Bytes, Options);
		LoadedDatabase->Serialize(Reader);

		TArray<FPoseSearchDatabaseAnimationAsset> Entries;
		for (int32 Index = 0; Index < LoadedDatabase->GetNumAnimationAssets(); ++Index)
		{
			if (const FPoseSearchDatabaseAnimationAsset* Entry = LoadedDatabase->GetDatabaseAnimationAsset(Index))
			{
				Entries.Add(*Entry);
			}
		}
		return Entries;
	}

	static const FSaveOptions AllCookSaveOptions[] =
	{
		{ ESaveKind::Cook, true },
		{ ESaveKind::Cook, false },
	};

	static FString DescribeOptions(const FSaveOptions& Options)
	{
		return Options.bUnversioned ? TEXT("unversioned") : TEXT("tagged");
	}
} // namespace UE::PoseSearch::Private::DatabaseCookStripTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchDatabaseCookStripWritesNullTest, "Animation.PoseSearch.DatabaseCookStrip.WritesDisabledEntryWithoutAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchDatabaseCookStripWritesNullTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch::Private::DatabaseCookStripTests;

	const FTestDatabase TestDatabase;
	const FTestDatabase HandStrippedDatabase(TestDatabase, false);
	for (const FSaveOptions& Options : AllCookSaveOptions)
	{
		const FSaveResult Saved = SaveObject(*this, *TestDatabase.Database, Options);
		if (!TestTrue(FString::Printf(TEXT("Cook save (%s)"), *DescribeOptions(Options)), Saved.bSaved))
		{
			continue;
		}

		TestTrue(FString::Printf(TEXT("Enabled asset is written (%s)"), *DescribeOptions(Options)), Saved.ReferencedObjects.Contains(TestDatabase.EnabledSequence.Get()));
		TestFalse(FString::Printf(TEXT("Disabled asset is not written (%s)"), *DescribeOptions(Options)), Saved.ReferencedObjects.Contains(TestDatabase.DisabledSequence.Get()));

		if (Options.bUnversioned)
		{
			// The editor doesn't load unversioned editor-only-filtered data, so compare with the hand-stripped database,
			// which has both entries and no asset on the disabled one.
			const FSaveResult HandStrippedSaved = SaveObject(*this, *HandStrippedDatabase.Database, Options);
			TestTrue(TEXT("Cook save bytes equal the hand-stripped database bytes (unversioned)"), HandStrippedSaved.bSaved && Saved.Bytes == HandStrippedSaved.Bytes);
			continue;
		}

		const TArray<FPoseSearchDatabaseAnimationAsset> Loaded = LoadEntries(Saved.Bytes, Options);
		if (!TestEqual(FString::Printf(TEXT("Loaded entry count keeps disabled entries (%s)"), *DescribeOptions(Options)), Loaded.Num(), 2))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("Enabled entry keeps its asset (%s)"), *DescribeOptions(Options)), Loaded[0].AnimAsset == TestDatabase.EnabledSequence.Get());
		TestNull(FString::Printf(TEXT("Disabled entry is written without its asset (%s)"), *DescribeOptions(Options)), Loaded[1].AnimAsset.Get());
	}
	return true;
}

// The stripped entry goes through the serialization a hand-stripped database uses, so cooked bytes don't change. Tagged
// saves also record in the array tag that a native serializer wrote an element, a flag bit that loading ignores.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchDatabaseCookStripBytesTest, "Animation.PoseSearch.DatabaseCookStrip.MatchesHandStrippedBytes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchDatabaseCookStripBytesTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch::Private::DatabaseCookStripTests;

	const FTestDatabase TestDatabase;
	const FTestDatabase HandStrippedDatabase(TestDatabase, false);
	for (const FSaveOptions& Options : AllCookSaveOptions)
	{
		const FSaveResult Saved = SaveObject(*this, *TestDatabase.Database, Options);
		const FSaveResult HandStrippedSaved = SaveObject(*this, *HandStrippedDatabase.Database, Options);
		if (!TestTrue(FString::Printf(TEXT("Cook saves (%s)"), *DescribeOptions(Options)), Saved.bSaved && HandStrippedSaved.bSaved))
		{
			continue;
		}

		if (Options.bUnversioned)
		{
			TestTrue(TEXT("Cook save bytes equal the hand-stripped database bytes (unversioned)"), Saved.Bytes == HandStrippedSaved.Bytes);
		}
		else if (TestEqual(TEXT("Cook save size equals the hand-stripped database size (tagged)"), Saved.Bytes.Num(), HandStrippedSaved.Bytes.Num()))
		{
			int32 NumDifferentBytes = 0;
			for (int32 Index = 0; Index < Saved.Bytes.Num(); ++Index)
			{
				NumDifferentBytes += Saved.Bytes[Index] != HandStrippedSaved.Bytes[Index] ? 1 : 0;
			}
			TestTrue(TEXT("Cook save bytes differ from the hand-stripped database bytes at most in the array tag flags (tagged)"), NumDifferentBytes <= 1);
		}
	}
	return true;
}

// Index builds and derived data key builders read the database while a save worker writes it
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchDatabaseCookStripLiveUnchangedTest, "Animation.PoseSearch.DatabaseCookStrip.LiveDatabaseUnchangedDuringSave", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchDatabaseCookStripLiveUnchangedTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch::Private::DatabaseCookStripTests;

	const FTestDatabase TestDatabase;
	const TArray<FPoseSearchDatabaseAnimationAsset> EntriesBeforeSave = TestDatabase.CopyEntries();
	if (!TestEqual(TEXT("Entries before the save"), EntriesBeforeSave.Num(), 2))
	{
		return false;
	}

	for (const FSaveOptions& Options : AllCookSaveOptions)
	{
		int32 NumObservations = 0;
		int32 NumChangedObservations = 0;
		const FSaveResult Saved = SaveObject(*this, *TestDatabase.Database, Options,
			[&TestDatabase, &EntriesBeforeSave, &NumObservations, &NumChangedObservations]()
			{
				++NumObservations;
				if (TestDatabase.CopyEntries() != EntriesBeforeSave)
				{
					++NumChangedObservations;
				}
			});

		TestTrue(FString::Printf(TEXT("Cook save (%s)"), *DescribeOptions(Options)), Saved.bSaved);
		TestTrue(FString::Printf(TEXT("The save wrote object references to observe the database from (%s)"), *DescribeOptions(Options)), NumObservations > 0);
		TestEqual(FString::Printf(TEXT("Observations of a changed database during the save (%s)"), *DescribeOptions(Options)), NumChangedObservations, 0);
		TestTrue(FString::Printf(TEXT("Database after the save (%s)"), *DescribeOptions(Options)), TestDatabase.CopyEntries() == EntriesBeforeSave);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchDatabaseCookStripNoImportTest, "Animation.PoseSearch.DatabaseCookStrip.DisabledAssetIsNotImported", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchDatabaseCookStripNoImportTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch::Private::DatabaseCookStripTests;

	const FTestDatabase TestDatabase;
	const FTestDatabase HandStrippedDatabase(TestDatabase, false);
	for (const bool bUnversioned : { true, false })
	{
		const FSaveOptions Options{ ESaveKind::CookHarvest, bUnversioned };
		const FSaveResult Harvested = SaveObject(*this, *TestDatabase.Database, Options);
		const FSaveResult HandStrippedHarvested = SaveObject(*this, *HandStrippedDatabase.Database, Options);
		if (!TestTrue(FString::Printf(TEXT("Cook harvest (%s)"), *DescribeOptions(Options)), Harvested.bSaved && HandStrippedHarvested.bSaved))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("Enabled asset is referenced (%s)"), *DescribeOptions(Options)), Harvested.ReferencedObjects.Contains(TestDatabase.EnabledSequence.Get()));
		TestFalse(FString::Printf(TEXT("Disabled asset is not referenced (%s)"), *DescribeOptions(Options)), Harvested.ReferencedObjects.Contains(TestDatabase.DisabledSequence.Get()));
		TestTrue(FString::Printf(TEXT("References equal the hand-stripped database references (%s)"), *DescribeOptions(Options)),
			Harvested.ReferencedObjects.Num() == HandStrippedHarvested.ReferencedObjects.Num() && Harvested.ReferencedObjects.Includes(HandStrippedHarvested.ReferencedObjects));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchDatabaseCookStripEditorSaveTest, "Animation.PoseSearch.DatabaseCookStrip.EditorSaveKeepsDisabledAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchDatabaseCookStripEditorSaveTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch::Private::DatabaseCookStripTests;

	const FTestDatabase TestDatabase;
	for (const bool bUnversioned : { true, false })
	{
		const FSaveOptions Options{ ESaveKind::Editor, bUnversioned };
		const FSaveResult Saved = SaveObject(*this, *TestDatabase.Database, Options);
		if (!TestTrue(FString::Printf(TEXT("Editor save (%s)"), *DescribeOptions(Options)), Saved.bSaved))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("Disabled asset is referenced (%s)"), *DescribeOptions(Options)), Saved.ReferencedObjects.Contains(TestDatabase.DisabledSequence.Get()));

		const TArray<FPoseSearchDatabaseAnimationAsset> Loaded = LoadEntries(Saved.Bytes, Options);
		if (TestEqual(FString::Printf(TEXT("Loaded entry count (%s)"), *DescribeOptions(Options)), Loaded.Num(), 2))
		{
			TestTrue(FString::Printf(TEXT("Disabled entry keeps its asset (%s)"), *DescribeOptions(Options)), Loaded[1].AnimAsset == TestDatabase.DisabledSequence.Get());
			TestFalse(FString::Printf(TEXT("Disabled entry stays disabled (%s)"), *DescribeOptions(Options)), Loaded[1].bEnabled);
		}
	}
	return true;
}

// FPoseSearchColumnRow::Data has the database entry type, but chooser rows are not database entries
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchDatabaseCookStripChooserRowTest, "Animation.PoseSearch.DatabaseCookStrip.ChooserRowKeepsDisabledAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchDatabaseCookStripChooserRowTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch::Private::DatabaseCookStripTests;

	const TStrongObjectPtr<UAnimSequence> Sequence(NewObject<UAnimSequence>(GetTransientPackage()));
	FPoseSearchColumnRow Row;
	Row.Data.AnimAsset = Sequence.Get();
	Row.Data.bEnabled = false;

	UScriptStruct* RowStruct = FPoseSearchColumnRow::StaticStruct();
	for (const FSaveOptions& Options : AllCookSaveOptions)
	{
		TOptional<FArchiveSavePackageDataBuffer> SavePackageData;
		if (!EmplaceSavePackageData(*this, Options, SavePackageData))
		{
			return false;
		}

		TArray<uint8> Bytes;
		FRecordingObjectWriter Writer(Bytes, Options, SavePackageData.GetPtrOrNull());
		RowStruct->SerializeItem(Writer, &Row, nullptr);
		TestTrue(FString::Printf(TEXT("Cooked row references its asset (%s)"), *DescribeOptions(Options)), Writer.ReferencedObjects.Contains(Sequence.Get()));

		FPoseSearchColumnRow LoadedRow;
		FMatchingObjectReader Reader(Bytes, Options);
		RowStruct->SerializeItem(Reader, &LoadedRow, nullptr);
		TestTrue(FString::Printf(TEXT("Cooked row keeps its asset (%s)"), *DescribeOptions(Options)), LoadedRow.Data.AnimAsset == Sequence.Get());
		TestTrue(FString::Printf(TEXT("Live row is unchanged (%s)"), *DescribeOptions(Options)), Row.Data.AnimAsset == Sequence.Get());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
