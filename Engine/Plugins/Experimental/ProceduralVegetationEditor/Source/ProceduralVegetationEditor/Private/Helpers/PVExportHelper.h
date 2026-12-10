// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "NaniteAssemblyDataBuilder.h"
#include "Facades/PVBoneFacade.h"
#include "Engine/EngineTypes.h"
#include "Misc/OutputDevice.h"
#include "Params/PVExportParams.h"

#include "Exporter/PVExporter.h"

enum class EPVCollisionGeneration : uint8;

class UDynamicMesh;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UPCGDefaultExecutionSource;
class UPCGNode;
class UPVExportEntry;
class UPVMeshData;
class UPVWindSettings;
class UPackage;
class UProceduralVegetation;
class UProceduralVegetationGraph;
class USkeletalMesh;
class UStaticMesh;

struct FGeometryScriptCopyMeshToAssetOptions;
struct FManagedArrayCollection;
struct FPVExportParams;

using namespace UE::Geometry;
namespace UE::Geometry { class FDynamicMesh3; }

namespace PV::Export
{
	typedef TFunction<bool(const FText& Stage, float Progress)> FStatusReportCallback;

	enum class EExportResult
	{
		Success,
		Fail,
		Cancelled,
		Skipped
	};

	EExportResult ExportCollectionAsMesh(
		const TObjectPtr<UProceduralVegetation> InProceduralVegetation,
		const FManagedArrayCollection& Collection,
		const TObjectPtr<UPVExportEntry>& ExportEntry,
		TArray<FString>& OutCreatedAssets,
		const FStatusReportCallback& StatusReportCallback
	);
}

namespace PV::Export::Internal
{
	typedef TFunction<void(const FString& MeshName, int32 InstanceID, int32 VertexStart, int32 VertexCount)> FMeshInstanceCombined;
	
	TObjectPtr<UDynamicMesh> CollectionToDynamicMesh(const FManagedArrayCollection& Collection);

	FGeometryScriptCopyMeshToAssetOptions GetCopyMeshToAssetOptions(
		const TArray<TObjectPtr<UMaterialInterface>>& InMaterials,
		const FMeshNaniteSettings& InNaniteSettings,
		const ENaniteShapePreservation InShapePreservation
	);
	
	bool CombineMeshInstancesToDynamicMesh(
		const FManagedArrayCollection& Collection,
		UDynamicMesh* DynamicMesh,
		TArray<TObjectPtr<UMaterialInterface>>& Materials,
		const FMeshInstanceCombined& OnMeshInstanceCombined,
		const TFunction<bool(float)>& OnProgressUpdated
	);

	void BuildNaniteAssemblyData(
		const FManagedArrayCollection& Collection,
		UStaticMesh* StaticMesh,
		TArray<UPackage*>& OutModifiedPackages
	);

	void AddNodeToBuilder(
		FNaniteAssemblyDataBuilder& AssemblyBuilder,
		const FManagedArrayCollection& Collection,
		const TMap<FString, int32>& InMeshNamePartMap,
		const TMap<FString, TArray<TObjectPtr<UMaterialInterface>>>& InMeshMaterialsMap
	);
	
	bool ExportCollectionToStaticMesh(
		TObjectPtr<UStaticMesh> ExportMesh,
		const FManagedArrayCollection& Collection,
		ENaniteShapePreservation InShapePreservation,
		bool bBuildNaniteAssemblies,
		bool bShouldExportFoliage,
		bool bCollision,
		TArray<UPackage*>& OutModifiedPackages,
		const FStatusReportCallback& StatusReportCallback
	);

	bool ExportCollectionToSkeletalMesh(
		TObjectPtr<USkeletalMesh> ExportMesh,
		const FManagedArrayCollection& Collection,
		ENaniteShapePreservation InShapePreservation,
		TObjectPtr<const UPVWindSettings> InWindSettings,
		TObjectPtr<UPhysicsAsset> InPhysicsAsset,
		bool bBuildNaniteAssemblies,
		bool bShouldExportFoliage,
		EPVCollisionGeneration CollisionGeneration,
		TArray<UPackage*>& OutModifiedPackages,
		const FStatusReportCallback& StatusReportCallback
	);

	void AttachProceduralVegetationLink(UObject* InExportedMesh, const TObjectPtr<UProceduralVegetation>& InProceduralVegetation);
	
	void AssignBoneIDsToFoliage(const TArray<Facades::FBoneNode>& Bones, FManagedArrayCollection& Collection);

	void RemoveUnwantedSkinWeights(TObjectPtr<UDynamicMesh> DynamicMesh, const FName ProfileName, const TArray<int32>& VertexBoneIDs,
		int32 FoliageVertexStart, const TArray<Facades::FBoneNode>& BoneNodes);

	void SetupPhysicAsset(const FManagedArrayCollection& Collection,const EPVCollisionGeneration& CollisionGeneration, UPhysicsAsset* PhysicsAsset, TArray<Facades::FBoneNode> InBones);

	bool ConvertToDefaultSkeletalMesh(USkeletalMesh* SkeletalMesh,
		FDynamicMesh3& Mesh,
		const TArray<TObjectPtr<UMaterialInterface>>& Materials
	);
}

/** For exports run without the PVE editor (UProceduralVegetationEditorSubsystem): finding Export nodes, checking destinations, and messages. */
namespace PV::Export::Internal
{
	struct FExportTarget
	{
		FString NodeName;
		FPVExportParams Params;
	};

	/** The Export nodes of the main graph only, in graph order, like the editor's Export. */
	TArray<UPCGNode*> GetExportNodes(const UProceduralVegetationGraph& Graph);

	/** Lists the Export nodes for error messages, or says there are none. */
	FString DescribeExportNodes(const TArray<UPCGNode*>& ExportNodes);

	/** The packages an export writes: the mesh, and for a skeletal mesh its skeleton and, with collision, its physics asset. */
	TArray<FString> GetExportPackageNames(const FPVExportParams& Params);

	/** The packages an export will write: GetExportPackageNames, with the names Append gives destinations that already exist. */
	TArray<FString> PredictWrittenPackageNames(const FPVExportParams& Params);

	/** Refuses engine content, engine plugins, and folders this editor may not write to. Project content and project plugins pass. */
	bool CanExportTo(const FString& FolderPath, FString& OutReason);

	/** The packages that already exist, in memory or on disk. */
	TArray<FString> FindExistingPackages(const TArray<FString>& PackageNames);

	/** Stands in for the editor's overwrite dialog: refuses to replace existing assets unless bOverwriteExisting is set. */
	bool CheckOverwrite(const FExportTarget& Target, bool bOverwriteExisting, FString& OutError);

	/**
	 * The checks to pass before anything is written: folder guard, path length, valid destination, existing assets, and
	 * two targets writing the same asset. Returns false with OutError at the first failure.
	 */
	bool CheckExportTargets(const TArray<FExportTarget>& Targets, bool bOverwriteExisting, FString& OutError);

	/** The mesh on an Export node's input in an execution's inspection data, or null when it has none. */
	const UPVMeshData* FindExportNodeMesh(UPCGDefaultExecutionSource& ExecutionSource, UPCGNode& Node);

	/** Which Nanite features this project's exports can use. Each needs the editor restarted to change. */
	struct FNaniteExportSupport
	{
		bool bNaniteSupported = false;

		/** Nanite Foliage or Nanite Assemblies is enabled: foliage is kept as Nanite Assembly parts, even without Nanite support. */
		bool bNaniteFoliageSupported = false;

		bool bNaniteVoxelsSupported = false;
	};

	FNaniteExportSupport GetNaniteExportSupport();

	/**
	 * Warnings for where an export differs from its settings because of what the project can use (the rules
	 * ExportCollectionAsMesh and the mesh builders apply): written without Nanite, with the foliage merged or kept as
	 * Nanite Assembly parts on a mesh without Nanite, or built without Voxelize shape preservation.
	 */
	TArray<FString> GatherNaniteWarnings(const FPVExportParams& Params, const FNaniteExportSupport& Support, bool bHasFoliage);

	/**
	 * Collects what the export logs on the creating thread while it exists: errors from any category, and warnings from
	 * LogProceduralVegetationEditor, where ExportCollectionAsMesh reports its problems instead of returning them.
	 */
	class FExportErrorCapture : public FOutputDevice
	{
	public:
		FExportErrorCapture();
		virtual ~FExportErrorCapture() override;

		virtual bool CanBeUsedOnMultipleThreads() const override;
		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override;

		TArray<FString> Errors;
		TArray<FString> Warnings;

	private:
		static constexpr int32 MaxErrors = 10;
		static constexpr int32 MaxWarnings = 10;
		const uint32 ThreadId;
	};
}
