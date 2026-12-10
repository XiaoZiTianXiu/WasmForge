// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BodySetupEnums.h"
#include "Containers/StringConv.h"
#include "DistanceFieldAtlas.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "ImportTestHelpers.h"
#include "Materials/MaterialInterface.h"
#include "MeshCardBuild.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PerQualityLevelProperties.h"
#include "PhysicsEngine/BodySetup.h"
#include "Rendering/NaniteResources.h"
#include "StaticMeshEditorSubsystem.h"
#include "StaticMeshCompiler.h"
#include "StaticMeshToolset.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace StaticMeshToolsetTest
{
	constexpr const TCHAR* CubePath = TEXT("/Engine/BasicShapes/Cube");

	UStaticMesh* LoadCube()
	{
		return Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, CubePath));
	}

	// Drops a mesh copy's source models, as for an asset whose source data is not resident. Its build, distance field and
	// card representation read the source models on worker threads, so they must finish first.
	void EmptySourceModels(UStaticMesh* Mesh)
	{
		FStaticMeshCompilingManager::Get().FinishCompilation({Mesh});
		if (GDistanceFieldAsyncQueue)
		{
			GDistanceFieldAsyncQueue->BlockUntilBuildComplete(Mesh, /*bWarnIfBlocked=*/false);
		}
		if (GCardRepresentationAsyncQueue)
		{
			GCardRepresentationAsyncQueue->BlockUntilBuildComplete(Mesh, /*bWarnIfBlocked=*/false);
		}
		Mesh->SetNumSourceModels(0);
	}

	// Returns the StaticMesh among a completed import's assets, which come in no particular
	// order, or null.
	UStaticMesh* FindStaticMesh(const UAsyncImportResult* Result)
	{
		for (const TObjectPtr<UObject>& Object : Result->Value)
		{
			if (UStaticMesh* Mesh = Cast<UStaticMesh>(Object))
			{
				return Mesh;
			}
		}
		return nullptr;
	}

	void AppendUInt32(TArray<uint8>& Bytes, uint32 Value)
	{
		Bytes.Add(static_cast<uint8>(Value & 0xFF));
		Bytes.Add(static_cast<uint8>((Value >> 8) & 0xFF));
		Bytes.Add(static_cast<uint8>((Value >> 16) & 0xFF));
		Bytes.Add(static_cast<uint8>((Value >> 24) & 0xFF));
	}

	void AppendFloat(TArray<uint8>& Bytes, float Value)
	{
		uint32 Bits = 0;
		FMemory::Memcpy(&Bits, &Value, sizeof(float));
		AppendUInt32(Bytes, Bits);
	}

	// Writes a minimal single-triangle Wavefront OBJ to disk and returns its path.
	FString WriteObjFile()
	{
		const FString Path = FPaths::CreateTempFilename(
			*FPaths::ProjectIntermediateDir(), TEXT("StaticMeshToolsetSpec-"), TEXT(".obj"));
		// Faces carry UVs: Interchange's OBJ translator ensures on a face without them.
		const FString Content = TEXT("v 0.0 0.0 0.0\nv 1.0 0.0 0.0\nv 0.0 1.0 0.0\nvt 0.0 0.0\nvt 1.0 0.0\nvt 0.0 1.0\nf 1/1 2/2 3/3\n");
		FFileHelper::SaveStringToFile(Content, *Path);
		return Path;
	}

	// Writes a Wavefront OBJ of a one-unit cube to disk and returns its path. It has a closed volume,
	// so the pipeline can generate collision for it.
	FString WriteCubeObjFile()
	{
		const FString Path = FPaths::CreateTempFilename(
			*FPaths::ProjectIntermediateDir(), TEXT("StaticMeshToolsetSpec-"), TEXT(".obj"));
		const FString Content = TEXT(
			"v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nv 0 0 1\nv 1 0 1\nv 1 1 1\nv 0 1 1\n"
			"vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
			"f 1/1 4/4 3/3 2/2\nf 5/1 6/2 7/3 8/4\nf 1/1 2/2 6/3 5/4\n"
			"f 3/1 4/2 8/3 7/4\nf 1/1 5/2 8/3 4/4\nf 2/1 3/2 7/3 6/4\n");
		FFileHelper::SaveStringToFile(Content, *Path);
		return Path;
	}

	// Writes a Wavefront OBJ with two single-triangle objects to disk and returns its path.
	FString WriteTwoObjectObjFile()
	{
		const FString Path = FPaths::CreateTempFilename(
			*FPaths::ProjectIntermediateDir(), TEXT("StaticMeshToolsetSpec-"), TEXT(".obj"));
		const FString Content = TEXT(
			"v 0.0 0.0 0.0\nv 1.0 0.0 0.0\nv 0.0 1.0 0.0\nv 2.0 0.0 0.0\nv 3.0 0.0 0.0\nv 2.0 1.0 0.0\n"
			"vt 0.0 0.0\nvt 1.0 0.0\nvt 0.0 1.0\n"
			"o First\nf 1/1 2/2 3/3\n"
			"o Second\nf 4/1 5/2 6/3\n");
		FFileHelper::SaveStringToFile(Content, *Path);
		return Path;
	}

	// Writes a minimal single-triangle binary glTF (.glb) to disk and returns its path. glTF's
	// default pipeline places assets in subfolders, unlike OBJ's.
	FString WriteGlbFile()
	{
		TArray<uint8> Verts;
		const float Coords[9] = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
		for (float Coord : Coords)
		{
			AppendFloat(Verts, Coord);
		}

		const FString JsonStr = FString::Printf(TEXT(
			"{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],")
			TEXT("\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"mode\":4}]}],")
			TEXT("\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",")
			TEXT("\"min\":[0.0,0.0,0.0],\"max\":[1.0,1.0,0.0]}],")
			TEXT("\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%d,\"target\":34962}],")
			TEXT("\"buffers\":[{\"byteLength\":%d}]}"),
			Verts.Num(), Verts.Num());

		FTCHARToUTF8 Utf8(*JsonStr);
		TArray<uint8> JsonChunk;
		JsonChunk.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		while (JsonChunk.Num() % 4 != 0)
		{
			JsonChunk.Add(' ');
		}

		TArray<uint8> BinChunk = Verts;
		while (BinChunk.Num() % 4 != 0)
		{
			BinChunk.Add(0);
		}

		const uint32 Total = 12 + 8 + JsonChunk.Num() + 8 + BinChunk.Num();

		TArray<uint8> Glb;
		Glb.Append(reinterpret_cast<const uint8*>("glTF"), 4);
		AppendUInt32(Glb, 2);
		AppendUInt32(Glb, Total);
		AppendUInt32(Glb, JsonChunk.Num());
		Glb.Append(reinterpret_cast<const uint8*>("JSON"), 4);
		Glb.Append(JsonChunk);
		AppendUInt32(Glb, BinChunk.Num());
		Glb.Append(reinterpret_cast<const uint8*>("BIN"), 3);
		Glb.Add(0);
		Glb.Append(BinChunk);

		const FString Path = FPaths::CreateTempFilename(
			*FPaths::ProjectIntermediateDir(), TEXT("StaticMeshToolsetSpec-"), TEXT(".glb"));
		FFileHelper::SaveArrayToFile(Glb, *Path);
		return Path;
	}

	class FStaticMeshAssetSandbox : public FTestAssetSandbox
	{
	public:
		FStaticMeshAssetSandbox() : FTestAssetSandbox(TEXT("StaticMeshToolsetSpecTemp")) {}

		/** Duplicates the engine Cube mesh into the sandbox, tracked for cleanup. */
		UStaticMesh* CreateMeshCopy()
		{
			UEditorAssetSubsystem* Eas = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
			check(Eas);
			const FString DestPath = Folder() / UniqueName(TEXT("Cube"));
			UStaticMesh* Mesh = Cast<UStaticMesh>(Eas->DuplicateAsset(CubePath, DestPath));
			return Mesh;
		}

		/** Starts importing a file from disk under a name unique to this sandbox. */
		UAsyncImportResult* ImportFile(
			const FString& SourceFile, bool bImportMaterials = false, bool bImportTextures = false,
			bool bCombineMeshes = true)
		{
			return UStaticMeshToolset::ImportFile(
				Folder(), UniqueName(TEXT("Imported")), SourceFile, bImportMaterials, bImportTextures,
				bCombineMeshes);
		}
	};
}

BEGIN_DEFINE_SPEC(FStaticMeshToolsetSpec, "AIAssistant.Toolsets.EditorToolset.StaticMeshToolset",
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
	// runs Body with the resulting imported objects (empty on failure) and the completed result.
	void ImportFileThen(
		const FString& SourceFile, TFunction<void(const TArray<UObject*>& Imported, UAsyncImportResult* Result)> Body,
		bool bImportMaterials = false, bool bImportTextures = false, bool bCombineMeshes = true)
	{
		TStrongObjectPtr<UAsyncImportResult> StrongResult(
			Sandbox->ImportFile(SourceFile, bImportMaterials, bImportTextures, bCombineMeshes));
		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult, Body]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false;
				}
				TArray<UObject*> Imported;
				Imported.Reserve(StrongResult->Value.Num());
				for (const TObjectPtr<UObject>& Object : StrongResult->Value)
				{
					Imported.Add(Object);
				}
				Body(Imported, StrongResult.Get());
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

	// One sandbox for the whole run, so mesh deletion batches at AfterAll instead of costing a
	// UTransBuffer::Reset per test.
	TUniquePtr<StaticMeshToolsetTest::FStaticMeshAssetSandbox> Sandbox;

END_DEFINE_SPEC(FStaticMeshToolsetSpec)

void FStaticMeshToolsetSpec::Define()
{
	using namespace StaticMeshToolsetTest;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FStaticMeshAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("ImportFile"), [this]()
	{
		It(TEXT("produces a StaticMesh with the OBJ's triangle"), [this]()
		{
			const FString Path = WriteObjFile();
			ImportFileThen(Path, [this](const TArray<UObject*>& Imported, UAsyncImportResult*)
			{
				if (TestEqual(TEXT("One asset produced"), Imported.Num(), 1))
				{
					UStaticMesh* Mesh = Cast<UStaticMesh>(Imported[0]);
					if (TestNotNull(TEXT("Is a StaticMesh"), Mesh))
					{
						TestEqual(TEXT("Triangle count"), UStaticMeshToolset::GetTriangleCount(Mesh, 0), 1);
					}
				}
			});
		});

		It(TEXT("imports a glTF (.glb)"), [this]()
		{
			const FString Path = WriteGlbFile();
			ImportFileThen(Path, [this](const TArray<UObject*>& Imported, UAsyncImportResult*)
			{
				const bool bHasStaticMesh = Imported.ContainsByPredicate(
					[](const UObject* Obj) { return Obj && Obj->IsA(UStaticMesh::StaticClass()); });
				TestTrue(TEXT("Produces a StaticMesh via Interchange"), bHasStaticMesh);
			});
		});

		It(TEXT("rejects file extensions Interchange cannot import as meshes"), [this]()
		{
			const FString Path = FPaths::CreateTempFilename(
				*FPaths::ProjectIntermediateDir(), TEXT("StaticMeshToolsetSpecBad-"), TEXT(".txt"));
			FFileHelper::SaveStringToFile(TEXT("hello"), *Path);
			ImportFileThen(Path, [this](const TArray<UObject*>&, UAsyncImportResult* Result)
			{
				TestTrue(TEXT("Unsupported extension raises"), Result->Error.Contains(TEXT("does not support")));
			});
		});

		It(TEXT("scales the geometry by ImportUniformScale"), [this]()
		{
			const FString Path = WriteObjFile();
			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Unscaled")), Path),
				[this, Path](UAsyncImportResult* Unscaled)
				{
					UStaticMesh* Plain = FindStaticMesh(Unscaled);
					if (!TestNotNull(TEXT("Unscaled import succeeds"), Plain))
					{
						return;
					}
					const double PlainWidth = UStaticMeshToolset::GetBounds(Plain).GetSize().X;

					WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Scaled")), Path,
						/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true,
						/*bReplaceExisting=*/false, /*bSave=*/false, /*ImportUniformScale=*/2.0f),
						[this, PlainWidth](UAsyncImportResult* Scaled)
						{
							UStaticMesh* Mesh = FindStaticMesh(Scaled);
							if (TestNotNull(TEXT("Scaled import succeeds"), Mesh))
							{
								TestEqual(TEXT("Width doubles"), UStaticMeshToolset::GetBounds(Mesh).GetSize().X, PlainWidth * 2.0, 0.01);
							}
						});
				});
		});

		It(TEXT("rejects an ImportUniformScale that is not above zero"), [this]()
		{
			const FString Path = WriteObjFile();
			for (const float BadScale : {0.0f, -1.0f})
			{
				UAsyncImportResult* Result = UStaticMeshToolset::ImportFile(
					Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("BadScale")), Path,
					/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true,
					/*bReplaceExisting=*/false, /*bSave=*/false, BadScale);
				TestTrue(TEXT("Names the option"), Result->Error.Contains(TEXT("ImportUniformScale")));
			}
		});

		It(TEXT("applies bRecomputeNormals to the mesh's build settings"), [this]()
		{
			const FString Path = WriteObjFile();
			for (const bool bRecompute : {true, false})
			{
				WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Normals")), Path,
					/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true,
					/*bReplaceExisting=*/false, /*bSave=*/false, /*ImportUniformScale=*/1.0f, bRecompute),
					[this, bRecompute](UAsyncImportResult* Result)
					{
						UStaticMesh* Mesh = FindStaticMesh(Result);
						if (TestNotNull(TEXT("Import succeeds"), Mesh))
						{
							TestEqual(TEXT("Recompute normals follows the option"),
								Mesh->GetSourceModel(0).BuildSettings.bRecomputeNormals, bRecompute);
						}
					});
			}
		});

		It(TEXT("generates collision unless bImportCollision is false"), [this]()
		{
			const FString Path = WriteCubeObjFile();
			for (const bool bCollision : {true, false})
			{
				WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Collision")), Path,
					/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true,
					/*bReplaceExisting=*/false, /*bSave=*/false, /*ImportUniformScale=*/1.0f,
					/*bRecomputeNormals=*/true, bCollision),
					[this, bCollision](UAsyncImportResult* Result)
					{
						UStaticMesh* Mesh = FindStaticMesh(Result);
						if (TestNotNull(TEXT("Import succeeds"), Mesh))
						{
							const UBodySetup* BodySetup = Mesh->GetBodySetup();
							const int32 ShapeCount = BodySetup ? BodySetup->AggGeom.GetElementCount() : 0;
							TestEqual(TEXT("Has collision shapes only when asked"), ShapeCount > 0, bCollision);
						}
					});
			}
		});

		It(TEXT("raises for a source file that does not exist"), [this]()
		{
			ImportFileThen(FPaths::ProjectIntermediateDir() / TEXT("StaticMeshToolsetSpecDoesNotExist.obj"),
				[this](const TArray<UObject*>& Imported, UAsyncImportResult* Result)
				{
					TestEqual(TEXT("Nothing imported"), Imported.Num(), 0);
					TestTrue(TEXT("Missing source raises"), Result->Error.Contains(TEXT("not found")));
				});
		});

		It(TEXT("fails on an existing name unless bReplaceExisting is set, and replaces in place (OBJ)"), [this]()
		{
			const FString Path = WriteObjFile();
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Replace"));
			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path),
				[this, AssetName, Path](UAsyncImportResult* First)
				{
					UStaticMesh* Original = FindStaticMesh(First);
					if (!TestNotNull(TEXT("First import succeeds"), Original))
					{
						return;
					}

					WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path),
						[this, AssetName, Path, Original](UAsyncImportResult* Blocked)
						{
							TestTrue(TEXT("Second import without the flag fails"), Blocked->Error.Contains(TEXT("already exists")));
							TestTrue(TEXT("Error names the flag"), Blocked->Error.Contains(TEXT("bReplaceExisting")));

							WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path,
								/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true, /*bReplaceExisting=*/true),
								[this, Original](UAsyncImportResult* Replaced)
								{
									TestTrue(TEXT("Import with the flag succeeds"), Replaced->Error.IsEmpty());
									TestTrue(TEXT("Same object, so references stay valid"), FindStaticMesh(Replaced) == Original);
								});
						});
				});
		});

		// Without bCombineMeshes, each mesh in a multi-mesh file is named after its node rather than
		// AssetName, so the destination check passes and Interchange is what declines to overwrite.
		It(TEXT("names the meshes it skipped when a multi-mesh file is imported again without bReplaceExisting"), [this]()
		{
			AddExpectedErrorPlain(TEXT("There was nothing to import"), EAutomationExpectedErrorFlags::Contains, -1);

			const FString Path = WriteTwoObjectObjFile();
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("MultiMesh"));
			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path),
				[this, AssetName, Path](UAsyncImportResult* First)
				{
					TArray<FString> MeshNames;
					for (const TObjectPtr<UObject>& Object : First->Value)
					{
						if (Object && Object->IsA<UStaticMesh>())
						{
							MeshNames.Add(Object->GetName());
						}
					}
					if (!TestEqual(TEXT("First import produces one mesh per object"), MeshNames.Num(), 2))
					{
						return;
					}

					WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path),
						[this, MeshNames](UAsyncImportResult* Blocked)
						{
							TestNull(TEXT("Second import without the flag produces nothing"), FindStaticMesh(Blocked));
							TestTrue(TEXT("Error names the flag"), Blocked->Error.Contains(TEXT("bReplaceExisting")));
							for (const FString& MeshName : MeshNames)
							{
								TestTrue(FString::Printf(TEXT("Error names skipped mesh %s"), *MeshName), Blocked->Error.Contains(MeshName));
							}
						});
				});
		});

		It(TEXT("fails when part of a multi-mesh file fails to import, even though the rest succeeds"), [this]()
		{
			AddExpectedErrorPlain(TEXT("You cannot create an asset of class"), EAutomationExpectedErrorFlags::Contains, -1);

			const FString Path = WriteTwoObjectObjFile();
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Partial"));
			// Equal-length folder names, so Interchange, which shortens names that would make the
			// path too long, names the meshes the same in both.
			const FString LayoutFolder = Sandbox->Folder() / FTestAssetSandbox::UniqueName(TEXT("Layout"));
			const FString ClashFolder = Sandbox->Folder() / FTestAssetSandbox::UniqueName(TEXT("Clash_"));
			// Learn what the meshes are named, then block one of them with a Blueprint under a
			// second folder before importing there.
			WaitForImportThen(UStaticMeshToolset::ImportFile(LayoutFolder, AssetName, Path),
				[this, AssetName, Path, ClashFolder](UAsyncImportResult* First)
				{
					TArray<FString> MeshNames;
					for (const TObjectPtr<UObject>& Object : First->Value)
					{
						if (Object && Object->IsA<UStaticMesh>())
						{
							MeshNames.Add(Object->GetName());
						}
					}
					if (!TestEqual(TEXT("Layout import produces one mesh per object"), MeshNames.Num(), 2))
					{
						return;
					}
					if (!TestNotNull(TEXT("Blocking Blueprint created"),
						UE::EditorToolset::Testing::CreateBlockingBlueprint(ClashFolder, MeshNames[1])))
					{
						return;
					}

					WaitForImportThen(UStaticMeshToolset::ImportFile(ClashFolder, AssetName, Path,
						/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/false, /*bReplaceExisting=*/true),
						[this, ClashFolder, MeshNames](UAsyncImportResult* Partial)
						{
							TestTrue(TEXT("Error reports the failed mesh"), Partial->Error.Contains(TEXT("You cannot create an asset of class")));
							TestTrue(TEXT("Error says other assets were imported"), Partial->Error.Contains(TEXT("were imported but not saved")));
							TestTrue(TEXT("The other mesh was imported"),
								UE::ToolsetRegistry::GetEditorAssetSubsystem()->DoesAssetExist(ClashFolder / MeshNames[0]));
						});
				});
		});

		// glTF assets land where Interchange's pipeline puts them (by default per-file and per-type
		// subfolders), so Interchange, not ImportAsset, handles conflicts. Whether it logs its
		// refusals depends on context (it skips them under automation).
		It(TEXT("fails on an existing name unless bReplaceExisting is set, and replaces in place (glTF)"), [this]()
		{
			AddExpectedErrorPlain(TEXT("There was nothing to import"), EAutomationExpectedErrorFlags::Contains, -1);

			const FString Path = WriteGlbFile();
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("ReplaceGlb"));
			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path),
				[this, AssetName, Path](UAsyncImportResult* First)
				{
					UStaticMesh* Original = FindStaticMesh(First);
					if (!TestNotNull(TEXT("First import succeeds"), Original))
					{
						return;
					}

					WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path),
						[this, AssetName, Path, Original](UAsyncImportResult* Blocked)
						{
							TestNull(TEXT("Second import without the flag produces nothing"), FindStaticMesh(Blocked));
							TestTrue(TEXT("Error suggests the flag"), Blocked->Error.Contains(TEXT("bReplaceExisting")));
							TestTrue(TEXT("Original is untouched"), IsValid(Original));

							WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path,
								/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true, /*bReplaceExisting=*/true),
								[this, Original](UAsyncImportResult* Replaced)
								{
									TestTrue(TEXT("Import with the flag succeeds"), Replaced->Error.IsEmpty());
									TestTrue(TEXT("Same object, so references stay valid"), FindStaticMesh(Replaced) == Original);
								});
						});
				});
		});

		It(TEXT("is not blocked by an unrelated asset at FolderPath/AssetName, where glTF assets do not land"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Unrelated"));
			UObject* Unrelated = UE::EditorToolset::Testing::CreateBlockingBlueprint(Sandbox->Folder(), AssetName);
			if (!TestNotNull(TEXT("Unrelated Blueprint created"), Unrelated))
			{
				return;
			}

			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, WriteGlbFile()),
				[this, Unrelated](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Import succeeds"), Result->Error.IsEmpty());
					TestNotNull(TEXT("Produces a StaticMesh"), FindStaticMesh(Result));
					TestTrue(TEXT("Unrelated Blueprint is untouched"), IsValid(Unrelated) && Unrelated->IsA<UBlueprint>());
				});
		});

		It(TEXT("refuses to replace an asset of another class where a glTF asset would land"), [this]()
		{
			AddExpectedErrorPlain(TEXT("You cannot create an asset of class"), EAutomationExpectedErrorFlags::Contains, -1);
			AddExpectedErrorPlain(TEXT("There was nothing to import"), EAutomationExpectedErrorFlags::Contains, -1);

			const FString Path = WriteGlbFile();
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("ClashGlb"));
			// Equal-length folder names, so Interchange, which shortens names that would make the
			// path too long, names the mesh the same in both.
			const FString LayoutFolder = Sandbox->Folder() / FTestAssetSandbox::UniqueName(TEXT("Layout"));
			const FString ClashFolder = Sandbox->Folder() / FTestAssetSandbox::UniqueName(TEXT("Clash_"));
			// Learn where the pipeline puts the mesh and what it names it, relative to the import
			// folder, then put a Blueprint at that spot under a second folder before importing there.
			WaitForImportThen(UStaticMeshToolset::ImportFile(LayoutFolder, AssetName, Path),
				[this, AssetName, Path, LayoutFolder, ClashFolder](UAsyncImportResult* First)
				{
					UStaticMesh* Mesh = FindStaticMesh(First);
					if (!TestNotNull(TEXT("Layout import succeeds"), Mesh))
					{
						return;
					}
					const FString MeshFolder = FPackageName::GetLongPackagePath(Mesh->GetPackage()->GetName());
					const FString RelativeFolder = MeshFolder.RightChop(LayoutFolder.Len());
					UObject* Blocker = UE::EditorToolset::Testing::CreateBlockingBlueprint(ClashFolder + RelativeFolder, Mesh->GetName());
					if (!TestNotNull(TEXT("Blocking Blueprint created"), Blocker))
					{
						return;
					}

					WaitForImportThen(UStaticMeshToolset::ImportFile(ClashFolder, AssetName, Path,
						/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true, /*bReplaceExisting=*/true),
						[this, Blocker](UAsyncImportResult* Result)
						{
							TestNull(TEXT("No StaticMesh produced"), FindStaticMesh(Result));
							TestTrue(TEXT("Error names the clash"), Result->Error.Contains(TEXT("already an asset of class")));
							TestTrue(TEXT("Blueprint is untouched"), IsValid(Blocker) && Blocker->IsA<UBlueprint>());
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

			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, WriteObjFile(),
				/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true, /*bReplaceExisting=*/true),
				[this, Blocker](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Class clash raises"), Result->Error.Contains(TEXT("cannot replace")));
					TestTrue(TEXT("Blueprint is untouched"), IsValid(Blocker));
				});
		});

		It(TEXT("refuses to replace a SkeletalMesh"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Skeletal"));
			UObject* SkeletalMesh = UE::ToolsetRegistry::GetEditorAssetSubsystem()->DuplicateAsset(
				TEXT("/Engine/EditorMeshes/SkeletalMesh/DefaultSkeletalMesh"), Sandbox->Folder() / AssetName);
			if (!TestNotNull(TEXT("SkeletalMesh created"), SkeletalMesh))
			{
				return;
			}

			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, WriteObjFile(),
				/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true, /*bReplaceExisting=*/true),
				[this, SkeletalMesh](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Class clash raises"), Result->Error.Contains(TEXT("cannot replace")));
					TestTrue(TEXT("SkeletalMesh is untouched"), IsValid(SkeletalMesh) && SkeletalMesh->IsA<USkeletalMesh>());
				});
		});

		It(TEXT("refuses to import over a folder of the same name"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Folder"));
			if (!TestTrue(TEXT("Blocking folder created"), UE::EditorToolset::Testing::CreateBlockingFolder(Sandbox->Folder(), AssetName)))
			{
				return;
			}

			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, WriteObjFile(),
				/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true, /*bReplaceExisting=*/true),
				[this](UAsyncImportResult* Result)
				{
					TestTrue(TEXT("Folder clash raises"), Result->Error.Contains(TEXT("already exists as a folder")));
				});
		});

		It(TEXT("leaves the asset unsaved by default and saves it when bSave is set (OBJ)"), [this]()
		{
			const FString Path = WriteObjFile();
			WaitForImportThen(UStaticMeshToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Unsaved")), Path),
				[this](UAsyncImportResult* Result)
				{
					UStaticMesh* Unsaved = FindStaticMesh(Result);
					if (TestNotNull(TEXT("Unsaved import succeeds"), Unsaved))
					{
						TestTrue(TEXT("Left dirty"), Unsaved->GetPackage()->IsDirty());
					}
				});

			WaitForImportThen(UStaticMeshToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Saved")), Path,
				/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true,
				/*bReplaceExisting=*/false, /*bSave=*/true),
				[this](UAsyncImportResult* Result)
				{
					UStaticMesh* Saved = FindStaticMesh(Result);
					if (TestNotNull(TEXT("Saved import succeeds"), Saved))
					{
						TestFalse(TEXT("Not dirty"), Saved->GetPackage()->IsDirty());
						TestTrue(TEXT("On disk"), FPackageName::DoesPackageExist(Saved->GetPackage()->GetName()));
					}
				});
		});

		It(TEXT("saves every imported asset when bSave is set (glTF)"), [this]()
		{
			WaitForImportThen(UStaticMeshToolset::ImportFile(
				Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("SavedGlb")), WriteGlbFile(),
				/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true,
				/*bReplaceExisting=*/false, /*bSave=*/true),
				[this](UAsyncImportResult* Saved)
				{
					if (!TestNotNull(TEXT("Saved import succeeds"), FindStaticMesh(Saved)))
					{
						return;
					}
					for (const TObjectPtr<UObject>& Object : Saved->Value)
					{
						TestFalse(FString::Printf(TEXT("%s is not dirty"), *Object->GetName()), Object->GetPackage()->IsDirty());
					}
				});
		});

		It(TEXT("reports a failed save and leaves the import in memory"), [this]()
		{
			UE::EditorToolset::Testing::AddExpectedSaveFailureErrors(*this);
			const FString Path = WriteObjFile();
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("SaveFails"));
			WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path,
				/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true,
				/*bReplaceExisting=*/false, /*bSave=*/true),
				[this, AssetName, Path](UAsyncImportResult* First)
				{
					UStaticMesh* Mesh = FindStaticMesh(First);
					if (!TestNotNull(TEXT("First import succeeds"), Mesh) || !TestTrue(TEXT("Package file made read-only"), UE::EditorToolset::Testing::SetPackageFileReadOnly(Mesh, true)))
					{
						return;
					}

					WaitForImportThen(UStaticMeshToolset::ImportFile(Sandbox->Folder(), AssetName, Path,
						/*bImportMaterials=*/false, /*bImportTextures=*/false, /*bCombineMeshes=*/true,
						/*bReplaceExisting=*/true, /*bSave=*/true),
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
		It(TEXT("returns at least one LOD for a static mesh"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			if (TestNotNull(TEXT("Cube loaded"), Mesh))
			{
				TestTrue(TEXT("At least one LOD"), UStaticMeshToolset::GetLodCount(Mesh) >= 1);
			}
		});

		It(TEXT("reads the built LOD count even without resident source models"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				UStaticMeshToolset::GenerateLods(Mesh, {0.5f, 0.25f});
				const int32 BuiltLodCount = UStaticMeshToolset::GetLodCount(Mesh);
				TestEqual(TEXT("Three LODs generated"), BuiltLodCount, 3);
				EmptySourceModels(Mesh);
				TestEqual(TEXT("LOD count unchanged"), UStaticMeshToolset::GetLodCount(Mesh), BuiltLodCount);
			}
		});
	});

	Describe(TEXT("GetTriangleCount"), [this]()
	{
		It(TEXT("returns a positive triangle count for LOD 0"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			if (TestNotNull(TEXT("Cube loaded"), Mesh))
			{
				TestTrue(TEXT("Positive triangle count"), UStaticMeshToolset::GetTriangleCount(Mesh, 0) > 0);
			}
		});

		It(TEXT("raises for an out-of-range LOD index"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			const FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::GetTriangleCount(Mesh, 999);
			});
			TestTrue(TEXT("Out-of-range LOD raises"), Error.Contains(TEXT("out of range")));
		});

		It(TEXT("still works without resident source models"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				const int32 Expected = UStaticMeshToolset::GetTriangleCount(Mesh, 0);
				EmptySourceModels(Mesh);
				TestEqual(TEXT("Triangle count unchanged"), UStaticMeshToolset::GetTriangleCount(Mesh, 0), Expected);
			}
		});
	});

	Describe(TEXT("GetVertexCount"), [this]()
	{
		It(TEXT("returns a positive vertex count for LOD 0"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			if (TestNotNull(TEXT("Cube loaded"), Mesh))
			{
				TestTrue(TEXT("Positive vertex count"), UStaticMeshToolset::GetVertexCount(Mesh, 0) > 0);
			}
		});

		It(TEXT("still works without resident source models"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				const int32 Expected = UStaticMeshToolset::GetVertexCount(Mesh, 0);
				EmptySourceModels(Mesh);
				TestEqual(TEXT("Vertex count unchanged"), UStaticMeshToolset::GetVertexCount(Mesh, 0), Expected);
			}
		});
	});

	Describe(TEXT("GetBounds"), [this]()
	{
		It(TEXT("returns a valid local-space bounding box"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			if (TestNotNull(TEXT("Cube loaded"), Mesh))
			{
				const FBox Bounds = UStaticMeshToolset::GetBounds(Mesh);
				const FVector Extent = Bounds.Max - Bounds.Min;
				TestTrue(TEXT("Positive X extent"), Extent.X > 0.0);
				TestTrue(TEXT("Positive Y extent"), Extent.Y > 0.0);
				TestTrue(TEXT("Positive Z extent"), Extent.Z > 0.0);
			}
		});
	});

	Describe(TEXT("GetMaterialSlots"), [this]()
	{
		It(TEXT("returns at least one material slot name"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			if (TestNotNull(TEXT("Cube loaded"), Mesh))
			{
				const TArray<FString> Slots = UStaticMeshToolset::GetMaterialSlots(Mesh);
				TestTrue(TEXT("At least one slot"), Slots.Num() > 0);
			}
		});
	});

	Describe(TEXT("GetMaterial"), [this]()
	{
		It(TEXT("returns the material assigned to a named slot"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			if (TestNotNull(TEXT("Cube loaded"), Mesh))
			{
				const TArray<FString> Slots = UStaticMeshToolset::GetMaterialSlots(Mesh);
				if (TestTrue(TEXT("At least one slot"), Slots.Num() > 0))
				{
					UMaterialInterface* Material = UStaticMeshToolset::GetMaterial(Mesh, Slots[0]);
					TestNotNull(TEXT("Material assigned"), Material);
				}
			}
		});

		It(TEXT("raises for an unknown slot name"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			const FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::GetMaterial(Mesh, TEXT("nonexistent_slot"));
			});
			TestTrue(TEXT("Unknown slot raises"), Error.Contains(TEXT("not found")));
		});
	});

	Describe(TEXT("SetMaterial"), [this]()
	{
		It(TEXT("clears and restores a material slot"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const TArray<FString> Slots = UStaticMeshToolset::GetMaterialSlots(Mesh);
			if (!TestTrue(TEXT("At least one slot"), Slots.Num() > 0))
			{
				return;
			}
			UMaterialInterface* OriginalMaterial = UStaticMeshToolset::GetMaterial(Mesh, Slots[0]);

			const int32 SlotIndex = Mesh->GetMaterialIndex(FName(*Slots[0]));
			Mesh->Modify();
			Mesh->SetMaterial(SlotIndex, nullptr);
			TestNull(TEXT("Slot cleared"), Mesh->GetMaterial(SlotIndex));

			const bool bResult = UStaticMeshToolset::SetMaterial(Mesh, Slots[0], OriginalMaterial);
			TestTrue(TEXT("Set succeeded"), bResult);
			TestEqual(TEXT("Material restored"), Mesh->GetMaterial(SlotIndex), OriginalMaterial);
		});
	});

	Describe(TEXT("GetLodThresholds / SetLodThresholds"), [this]()
	{
		It(TEXT("sets thresholds, reads them back, and marks the package dirty"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::GenerateLods(Mesh, {0.5f, 0.25f});
			const int32 LodCount = UStaticMeshToolset::GetLodCount(Mesh);
			const TArray<float> ScreenSizes = UStaticMeshToolset::GetLodThresholds(Mesh);
			TestEqual(TEXT("One threshold per LOD"), ScreenSizes.Num(), LodCount);

			const TArray<float> NewThresholds = {1.5f, 0.5f, 0.25f};
			Mesh->GetPackage()->SetDirtyFlag(false);
			const bool bResult = UStaticMeshToolset::SetLodThresholds(Mesh, NewThresholds);
			TestTrue(TEXT("Set succeeded"), bResult);
			TestTrue(TEXT("Package marked dirty"), Mesh->GetPackage()->IsDirty());

			const TArray<float> Actual = UStaticMeshToolset::GetLodThresholds(Mesh);
			if (TestEqual(TEXT("Same count"), Actual.Num(), NewThresholds.Num()))
			{
				for (int32 Index = 0; Index < NewThresholds.Num(); ++Index)
				{
					TestEqual(TEXT("Threshold matches"), Actual[Index], NewThresholds[Index]);
				}
			}
		});

		It(TEXT("raises when threshold count mismatches LOD count"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::GenerateLods(Mesh, {0.5f});
			const FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::SetLodThresholds(Mesh, {1.0f});  // 2 LODs, 1 threshold
			});
			TestTrue(TEXT("Wrong count raises"), Error.Contains(TEXT("Expected")));
		});

		It(TEXT("raises for a non-positive threshold"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::GenerateLods(Mesh, {0.5f});
			const FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::SetLodThresholds(Mesh, {1.0f, 0.0f});
			});
			TestTrue(TEXT("Non-positive threshold raises"), Error.Contains(TEXT("greater than 0.0")));
		});

		It(TEXT("raises when thresholds are not strictly descending"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::GenerateLods(Mesh, {0.5f});
			FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::SetLodThresholds(Mesh, {0.5f, 1.0f});  // ascending
			});
			TestTrue(TEXT("Ascending raises"), Error.Contains(TEXT("descending")));

			Error = CaptureError([&]()
			{
				UStaticMeshToolset::SetLodThresholds(Mesh, {1.0f, 1.0f});  // equal
			});
			TestTrue(TEXT("Equal raises"), Error.Contains(TEXT("descending")));
		});

		It(TEXT("refuses to write without resident source models"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::GenerateLods(Mesh, {0.5f, 0.25f});
			EmptySourceModels(Mesh);
			const FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::SetLodThresholds(Mesh, {1.5f, 0.5f, 0.25f});
			});
			TestTrue(TEXT("Missing source data raises"), Error.Contains(TEXT("source data")));
		});
	});

	Describe(TEXT("GenerateLods"), [this]()
	{
		It(TEXT("auto-generates LODs with triangle reduction"), [this]()
		{
			if (!FApp::CanEverRender())
			{
				// LOD screen-size thresholds are computed from the mesh's rendered bounds, which
				// never resolve under null RHI; skipping this test.
				return;
			}

			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const int32 TotalLods = UStaticMeshToolset::GenerateLods(Mesh, {0.5f, 0.25f});
			TestEqual(TEXT("Three total LODs"), TotalLods, 3);
			TestEqual(TEXT("LOD count matches"), UStaticMeshToolset::GetLodCount(Mesh), 3);
			const TArray<float> Thresholds = UStaticMeshToolset::GetLodThresholds(Mesh);
			if (TestEqual(TEXT("Three thresholds"), Thresholds.Num(), 3))
			{
				TestEqual(TEXT("LOD0 threshold"), Thresholds[0], 2.0f);
				TestEqual(TEXT("LOD1 threshold"), Thresholds[1], 0.75f);
				TestEqual(TEXT("LOD2 threshold"), Thresholds[2], 0.5625f);
			}
		});

		It(TEXT("raises for out-of-range triangle percentages"), [this]()
		{
			UStaticMesh* Mesh = LoadCube();
			FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::GenerateLods(Mesh, {});
			});
			TestTrue(TEXT("Empty raises"), Error.Contains(TEXT("must not be empty")));

			Error = CaptureError([&]()
			{
				UStaticMeshToolset::GenerateLods(Mesh, {0.0f});
			});
			TestTrue(TEXT("Zero raises"), Error.Contains(TEXT("between 0.0")));

			Error = CaptureError([&]()
			{
				UStaticMeshToolset::GenerateLods(Mesh, {1.5f});
			});
			TestTrue(TEXT("Above one raises"), Error.Contains(TEXT("between 0.0")));
		});
	});

	Describe(TEXT("RemoveLods"), [this]()
	{
		It(TEXT("returns the mesh to a single LOD"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::GenerateLods(Mesh, {0.5f});
			TestEqual(TEXT("Two LODs before removal"), UStaticMeshToolset::GetLodCount(Mesh), 2);
			const bool bResult = UStaticMeshToolset::RemoveLods(Mesh);
			TestTrue(TEXT("Removal succeeded"), bResult);
			TestEqual(TEXT("One LOD after removal"), UStaticMeshToolset::GetLodCount(Mesh), 1);
		});
	});

	Describe(TEXT("GenerateConvexCollisions / RemoveCollisions"), [this]()
	{
		It(TEXT("generates convex collision and then fully removes it"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshEditorSubsystem* Smes = GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>();
			if (!TestNotNull(TEXT("Subsystem available"), Smes))
			{
				return;
			}

			bool bResult = UStaticMeshToolset::GenerateConvexCollisions(Mesh, 2);
			TestTrue(TEXT("Generation succeeded"), bResult);
			TestTrue(TEXT("Convex collision present"), Smes->GetConvexCollisionCount(Mesh) > 0);

			bResult = UStaticMeshToolset::RemoveCollisions(Mesh);
			TestTrue(TEXT("Removal succeeded"), bResult);
			TestEqual(TEXT("No convex collision"), Smes->GetConvexCollisionCount(Mesh), 0);
			TestEqual(TEXT("No simple collision"), Smes->GetSimpleCollisionCount(Mesh), 0);
		});
	});

	Describe(TEXT("GetCollisionComplexity / SetCollisionComplexity"), [this]()
	{
		It(TEXT("sets the collision trace flag and reads it back"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::GenerateConvexCollisions(Mesh, 2);

			UStaticMeshToolset::SetCollisionComplexity(Mesh, ECollisionTraceFlag::CTF_UseSimpleAsComplex);
			TestEqual(TEXT("Simple as complex"),
				UStaticMeshToolset::GetCollisionComplexity(Mesh).GetValue(), ECollisionTraceFlag::CTF_UseSimpleAsComplex);

			UStaticMeshToolset::SetCollisionComplexity(Mesh, ECollisionTraceFlag::CTF_UseComplexAsSimple);
			TestEqual(TEXT("Complex as simple"),
				UStaticMeshToolset::GetCollisionComplexity(Mesh).GetValue(), ECollisionTraceFlag::CTF_UseComplexAsSimple);
		});
	});

	Describe(TEXT("GetQualityLevelMinLod / SetQualityLevelMinLod"), [this]()
	{
		It(TEXT("sets per-quality-level Min LOD overrides and reads them back"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::SetQualityLevelMinLod(
				Mesh, {{EPerQualityLevels::Low, 2}, {EPerQualityLevels::High, 0}});
			const TMap<EPerQualityLevels, int32> Result = UStaticMeshToolset::GetQualityLevelMinLod(Mesh);
			const int32* LowValue = Result.Find(EPerQualityLevels::Low);
			const int32* HighValue = Result.Find(EPerQualityLevels::High);
			if (TestNotNull(TEXT("Low present"), LowValue))
			{
				TestEqual(TEXT("Low value"), *LowValue, 2);
			}
			if (TestNotNull(TEXT("High present"), HighValue))
			{
				TestEqual(TEXT("High value"), *HighValue, 0);
			}
			TestNull(TEXT("Medium absent"), Result.Find(EPerQualityLevels::Medium));
		});

		It(TEXT("leaves the fallback Min LOD unchanged"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::SetQualityLevelMinLodDefault(Mesh, 3);
			UStaticMeshToolset::SetQualityLevelMinLod(Mesh, {{EPerQualityLevels::Low, 2}});
			TestEqual(TEXT("Default unchanged"), UStaticMeshToolset::GetQualityLevelMinLodDefault(Mesh), 3);
		});

		It(TEXT("merges with existing overrides"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::SetQualityLevelMinLod(
				Mesh, {{EPerQualityLevels::Low, 2}, {EPerQualityLevels::High, 1}});
			UStaticMeshToolset::SetQualityLevelMinLod(Mesh, {{EPerQualityLevels::Low, 3}});
			const TMap<EPerQualityLevels, int32> Result = UStaticMeshToolset::GetQualityLevelMinLod(Mesh);
			const int32* LowValue = Result.Find(EPerQualityLevels::Low);
			const int32* HighValue = Result.Find(EPerQualityLevels::High);
			if (TestNotNull(TEXT("Low present"), LowValue))
			{
				TestEqual(TEXT("Low updated"), *LowValue, 3);
			}
			if (TestNotNull(TEXT("High present"), HighValue))
			{
				TestEqual(TEXT("High preserved"), *HighValue, 1);
			}
		});

		It(TEXT("clears an override when passed the -1 sentinel"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::SetQualityLevelMinLod(
				Mesh, {{EPerQualityLevels::Low, 2}, {EPerQualityLevels::High, 1}});
			UStaticMeshToolset::SetQualityLevelMinLod(Mesh, {{EPerQualityLevels::Low, -1}});
			const TMap<EPerQualityLevels, int32> Result = UStaticMeshToolset::GetQualityLevelMinLod(Mesh);
			TestNull(TEXT("Low cleared"), Result.Find(EPerQualityLevels::Low));
			const int32* HighValue = Result.Find(EPerQualityLevels::High);
			if (TestNotNull(TEXT("High present"), HighValue))
			{
				TestEqual(TEXT("High preserved"), *HighValue, 1);
			}
		});

		It(TEXT("raises for a negative override below the clear sentinel"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::SetQualityLevelMinLod(Mesh, {{EPerQualityLevels::Low, -2}});
			});
			TestTrue(TEXT("Invalid negative raises"), Error.Contains(TEXT("non-negative")));
		});
	});

	Describe(TEXT("GetQualityLevelMinLodDefault / SetQualityLevelMinLodDefault"), [this]()
	{
		It(TEXT("sets the fallback Min LOD and reads it back"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::SetQualityLevelMinLodDefault(Mesh, 2);
			TestEqual(TEXT("Default matches"), UStaticMeshToolset::GetQualityLevelMinLodDefault(Mesh), 2);
		});

		It(TEXT("leaves existing overrides unchanged"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::SetQualityLevelMinLod(Mesh, {{EPerQualityLevels::Low, 2}});
			UStaticMeshToolset::SetQualityLevelMinLodDefault(Mesh, 1);
			const TMap<EPerQualityLevels, int32> Result = UStaticMeshToolset::GetQualityLevelMinLod(Mesh);
			const int32* LowValue = Result.Find(EPerQualityLevels::Low);
			if (TestNotNull(TEXT("Low present"), LowValue))
			{
				TestEqual(TEXT("Low preserved"), *LowValue, 2);
			}
		});

		It(TEXT("raises for a negative default"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const FString Error = CaptureError([&]()
			{
				UStaticMeshToolset::SetQualityLevelMinLodDefault(Mesh, -1);
			});
			TestTrue(TEXT("Negative default raises"), Error.Contains(TEXT("non-negative")));
		});
	});

	Describe(TEXT("IsNaniteMesh / SetNaniteEnabled"), [this]()
	{
		It(TEXT("toggling Nanite rebuilds the mesh with matching built Nanite data"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			const bool bOriginal = UStaticMeshToolset::IsNaniteMesh(Mesh);
			UStaticMeshToolset::SetNaniteEnabled(Mesh, !bOriginal);
			TestEqual(TEXT("Toggled"), UStaticMeshToolset::IsNaniteMesh(Mesh), !bOriginal);
			UStaticMeshToolset::SetNaniteEnabled(Mesh, bOriginal);
			TestEqual(TEXT("Restored"), UStaticMeshToolset::IsNaniteMesh(Mesh), bOriginal);
		});

		// Simulates an asset whose editor-only NaniteSettings isn't resident, as happens for
		// content distributed without its full editor payload. SetNaniteSettings(...,
		// bApplyChanges=false) mutates only that editor-only field, leaving the already-built
		// RenderData untouched, so this reproduces that data shape without a full cook.
		It(TEXT("reflects built Nanite data, not a stale authoring flag"), [this]()
		{
			UStaticMesh* Mesh = Sandbox->CreateMeshCopy();
			if (!TestNotNull(TEXT("Mesh copy created"), Mesh))
			{
				return;
			}
			UStaticMeshToolset::SetNaniteEnabled(Mesh, true);
			TestTrue(TEXT("Enabled"), UStaticMeshToolset::IsNaniteMesh(Mesh));

			UStaticMeshEditorSubsystem* Smes = GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>();
			if (TestNotNull(TEXT("Subsystem available"), Smes))
			{
				Smes->SetNaniteSettings(Mesh, FMeshNaniteSettings(), /*bApplyChanges=*/false);
				TestTrue(TEXT("Still reflects built data"), UStaticMeshToolset::IsNaniteMesh(Mesh));
			}
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
