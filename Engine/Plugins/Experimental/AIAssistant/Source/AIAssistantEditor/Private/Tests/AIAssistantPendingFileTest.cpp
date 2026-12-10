// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetRegistry/AssetData.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/TopLevelAssetPath.h"

#include "AIAssistantPendingFile.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	BEGIN_DEFINE_SPEC(
		FAIAssistantPendingFileSpec,
		"AIAssistant.Assistant.PendingFile",
		AIAssistantTest::Flags)

		static constexpr const TCHAR* ContentPackageName = TEXT("/Game/PendingFileSpec/Widget");
		static constexpr const TCHAR* BlueprintPackageName =
			TEXT("/Game/PendingFileSpec/BP_UndoTest");

		// Asset data for ContentPackageName carrying the given registry tags.
		static FAssetData MakeAssetData(FAssetDataTagMap Tags)
		{
			return FAssetData(
				FName(ContentPackageName),
				FName(TEXT("/Game/PendingFileSpec")),
				FName(TEXT("Widget")),
				FTopLevelAssetPath(TEXT("/Script/Engine"), TEXT("StaticMesh")),
				MoveTemp(Tags));
		}

		// One asset inside PackageName, of the given class.
		static FAssetData MakeAssetIn(
			const TCHAR* PackageName, const TCHAR* AssetName, const TCHAR* ClassPackage,
			const TCHAR* ClassName, FAssetDataTagMap Tags = FAssetDataTagMap())
		{
			return FAssetData(
				FName(PackageName),
				FName(TEXT("/Game/PendingFileSpec")),
				FName(AssetName),
				FTopLevelAssetPath(ClassPackage, ClassName),
				MoveTemp(Tags));
		}
	END_DEFINE_SPEC(FAIAssistantPendingFileSpec)

	void FAIAssistantPendingFileSpec::Define()
	{
		Describe(TEXT("package filtering"), [this]
		{
			It(TEXT("hides the transient package"), [this]
			{
				TestFalse(
					TEXT("TransientReported"),
					MakePendingFileForPackage(TEXT("/Engine/Transient")).IsSet());
			});

			It(TEXT("hides the transient package whatever its casing"), [this]
			{
				TestFalse(
					TEXT("TransientReported"),
					MakePendingFileForPackage(TEXT("/engine/transient")).IsSet());
			});

			It(TEXT("hides script packages"), [this]
			{
				TestFalse(
					TEXT("ScriptReported"),
					MakePendingFileForPackage(TEXT("/Script/AIAssistant")).IsSet());
			});

			It(TEXT("hides an empty package name"), [this]
			{
				TestFalse(
					TEXT("EmptyReported"), MakePendingFileForPackage(FString()).IsSet());
			});

			It(TEXT("reports an ordinary content package"), [this]
			{
				TestTrue(
					TEXT("ContentReported"),
					MakePendingFileForPackage(ContentPackageName).IsSet());
			});
		});

		Describe(TEXT("display names"), [this]
		{
			It(TEXT("prefers the actor label over the asset name"), [this]
			{
				FAssetDataTagMap Tags;
				Tags.Add(FName(TEXT("ActorLabel")), TEXT("Porch Light"));

				TestEqual(
					TEXT("DisplayName"),
					GetAssetDisplayName(MakeAssetData(MoveTemp(Tags))),
					FString(TEXT("Porch Light")));
			});

			It(TEXT("prefers the actor label over the primary asset display name"), [this]
			{
				FAssetDataTagMap Tags;
				Tags.Add(FName(TEXT("ActorLabel")), TEXT("Porch Light"));
				Tags.Add(FPrimaryAssetId::PrimaryAssetDisplayNameTag, TEXT("Primary Name"));

				TestEqual(
					TEXT("DisplayName"),
					GetAssetDisplayName(MakeAssetData(MoveTemp(Tags))),
					FString(TEXT("Porch Light")));
			});

			It(TEXT("falls back to the primary asset display name"), [this]
			{
				FAssetDataTagMap Tags;
				Tags.Add(FPrimaryAssetId::PrimaryAssetDisplayNameTag, TEXT("Primary Name"));

				TestEqual(
					TEXT("DisplayName"),
					GetAssetDisplayName(MakeAssetData(MoveTemp(Tags))),
					FString(TEXT("Primary Name")));
			});

			It(TEXT("falls back to the asset name when the asset carries no naming tag"), [this]
			{
				TestEqual(
					TEXT("DisplayName"),
					GetAssetDisplayName(MakeAssetData(FAssetDataTagMap())),
					FString(TEXT("Widget")));
			});

			It(TEXT("names a package the asset registry does not know by its short name"), [this]
			{
				const TOptional<FPendingFileMetadata> File =
					MakePendingFileForPackage(ContentPackageName);

				if (!TestTrue(TEXT("Reported"), File.IsSet()))
				{
					return;
				}
				TestEqual(TEXT("DisplayName"), File->DisplayName, FString(TEXT("Widget")));
			});

			It(TEXT("names a Blueprint package after the Blueprint, not its generated class"), [this]
			{
				const FAssetData Assets[] = {
					MakeAssetIn(
						BlueprintPackageName, TEXT("BP_UndoTest"),
						TEXT("/Script/Engine"), TEXT("Blueprint")),
					MakeAssetIn(
						BlueprintPackageName, TEXT("BP_UndoTest_C"),
						TEXT("/Script/Engine"), TEXT("BlueprintGeneratedClass")),
				};

				TestEqual(
					TEXT("DisplayName"),
					GetPackageDisplayName(BlueprintPackageName, Assets),
					FString(TEXT("BP_UndoTest")));
			});

			It(TEXT("picks the main asset whatever order the registry returns"), [this]
			{
				const FAssetData Assets[] = {
					MakeAssetIn(
						BlueprintPackageName, TEXT("BP_UndoTest_C"),
						TEXT("/Script/Engine"), TEXT("BlueprintGeneratedClass")),
					MakeAssetIn(
						BlueprintPackageName, TEXT("BP_UndoTest"),
						TEXT("/Script/Engine"), TEXT("Blueprint")),
				};

				TestEqual(
					TEXT("DisplayName"),
					GetPackageDisplayName(BlueprintPackageName, Assets),
					FString(TEXT("BP_UndoTest")));
			});

			It(TEXT("skips a redirector when picking the naming asset"), [this]
			{
				const FAssetData Assets[] = {
					MakeAssetIn(
						BlueprintPackageName, TEXT("BP_UndoTest"),
						TEXT("/Script/CoreUObject"), TEXT("ObjectRedirector")),
					MakeAssetIn(
						BlueprintPackageName, TEXT("SomethingElse"),
						TEXT("/Script/Engine"), TEXT("Blueprint")),
				};

				TestEqual(
					TEXT("DisplayName"),
					GetPackageDisplayName(BlueprintPackageName, Assets),
					FString(TEXT("SomethingElse")));
			});

			It(TEXT("names an external actor package by its actor label"), [this]
			{
				// The package is named for a hash of the actor GUID, so no asset
				// in it is the package's main asset; the actor is still the only
				// thing worth naming the row after.
				static constexpr const TCHAR* ExternalActorPackage =
					TEXT("/Game/PendingFileSpec/__ExternalActors__/TestLevel/A5/Q9EU8F6S5HBBJOH8MOTZ");
				FAssetDataTagMap Tags;
				Tags.Add(FName(TEXT("ActorLabel")), TEXT("Porch Light"));
				const FAssetData Assets[] = {
					MakeAssetIn(
						ExternalActorPackage, TEXT("PointLight_1"),
						TEXT("/Script/Engine"), TEXT("Actor"), MoveTemp(Tags)),
				};

				TestEqual(
					TEXT("DisplayName"),
					GetPackageDisplayName(ExternalActorPackage, Assets),
					FString(TEXT("Porch Light")));
			});

			It(TEXT("names a package holding no assets by its short name"), [this]
			{
				TestEqual(
					TEXT("DisplayName"),
					GetPackageDisplayName(BlueprintPackageName, TConstArrayView<FAssetData>()),
					FString(TEXT("BP_UndoTest")));
			});

			It(TEXT("names a package without a file extension"), [this]
			{
				// The defect this replaced put the clean filename in the row, so
				// an external actor read "Q9EU8F6S5HBBJOH8MOTZ.uasset". Nothing
				// here is in the registry, so the name degrades to the package's
				// short name - still a hash for an external actor, but never a
				// filename. The registry-backed case is covered above, by "names
				// an external actor package by its actor label".
				const TOptional<FPendingFileMetadata> File = MakePendingFileForPackage(
					TEXT("/Game/PendingFileSpec/__ExternalActors__/TestLevel/A5/Q9EU8F6S5HBBJOH8MOTZ"));

				if (!TestTrue(TEXT("Reported"), File.IsSet()))
				{
					return;
				}
				TestFalse(
					TEXT("DisplayNameHasExtension"), File->DisplayName.EndsWith(TEXT(".uasset")));
			});
		});

		Describe(TEXT("status"), [this]
		{
			It(TEXT("reports a package that is not on disk as added"), [this]
			{
				const TOptional<FPendingFileMetadata> File =
					MakePendingFileForPackage(ContentPackageName);

				if (!TestTrue(TEXT("Reported"), File.IsSet()))
				{
					return;
				}
				TestEqual(TEXT("Status"), File->Status, EPendingFileStatus::Added);
			});

			It(TEXT("honors a caller-supplied status over on-disk existence"), [this]
			{
				// The case this exists for is the opposite one - a package the
				// agent created that has already been saved, and so looks
				// modified - but only the caller-wins rule is testable without
				// writing a package to disk.
				const TOptional<FPendingFileMetadata> File = MakePendingFileForPackage(
					ContentPackageName, EPendingFileStatus::Modified);

				if (!TestTrue(TEXT("Reported"), File.IsSet()))
				{
					return;
				}
				TestEqual(TEXT("Status"), File->Status, EPendingFileStatus::Modified);
			});

			It(TEXT("still filters a package the caller claims to know the status of"), [this]
			{
				TestFalse(
					TEXT("TransientReported"),
					MakePendingFileForPackage(
						TEXT("/Engine/Transient"), EPendingFileStatus::Added).IsSet());
			});
		});

		Describe(TEXT("file paths"), [this]
		{
			It(TEXT("names a file that is not a content package by its filename"), [this]
			{
				const TOptional<FPendingFileMetadata> File = MakePendingFileForFile(
					TEXT("C:/Project/Config/DefaultEngine.ini"), EPendingFileStatus::Modified);

				if (!TestTrue(TEXT("Reported"), File.IsSet()))
				{
					return;
				}
				TestEqual(
					TEXT("DisplayName"), File->DisplayName, FString(TEXT("DefaultEngine.ini")));
				TestEqual(
					TEXT("Status"), File->Status, EPendingFileStatus::Modified);
			});

			It(TEXT("keeps the status it was given"), [this]
			{
				const TOptional<FPendingFileMetadata> File = MakePendingFileForFile(
					TEXT("C:/Project/Config/DefaultEngine.ini"), EPendingFileStatus::Removed);

				if (!TestTrue(TEXT("Reported"), File.IsSet()))
				{
					return;
				}
				TestEqual(TEXT("Status"), File->Status, EPendingFileStatus::Removed);
			});

			It(TEXT("names a file that is a content package after that package"), [this]
			{
				FString ContentFilename;
				if (!TestTrue(
						TEXT("ContentPathResolved"),
						FPackageName::TryConvertLongPackageNameToFilename(
							ContentPackageName, ContentFilename,
							FPackageName::GetAssetPackageExtension())))
				{
					return;
				}

				const TOptional<FPendingFileMetadata> File =
					MakePendingFileForFile(ContentFilename, EPendingFileStatus::Modified);

				// Named for the package, not the file: no extension, and the
				// registry ladder would have supplied a label had it known one.
				if (!TestTrue(TEXT("Reported"), File.IsSet()))
				{
					return;
				}
				TestEqual(TEXT("DisplayName"), File->DisplayName, FString(TEXT("Widget")));
			});

			It(TEXT("hides a file that resolves to a filtered package"), [this]
			{
				FString TransientFilename;
				if (!TestTrue(
						TEXT("TransientPathResolved"),
						FPackageName::TryConvertLongPackageNameToFilename(
							TEXT("/Engine/Transient"), TransientFilename,
							FPackageName::GetAssetPackageExtension())))
				{
					return;
				}

				TestFalse(
					TEXT("TransientReported"),
					MakePendingFileForFile(
						TransientFilename, EPendingFileStatus::Added).IsSet());
			});
		});
	}
}

#endif
