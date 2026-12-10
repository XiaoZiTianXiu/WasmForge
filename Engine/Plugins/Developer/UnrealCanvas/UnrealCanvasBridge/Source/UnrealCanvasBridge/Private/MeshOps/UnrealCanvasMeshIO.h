// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "JsonDomBuilder.h"
#include "UObject/GCObject.h"

class UDynamicMesh;
class UGeometryScriptDebug;
class UMaterialInterface;
class USkeleton;
class UStaticMesh;
namespace UE::Geometry { class FDynamicMesh3; class FDynamicMeshAttributeSet; }

/**
 * Reading and writing the meshes the mesh tools work on. The tools take .glb
 * files from Unreal Canvas storage and give back .glb files; in between, a mesh is a
 * UDynamicMesh plus the material slots of the GLB it came from.
 */
namespace UE::UnrealCanvasBridge::MeshOps
{
	double MsSince(double Seconds);
	FString ForwardSlashes(FString Path);

	/**
	 * Worker tasks that use the mesh tools' UObjects are bracketed by these, so
	 * the editor can wait for them before it tears UObjects down. Begin on the
	 * launching thread, End as the task's last step.
	 */
	void BeginMeshWork();
	void EndMeshWork();

	/** Blocks until no mesh work is running. */
	void WaitForMeshWork();

	/**
	 * Called by the module. At engine pre-exit calls StopNewWork, then waits for
	 * mesh work. At module shutdown, waits a bounded time after pre-exit, and
	 * otherwise stops and waits as pre-exit does.
	 */
	void RegisterMeshWorkExitWait(TFunction<void()> StopNewWork);
	void UnregisterMeshWorkExitWait();

	/** Deletes run folders older than a day under <ProjectSaved>/UnrealCanvasMeshOps; Unreal Canvas has copied their results by then. */
	void PruneOldOutputs();

	/** "<ProjectSaved>/UnrealCanvasMeshOps/<new run folder>/<sanitized Name>", without an extension. Creates the folder. */
	FString MakeOutputBase(const FString& Name);

	/**
	 * One .glb from Unreal Canvas storage, loaded as an editable mesh. The geometry comes
	 * from the GLB's sidecar when the store has one (exact, and no copy on the game
	 * thread), otherwise from the GLB imported through the conversion cache, with
	 * the edges glTF splits at UV seams and hard edges welded back. The
	 * material slots always come from the import. A skinned GLB imports as a
	 * skeletal mesh and loads with its bones and bone weights.
	 * An empty Path loads an empty mesh with no material slots, for ops that
	 * create geometry.
	 */
	class FMeshLoad final : public TSharedFromThis<FMeshLoad>, public FGCObject
	{
	public:
		FMeshLoad(FString InPath, FString InHash);
		virtual ~FMeshLoad() override;

		/** Empty Error on success. Runs on the game thread, outside any ticker. */
		using FOnLoaded = TFunction<void(const FString& Error)>;

		/** Game thread. Calls OnLoaded exactly once, unless Cancel() runs first. */
		void Start(FOnLoaded OnLoaded);
		void Cancel();

		const FString Path;
		const FString Hash;
		/** The import: a UStaticMesh, or a USkeletalMesh for a skinned GLB. */
		TObjectPtr<UObject> Imported;
		TObjectPtr<UDynamicMesh> Mesh;
		TArray<TObjectPtr<UMaterialInterface>> Materials;
		TArray<FName> SlotNames;
		/** "sidecar", "glb", or "none" for an empty Path. */
		FString Source;
		TArray<FString> Warnings;

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
		virtual FString GetReferencerName() const override { return TEXT("UnrealCanvasMeshLoad"); }

	private:
		void OnImported(const FSoftObjectPath& Primary);
		/** Worker. True when the store's sidecar for this GLB filled Mesh. */
		bool ReadSidecar();
		/** Whether M has the import's triangles per material slot. */
		bool SlotsMatch(const UE::Geometry::FDynamicMesh3& M) const;
		void CopyFromImport();
		void Finish(const FString& Error);
		void StopWaiting();

		FOnLoaded Callback;
		TObjectPtr<UGeometryScriptDebug> Debug;
		/** Triangles per material slot of the import, when known. Empty skips the check. */
		TArray<int32> SlotTriangles;
		/** For a skeletal import, the material slot of each polygon group, by group ID: the
		 *  copy's material IDs are the group IDs. Empty when they are the slots already. */
		TArray<int32> GroupToSlot;
		FDelegateHandle ConversionHandle;
		FTSTicker::FDelegateHandle TimeoutHandle;
		bool bDone = false;
	};

	/** Gives the mesh smooth normals if an op left it without any. Any thread, while nothing else edits the mesh. */
	void EnsureNormals(UDynamicMesh* Mesh);

	struct FMeshOutput
	{
		FString GlbPath;
		/** Where the sidecar was filed; empty when it could not be. */
		FString SidecarPath;
		double BuildMs = 0.0;
		double ExportMs = 0.0;
		TArray<FString> Warnings;
	};

	/**
	 * Writes Mesh as "<BasePath>.glb" with the given material slots, and files a
	 * sidecar for it under the GLB's content hash. Call on the game thread outside
	 * any ticker (the glTF exporter needs that). OnDone runs on the game thread.
	 * The caller keeps Mesh and the materials alive until then. The build
	 * recomputes tangents (MikkTSpace from UV channel 0, what glTF readers
	 * assume) unless bKeepTangents, for a mesh whose tangents match a normal map
	 * baked for it. A mesh with bones and bone weights is written as a skeletal
	 * mesh, so the .glb keeps its skeleton and skin.
	 */
	void WriteMeshOutput(UDynamicMesh* Mesh, const TArray<TObjectPtr<UMaterialInterface>>& Materials, const TArray<FName>& SlotNames,
		const FString& BasePath, UGeometryScriptDebug* Debug, TFunction<void(const FString& Error, const FMeshOutput& Output)> OnDone,
		bool bKeepTangents = false);

	/**
	 * Whether the bones in Attributes form a skeleton: names unique (ignoring
	 * case) and not empty, one root (bone 0), each parent before its bone (a
	 * reference skeleton fails a fatal check otherwise), a pose for each, and at
	 * most 65535 bones (bone indices are 16-bit). OutError says why not.
	 */
	bool CheckSkeletonBones(const UE::Geometry::FDynamicMeshAttributeSet& Attributes, FString& OutError);

	/**
	 * A transient skeleton whose reference skeleton is Mesh's bones, for a
	 * GeometryScript function that takes a skeleton asset. Null with OutError
	 * when Mesh has no bones or they form no skeleton. Game thread.
	 */
	USkeleton* MakeSkeletonFromBones(const UDynamicMesh* Mesh, FString& OutError);

	/** The text of Debug's messages from index From on, space-separated. */
	FString DebugText(const UGeometryScriptDebug* Debug, int32 From = 0);

	/** A JSON Schema string property with a description, for tool input schemas. */
	FJsonDomBuilder::FObject JsonStringProperty(const TCHAR* Description);

	FJsonDomBuilder::FArray JsonStringArray(const TArray<FString>& Strings);
}
