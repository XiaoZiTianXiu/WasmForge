// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/Skeleton.h"
#include "AssetExportTask.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "Exporters/Exporter.h"
#include "ImportTestHelpers.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "ReferenceSkeleton.h"
#include "SkeletalMeshEditorSubsystem.h"
#include "SkeletalMeshToolset.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkeletalMeshToolsetTest
{
	constexpr const TCHAR* DefaultMeshPath = TEXT("/Engine/EditorMeshes/SkeletalMesh/DefaultSkeletalMesh");

	USkeletalMesh* LoadDefaultMesh()
	{
		return Cast<USkeletalMesh>(StaticLoadObject(USkeletalMesh::StaticClass(), nullptr, DefaultMeshPath));
	}

	// Returns the SkeletalMesh among a completed import's assets, or null.
	USkeletalMesh* FindSkeletalMesh(const UAsyncImportResult* Result)
	{
		for (const TObjectPtr<UObject>& Object : Result->Value)
		{
			if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Object))
			{
				return Mesh;
			}
		}
		return nullptr;
	}

	// Writes a minimal, invalid Wavefront OBJ (a lone vertex, no faces or skinning data) to disk
	// and returns its path -- enough to exercise ImportFile's failure path without a real rig.
	FString WriteInvalidObjFile()
	{
		const FString Path = FPaths::CreateTempFilename(
			*FPaths::ProjectIntermediateDir(), TEXT("SkeletalMeshToolsetSpec-"), TEXT(".obj"));
		FFileHelper::SaveStringToFile(TEXT("v 0.0 0.0 0.0\n"), *Path);
		return Path;
	}

	class FSkeletalMeshAssetSandbox : public FTestAssetSandbox
	{
	public:
		FSkeletalMeshAssetSandbox() : FTestAssetSandbox(TEXT("SkeletalMeshToolsetSpecTemp")) {}

		/** Duplicates the engine default skeletal mesh into the sandbox, tracked for cleanup. */
		USkeletalMesh* CreateMeshCopy()
		{
			UEditorAssetSubsystem* Eas = GetEas();
			check(Eas);
			const FString DestPath = Folder() / UniqueName(TEXT("SkeletalMesh"));
			USkeletalMesh* Mesh = Cast<USkeletalMesh>(Eas->DuplicateAsset(DefaultMeshPath, DestPath));
			return Mesh;
		}

		/**
		 * Duplicates the mesh and its skeleton (so bone edits never touch the shared engine
		 * asset), then adds ChainNames as a linear chain of new bones parented under the
		 * existing root. OutRootName receives the pre-existing root bone's name.
		 */
		USkeletalMesh* CreateMeshWithBoneChain(const TArray<FName>& ChainNames, FName& OutRootName)
		{
			USkeletalMesh* Mesh = CreateMeshCopy();
			USkeleton* OriginalSkeleton = Mesh->GetSkeleton();
			check(OriginalSkeleton);

			UEditorAssetSubsystem* Eas = GetEas();
			check(Eas);
			const FString SkeletonDestPath = Folder() / UniqueName(TEXT("Skeleton"));
			USkeleton* NewSkeleton = Cast<USkeleton>(
				Eas->DuplicateAsset(OriginalSkeleton->GetPathName(), SkeletonDestPath));
			Mesh->SetSkeleton(NewSkeleton);

			OutRootName = Mesh->GetRefSkeleton().GetRawRefBoneNames()[0];

			// Add the chain to both the Skeleton asset's reference skeleton (what GetBoneNames /
			// GetSkeleton read) and the mesh's own reference skeleton (what
			// USkeletalMeshEditorSubsystem::GetBoneParent / GetBoneChildren read), so the two
			// stay consistent -- mirroring what a real reimport/retarget does.
			FName ParentName = OutRootName;
			{
				FReferenceSkeletonModifier SkeletonModifier(NewSkeleton);
				FReferenceSkeletonModifier MeshModifier(Mesh->GetRefSkeleton(), NewSkeleton);
				for (const FName& ChainName : ChainNames)
				{
					const int32 SkeletonParentIndex = SkeletonModifier.FindBoneIndex(ParentName);
					SkeletonModifier.Add(
						FMeshBoneInfo(ChainName, ChainName.ToString(), SkeletonParentIndex), FTransform::Identity);

					const int32 MeshParentIndex = MeshModifier.FindBoneIndex(ParentName);
					MeshModifier.Add(
						FMeshBoneInfo(ChainName, ChainName.ToString(), MeshParentIndex), FTransform::Identity);

					ParentName = ChainName;
				}
			}
			return Mesh;
		}

		/** Starts importing a file from disk under a name unique to this sandbox. */
		UAsyncImportResult* ImportFile(const FString& SourceFile)
		{
			return USkeletalMeshToolset::ImportFile(Folder(), UniqueName(TEXT("Imported")), SourceFile);
		}

		/**
		 * Duplicates the mesh and clears its assigned Skeleton, for exercising the "no skeleton
		 * assigned" error path through GetBoneParent/GetBoneChildren/AddSocket.
		 */
		USkeletalMesh* CreateMeshWithNoSkeleton()
		{
			USkeletalMesh* Mesh = CreateMeshCopy();
			Mesh->SetSkeleton(nullptr);
			return Mesh;
		}

	private:
		static UEditorAssetSubsystem* GetEas()
		{
			return GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
		}
	};
}

BEGIN_DEFINE_SPEC(FSkeletalMeshToolsetSpec, "AIAssistant.Toolsets.EditorToolset.SkeletalMeshToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// Imports SourceFile via Sandbox, waits for the import to complete (ImportFile is async), then
	// runs Body with the completed result.
	void ImportFileThen(const FString& SourceFile, TFunction<void(UAsyncImportResult* Result)> Body)
	{
		TStrongObjectPtr<UAsyncImportResult> StrongResult(Sandbox->ImportFile(SourceFile));
		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult, Body]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false;
				}
				Body(StrongResult.Get());
				return true;
			}));
	}

	// Waits for an import from any ImportFile call to complete, then runs Body with the completed
	// result. Body may start and wait on further imports.
	void WaitForImportThen(UAsyncImportResult* Result, TFunction<void(UAsyncImportResult* Result)> Body)
	{
		TStrongObjectPtr<UAsyncImportResult> StrongResult(Result);
		AddCommand(new FFunctionLatentCommand(
			[StrongResult, Body]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false;
				}
				Body(StrongResult.Get());
				return true;
			}));
	}

	// Returns an FBX of the engine's default skeletal mesh, exported on first use. Exporting one
	// at runtime gives the import tests a real skinned mesh without a checked-in binary fixture.
	const FString& GetFbxPath()
	{
		if (FbxPath.IsEmpty())
		{
			UAssetExportTask* Task = NewObject<UAssetExportTask>();
			Task->Object = SkeletalMeshToolsetTest::LoadDefaultMesh();
			Task->Filename = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SkeletalMeshToolsetSpec-"), TEXT(".fbx"));
			Task->bAutomated = true;
			Task->bPrompt = false;
			Task->bReplaceIdentical = true;
			if (UExporter::RunAssetExportTask(Task))
			{
				FbxPath = Task->Filename;
			}
		}
		return FbxPath;
	}

	// Imports GetFbxPath() into the sandbox folder as AssetName with the given flags.
	UAsyncImportResult* ImportFbx(const FString& AssetName, bool bReplaceExisting, bool bSave)
	{
		return USkeletalMeshToolset::ImportFile(Sandbox->Folder(), AssetName, GetFbxPath(), /*Skeleton=*/nullptr,
			/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bImportAnimations=*/false,
			/*bCreatePhysicsAsset=*/false, bReplaceExisting, bSave);
	}

	FString FbxPath;

	// One sandbox for the whole run, so mesh deletion batches at AfterAll instead of costing a
	// UTransBuffer::Reset per test.
	TUniquePtr<SkeletalMeshToolsetTest::FSkeletalMeshAssetSandbox> Sandbox;

END_DEFINE_SPEC(FSkeletalMeshToolsetSpec)

void FSkeletalMeshToolsetSpec::Define()
{
	using namespace SkeletalMeshToolsetTest;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FSkeletalMeshAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("ImportFile"), [this]()
	{
		It(TEXT("raises when the source content cannot produce a skeletal mesh"), [this]()
		{
			const FString Path = WriteInvalidObjFile();
			ImportFileThen(Path, [this](UAsyncImportResult* Result)
			{
				TestTrue(TEXT("Invalid content raises"), !Result->Error.IsEmpty());
			});
		});

		It(TEXT("produces a SkeletalMesh from an FBX"), [this]()
		{
			WaitForImportThen(ImportFbx(FTestAssetSandbox::UniqueName(TEXT("Imported")), /*bReplaceExisting=*/false, /*bSave=*/false),
				[this](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("No error"), Result->Error.IsEmpty());
					TestNotNull(TEXT("Is a SkeletalMesh"), FindSkeletalMesh(Result));
				});
		});

		It(TEXT("rejects file extensions Interchange cannot import as meshes"), [this]()
		{
			WaitForImportThen(USkeletalMeshToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Bad")),
				UE::EditorToolset::Testing::WriteTempFile(TEXT("SkeletalMeshToolsetSpecBad-"), TEXT(".txt"), TEXT("hello"))),
				[this](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Unsupported extension raises"), Result->Error.Contains(TEXT("does not support")));
				});
		});

		It(TEXT("raises for a source file that does not exist"), [this]()
		{
			WaitForImportThen(USkeletalMeshToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Missing")),
				FPaths::ProjectIntermediateDir() / TEXT("SkeletalMeshToolsetSpecDoesNotExist.fbx")),
				[this](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Missing source raises"), Result->Error.Contains(TEXT("not found")));
				});
		});

		It(TEXT("fails on an existing name unless bReplaceExisting is set, and replaces in place"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Replace"));
			WaitForImportThen(ImportFbx(AssetName, /*bReplaceExisting=*/false, /*bSave=*/false),
				[this, AssetName](UAsyncImportResult* First)
				{
					USkeletalMesh* Original = FindSkeletalMesh(First);
					if (!TestNotNull(TEXT("First import succeeds"), Original))
					{
						return;
					}

					WaitForImportThen(ImportFbx(AssetName, /*bReplaceExisting=*/false, /*bSave=*/false),
						[this, AssetName, Original](UAsyncImportResult* Blocked)
						{
							TestTrue(TEXT("Second import without the flag fails"), Blocked->Error.Contains(TEXT("already exists")));
							TestTrue(TEXT("Error names the flag"), Blocked->Error.Contains(TEXT("bReplaceExisting")));

							WaitForImportThen(ImportFbx(AssetName, /*bReplaceExisting=*/true, /*bSave=*/false),
								[this, Original](UAsyncImportResult* Replaced)
								{
									TestTrue(TEXT("Import with the flag succeeds"), Replaced->Error.IsEmpty());
									TestTrue(TEXT("Same object, so references stay valid"), FindSkeletalMesh(Replaced) == Original);
								});
						});
				});
		});

		It(TEXT("refuses to replace an existing asset of another class"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Clash"));
			UObject* Blocker = UE::EditorToolset::Testing::CreateBlockingBlueprint(Sandbox->Folder(), AssetName);
			if (!TestNotNull(TEXT("Blocking Blueprint created"), Blocker))
			{
				return;
			}

			WaitForImportThen(ImportFbx(AssetName, /*bReplaceExisting=*/true, /*bSave=*/false),
				[this, Blocker](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Class clash raises"), Result->Error.Contains(TEXT("cannot replace")));
					TestTrue(TEXT("Blueprint is untouched"), IsValid(Blocker));
				});
		});

		It(TEXT("refuses to replace a StaticMesh"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Static"));
			UObject* StaticMesh = UE::ToolsetRegistry::GetEditorAssetSubsystem()->DuplicateAsset(
				TEXT("/Engine/BasicShapes/Cube"), Sandbox->Folder() / AssetName);
			if (!TestNotNull(TEXT("StaticMesh created"), StaticMesh))
			{
				return;
			}

			WaitForImportThen(ImportFbx(AssetName, /*bReplaceExisting=*/true, /*bSave=*/false),
				[this, StaticMesh](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Class clash raises"), Result->Error.Contains(TEXT("cannot replace")));
					TestTrue(TEXT("StaticMesh is untouched"), IsValid(StaticMesh) && StaticMesh->IsA<UStaticMesh>());
				});
		});

		It(TEXT("refuses to import over a folder of the same name"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Folder"));
			if (!TestTrue(TEXT("Blocking folder created"), UE::EditorToolset::Testing::CreateBlockingFolder(Sandbox->Folder(), AssetName)))
			{
				return;
			}

			WaitForImportThen(ImportFbx(AssetName, /*bReplaceExisting=*/true, /*bSave=*/false),
				[this](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Folder clash raises"), Result->Error.Contains(TEXT("already exists as a folder")));
				});
		});

		It(TEXT("leaves the asset unsaved by default and saves it when bSave is set"), [this]()
		{
			WaitForImportThen(ImportFbx(FTestAssetSandbox::UniqueName(TEXT("Unsaved")), /*bReplaceExisting=*/false, /*bSave=*/false),
				[this](UAsyncImportResult* Result)
				{
					USkeletalMesh* Unsaved = FindSkeletalMesh(Result);
					if (TestNotNull(TEXT("Unsaved import succeeds"), Unsaved))
					{
						TestTrue(TEXT("Left dirty"), Unsaved->GetPackage()->IsDirty());
					}
				});

			WaitForImportThen(ImportFbx(FTestAssetSandbox::UniqueName(TEXT("Saved")), /*bReplaceExisting=*/false, /*bSave=*/true),
				[this](UAsyncImportResult* Result)
				{
					USkeletalMesh* Saved = FindSkeletalMesh(Result);
					if (!TestNotNull(TEXT("Saved import succeeds"), Saved))
					{
						return;
					}
					// The import also creates the mesh's Skeleton, in its own package, which must be saved too.
					USkeleton* Skeleton = Saved->GetSkeleton();
					if (TestNotNull(TEXT("Has a Skeleton"), Skeleton))
					{
						TestTrue(TEXT("Skeleton is among the imported assets"), Result->Value.Contains(Skeleton));
					}
					for (const TObjectPtr<UObject>& Object : Result->Value)
					{
						TestFalse(FString::Printf(TEXT("%s is not dirty"), *Object->GetName()), Object->GetPackage()->IsDirty());
						TestTrue(FString::Printf(TEXT("%s is on disk"), *Object->GetName()),
							FPackageName::DoesPackageExist(Object->GetPackage()->GetName()));
					}
				});
		});

		It(TEXT("reports a failed save and leaves the import in memory"), [this]()
		{
			UE::EditorToolset::Testing::AddExpectedSaveFailureErrors(*this);
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("SaveFails"));
			WaitForImportThen(ImportFbx(AssetName, /*bReplaceExisting=*/false, /*bSave=*/true),
				[this, AssetName](UAsyncImportResult* First)
				{
					USkeletalMesh* Mesh = FindSkeletalMesh(First);
					if (!TestNotNull(TEXT("First import succeeds"), Mesh) || !TestTrue(TEXT("Package file made read-only"), UE::EditorToolset::Testing::SetPackageFileReadOnly(Mesh, true)))
					{
						return;
					}

					WaitForImportThen(ImportFbx(AssetName, /*bReplaceExisting=*/true, /*bSave=*/true),
						[this, Mesh](UAsyncImportResult* Second)
						{
							UE::EditorToolset::Testing::SetPackageFileReadOnly(Mesh, false);
							TestTrue(TEXT("Save failure raises"), Second->Error.Contains(TEXT("failed to save")));
							TestTrue(TEXT("Import is left unsaved in memory"), Mesh->GetPackage()->IsDirty());
						});
				});
		});
	});

	Describe(TEXT("GetLodCount"), [this]()
	{
		It(TEXT("returns at least one LOD for a skeletal mesh"), [this]()
		{
			USkeletalMesh* Mesh = LoadDefaultMesh();
			if (TestNotNull(TEXT("Default mesh loaded"), Mesh))
			{
				TestTrue(TEXT("At least one LOD"), USkeletalMeshToolset::GetLodCount(Mesh) >= 1);
			}
		});
	});

	Describe(TEXT("GetVertexCount"), [this]()
	{
		It(TEXT("returns a positive vertex count for LOD 0"), [this]()
		{
			USkeletalMesh* Mesh = LoadDefaultMesh();
			if (TestNotNull(TEXT("Default mesh loaded"), Mesh))
			{
				TestTrue(TEXT("Positive vertex count"), USkeletalMeshToolset::GetVertexCount(Mesh, 0) > 0);
			}
		});

		It(TEXT("raises for an out-of-range LOD index"), [this]()
		{
			USkeletalMesh* Mesh = LoadDefaultMesh();
			const FString Error = CaptureError([&]()
			{
				USkeletalMeshToolset::GetVertexCount(Mesh, 999);
			});
			TestTrue(TEXT("Out-of-range LOD raises"), Error.Contains(TEXT("out of range")));
		});
	});

	Describe(TEXT("GetSectionCount"), [this]()
	{
		It(TEXT("returns a positive section count for LOD 0"), [this]()
		{
			USkeletalMesh* Mesh = LoadDefaultMesh();
			if (TestNotNull(TEXT("Default mesh loaded"), Mesh))
			{
				TestTrue(TEXT("Positive section count"), USkeletalMeshToolset::GetSectionCount(Mesh, 0) > 0);
			}
		});
	});

	Describe(TEXT("GetBounds"), [this]()
	{
		It(TEXT("returns a valid bounding volume"), [this]()
		{
			USkeletalMesh* Mesh = LoadDefaultMesh();
			if (TestNotNull(TEXT("Default mesh loaded"), Mesh))
			{
				const FBoxSphereBounds Bounds = USkeletalMeshToolset::GetBounds(Mesh);
				TestTrue(TEXT("Positive sphere radius"), Bounds.SphereRadius > 0.0);
			}
		});
	});

	Describe(TEXT("GetSkeleton"), [this]()
	{
		It(TEXT("returns the skeleton bound to the mesh"), [this]()
		{
			USkeletalMesh* Mesh = LoadDefaultMesh();
			if (TestNotNull(TEXT("Default mesh loaded"), Mesh))
			{
				TestNotNull(TEXT("Skeleton returned"), USkeletalMeshToolset::GetSkeleton(Mesh));
			}
		});
	});

	Describe(TEXT("GetBoneNames / GetBoneParent / GetBoneChildren"), [this]()
	{
		It(TEXT("returns bone names in hierarchy order, root first"), [this]()
		{
			FName RootName;
			USkeletalMesh* Mesh = Sandbox->CreateMeshWithBoneChain({TEXT("TestBone1"), TEXT("TestBone2")}, RootName);
			const TArray<FString> BoneNames = USkeletalMeshToolset::GetBoneNames(Mesh);
			TestTrue(TEXT("Contains TestBone1"), BoneNames.Contains(TEXT("TestBone1")));
			TestTrue(TEXT("Contains TestBone2"), BoneNames.Contains(TEXT("TestBone2")));
			if (TestTrue(TEXT("Non-empty"), BoneNames.Num() > 0))
			{
				TestEqual(TEXT("Root first"), BoneNames[0], RootName.ToString());
			}
		});

		It(TEXT("returns the correct parent for chain bones and empty string for the root"), [this]()
		{
			FName RootName;
			USkeletalMesh* Mesh = Sandbox->CreateMeshWithBoneChain({TEXT("TestBone1"), TEXT("TestBone2")}, RootName);
			TestEqual(TEXT("TestBone1's parent is root"),
				USkeletalMeshToolset::GetBoneParent(Mesh, TEXT("TestBone1")), RootName.ToString());
			TestEqual(TEXT("TestBone2's parent is TestBone1"),
				USkeletalMeshToolset::GetBoneParent(Mesh, TEXT("TestBone2")), FString(TEXT("TestBone1")));
			TestEqual(TEXT("Root has no parent"),
				USkeletalMeshToolset::GetBoneParent(Mesh, RootName.ToString()), FString());
		});

		It(TEXT("returns direct children only, and an empty list for a leaf bone"), [this]()
		{
			FName RootName;
			USkeletalMesh* Mesh = Sandbox->CreateMeshWithBoneChain({TEXT("TestBone1"), TEXT("TestBone2")}, RootName);
			TestTrue(TEXT("Root's children include TestBone1"),
				USkeletalMeshToolset::GetBoneChildren(Mesh, RootName.ToString()).Contains(TEXT("TestBone1")));
			TestTrue(TEXT("TestBone1's children include TestBone2"),
				USkeletalMeshToolset::GetBoneChildren(Mesh, TEXT("TestBone1")).Contains(TEXT("TestBone2")));
			TestTrue(TEXT("Leaf bone has no children"),
				USkeletalMeshToolset::GetBoneChildren(Mesh, TEXT("TestBone2")).IsEmpty());
		});

		It(TEXT("raises for an unknown bone name"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			const FString Error = CaptureError([&]()
			{
				USkeletalMeshToolset::GetBoneParent(Mesh, TEXT("nonexistent_bone"));
			});
			TestTrue(TEXT("Unknown bone raises"), Error.Contains(TEXT("not found")));
		});

		It(TEXT("GetBoneParent raises only the real \"no skeleton\" error for a mesh with no assigned skeleton"),
			[this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshWithNoSkeleton();
			const FString Error = CaptureError([&]()
			{
				USkeletalMeshToolset::GetBoneParent(Mesh, TEXT("root"));
			});
			TestTrue(TEXT("Raises the missing-skeleton error"), Error.Contains(TEXT("has no skeleton assigned")));
			TestFalse(TEXT("Does not also raise the misleading bone-not-found error"),
				Error.Contains(TEXT("not found")));
		});

		It(TEXT("GetBoneChildren raises only the real \"no skeleton\" error for a mesh with no assigned skeleton"),
			[this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshWithNoSkeleton();
			const FString Error = CaptureError([&]()
			{
				USkeletalMeshToolset::GetBoneChildren(Mesh, TEXT("root"));
			});
			TestTrue(TEXT("Raises the missing-skeleton error"), Error.Contains(TEXT("has no skeleton assigned")));
			TestFalse(TEXT("Does not also raise the misleading bone-not-found error"),
				Error.Contains(TEXT("not found")));
		});
	});

	Describe(TEXT("GetMaterialSlots / GetMaterial / SetMaterial"), [this]()
	{
		It(TEXT("returns at least one material slot name"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				TestTrue(TEXT("At least one slot"), USkeletalMeshToolset::GetMaterialSlots(Mesh).Num() > 0);
			}
		});

		It(TEXT("assigns a material and reads it back"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const TArray<FString> Slots = USkeletalMeshToolset::GetMaterialSlots(Mesh);
			if (!TestTrue(TEXT("At least one slot"), Slots.Num() > 0))
			{
				return;
			}
			UMaterialInterface* Material = LoadObject<UMaterialInterface>(
				nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial"));
			if (!TestNotNull(TEXT("Material loaded"), Material))
			{
				return;
			}
			const bool bResult = USkeletalMeshToolset::SetMaterial(Mesh, Slots[0], Material);
			TestTrue(TEXT("Set succeeded"), bResult);
			TestEqual(TEXT("Material matches"), USkeletalMeshToolset::GetMaterial(Mesh, Slots[0]), Material);
		});

		It(TEXT("raises for an unknown slot name"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			const FString Error = CaptureError([&]()
			{
				USkeletalMeshToolset::GetMaterial(Mesh, TEXT("nonexistent_slot"));
			});
			TestTrue(TEXT("Unknown slot raises"), Error.Contains(TEXT("not found")));
		});
	});

	Describe(TEXT("GetPhysicsAsset / AssignPhysicsAsset"), [this]()
	{
		It(TEXT("raises when no physics asset is assigned"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			const FString Error = CaptureError([&]()
			{
				USkeletalMeshToolset::GetPhysicsAsset(Mesh);
			});
			TestTrue(TEXT("No physics asset raises"), Error.Contains(TEXT("no physics asset assigned")));
		});

		It(TEXT("creates, retrieves, and reassigns a physics asset"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			USkeletalMeshEditorSubsystem* Smes = GEditor->GetEditorSubsystem<USkeletalMeshEditorSubsystem>();
			if (!TestNotNull(TEXT("Subsystem available"), Smes))
			{
				return;
			}
			UPhysicsAsset* PhysicsAsset = Smes->CreatePhysicsAsset(Mesh, /*bSetToMesh=*/true);
			if (!TestNotNull(TEXT("Physics asset created"), PhysicsAsset))
			{
				return;
			}
			TestEqual(TEXT("Retrieved matches created"), USkeletalMeshToolset::GetPhysicsAsset(Mesh), PhysicsAsset);
			const bool bResult = USkeletalMeshToolset::AssignPhysicsAsset(Mesh, PhysicsAsset);
			TestTrue(TEXT("Reassignment succeeded"), bResult);
			TestEqual(TEXT("Still matches after reassignment"),
				USkeletalMeshToolset::GetPhysicsAsset(Mesh), PhysicsAsset);
		});
	});

	Describe(TEXT("GetMorphTargetNames"), [this]()
	{
		It(TEXT("returns no morph targets for the default mesh"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				TestEqual(TEXT("No morph targets"), USkeletalMeshToolset::GetMorphTargetNames(Mesh).Num(), 0);
			}
		});
	});

	Describe(TEXT("Sockets"), [this]()
	{
		It(TEXT("AddSocket creates a socket with the correct name and bone attachment"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const TArray<FString> BoneNames = USkeletalMeshToolset::GetBoneNames(Mesh);
			if (!TestTrue(TEXT("Has a bone"), BoneNames.Num() > 0))
			{
				return;
			}
			USkeletalMeshSocket* Socket = USkeletalMeshToolset::AddSocket(Mesh, TEXT("TestSocket"), BoneNames[0]);
			if (TestNotNull(TEXT("Socket created"), Socket))
			{
				TestEqual(TEXT("Socket name matches"), Socket->SocketName, FName(TEXT("TestSocket")));
				TestEqual(TEXT("Bone name matches"), Socket->BoneName, FName(*BoneNames[0]));
			}
		});

		It(TEXT("GetSocketNames reflects an added socket"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const TArray<FString> BoneNames = USkeletalMeshToolset::GetBoneNames(Mesh);
			USkeletalMeshToolset::AddSocket(Mesh, TEXT("TestSocket"), BoneNames[0]);
			TestTrue(TEXT("Socket name present"),
				USkeletalMeshToolset::GetSocketNames(Mesh).Contains(TEXT("TestSocket")));
		});

		It(TEXT("GetSocketBone returns the attached bone"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const TArray<FString> BoneNames = USkeletalMeshToolset::GetBoneNames(Mesh);
			USkeletalMeshToolset::AddSocket(Mesh, TEXT("TestSocket"), BoneNames[0]);
			TestEqual(TEXT("Socket bone matches"),
				USkeletalMeshToolset::GetSocketBone(Mesh, TEXT("TestSocket")), BoneNames[0]);
		});

		It(TEXT("SetSocketTransform modifies the socket's local transform"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const TArray<FString> BoneNames = USkeletalMeshToolset::GetBoneNames(Mesh);
			USkeletalMeshToolset::AddSocket(Mesh, TEXT("TestSocket"), BoneNames[0]);

			FTransform NewTransform = FTransform::Identity;
			NewTransform.SetTranslation(FVector(10.0, 20.0, 30.0));
			USkeletalMeshToolset::SetSocketTransform(Mesh, TEXT("TestSocket"), NewTransform.GetTranslation(), {}, {});

			const FTransform Updated = USkeletalMeshToolset::GetSocketTransform(Mesh, TEXT("TestSocket"));
			TestEqual(TEXT("Translation X"), Updated.GetTranslation().X, 10.0);
			TestEqual(TEXT("Translation Y"), Updated.GetTranslation().Y, 20.0);
			TestEqual(TEXT("Translation Z"), Updated.GetTranslation().Z, 30.0);

			// A rotation-only update keeps the translation.
			USkeletalMeshToolset::SetSocketTransform(Mesh, TEXT("TestSocket"), {}, FRotator(0.0, 90.0, 0.0), {});
			const FTransform Rotated = USkeletalMeshToolset::GetSocketTransform(Mesh, TEXT("TestSocket"));
			TestEqual(TEXT("Translation kept"), Rotated.GetTranslation(), FVector(10.0, 20.0, 30.0));
			TestTrue(TEXT("Rotation set"), Rotated.Rotator().Equals(FRotator(0.0, 90.0, 0.0), UE_KINDA_SMALL_NUMBER));
		});

		It(TEXT("RenameSocket changes the socket's name"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const TArray<FString> BoneNames = USkeletalMeshToolset::GetBoneNames(Mesh);
			USkeletalMeshToolset::AddSocket(Mesh, TEXT("TestSocket"), BoneNames[0]);

			const bool bResult = USkeletalMeshToolset::RenameSocket(Mesh, TEXT("TestSocket"), TEXT("RenamedSocket"));
			TestTrue(TEXT("Rename succeeded"), bResult);
			const TArray<FString> Names = USkeletalMeshToolset::GetSocketNames(Mesh);
			TestTrue(TEXT("New name present"), Names.Contains(TEXT("RenamedSocket")));
			TestFalse(TEXT("Old name absent"), Names.Contains(TEXT("TestSocket")));
		});

		It(TEXT("RemoveSocket deletes the socket"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const TArray<FString> BoneNames = USkeletalMeshToolset::GetBoneNames(Mesh);
			USkeletalMeshToolset::AddSocket(Mesh, TEXT("TestSocket"), BoneNames[0]);

			const bool bResult = USkeletalMeshToolset::RemoveSocket(Mesh, TEXT("TestSocket"));
			TestTrue(TEXT("Removal succeeded"), bResult);
			TestFalse(TEXT("Socket gone"),
				USkeletalMeshToolset::GetSocketNames(Mesh).Contains(TEXT("TestSocket")));
		});

		It(TEXT("raises for a nonexistent socket name"), [this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshCopy();
			const FString Error = CaptureError([&]()
			{
				USkeletalMeshToolset::GetSocketBone(Mesh, TEXT("nonexistent_socket"));
			});
			TestTrue(TEXT("Unknown socket raises"), Error.Contains(TEXT("not found")));
		});

		It(TEXT("AddSocket raises only the real \"no skeleton\" error for a mesh with no assigned skeleton"),
			[this]()
		{
			USkeletalMesh* Mesh = Sandbox->CreateMeshWithNoSkeleton();
			const FString Error = CaptureError([&]()
			{
				USkeletalMeshToolset::AddSocket(Mesh, TEXT("TestSocket"), TEXT("root"));
			});
			TestTrue(TEXT("Raises the missing-skeleton error"), Error.Contains(TEXT("has no skeleton assigned")));
			TestFalse(TEXT("Does not also raise the misleading bone-not-found error"),
				Error.Contains(TEXT("not found")));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
