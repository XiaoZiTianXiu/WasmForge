// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasGltfExport.h"

#include "AssetExportTask.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Exporters/Exporter.h"
#include "Exporters/GLTFExporter.h"
#include "HAL/FileManager.h"
#include "MeshDescription.h"
#include "Misc/Paths.h"
#include "Options/GLTFExportOptions.h"
#include "UnrealCanvasAssetProvenance.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UnrealCanvasBridge
{
namespace
{
	/**
	 * A transient copy of Source whose LOD0 source model is its Nanite hi-res
	 * source, or null when Source has none (LOD0 is then the full mesh). An
	 * import with a separate hi-res source keeps the full mesh there and a
	 * reduced one in LOD0, and the exporter reads LOD source models only. The
	 * copy is built without Nanite, lightmap UVs or a distance field: the
	 * export reads its source model, and the build is only there because the
	 * exporter picks its LOD from the render data.
	 */
	UStaticMesh* MakeHiResCopy(const UStaticMesh& Source)
	{
		const FMeshDescription* HiRes = Source.IsHiResMeshDescriptionValid() ? Source.GetHiResMeshDescription() : nullptr;
		if (!HiRes)
		{
			return nullptr;
		}
		UStaticMesh* Copy = NewObject<UStaticMesh>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UStaticMesh::StaticClass(), Source.GetFName()), RF_Transient);
		Copy->SetStaticMaterials(Source.GetStaticMaterials());
		Copy->SetNumSourceModels(1);
		FMeshBuildSettings& BuildSettings = Copy->GetSourceModel(0).BuildSettings;
		BuildSettings = Source.GetHiResSourceModel().BuildSettings;
		BuildSettings.bGenerateLightmapUVs = false;
		BuildSettings.DistanceFieldResolutionScale = 0.0f;
		Copy->CreateMeshDescription(0, *HiRes);
		Copy->CommitMeshDescription(0);
		Copy->GetNaniteSettings().bEnabled = false;
		Copy->Build(/*bInSilent*/ true);
		return Copy;
	}

	UGLTFExportOptions* MakeGlbExportOptions(const UObject* Mesh, bool bExportVertexColors)
	{
		UGLTFExportOptions* Options = NewObject<UGLTFExportOptions>();
		Options->bExportVertexSkinWeights = true;
		Options->bExportVertexColors = bExportVertexColors;
		// Render data is welded and complete for ordinary meshes, but a Nanite
		// mesh's render data is its coarse fallback. Export those from the source
		// model, which has every triangle (one vertex per corner, so the file is
		// larger): the hi-res one through a copy when the import kept one.
		const UStaticMesh* StaticMesh = Cast<UStaticMesh>(Mesh);
		Options->bExportSourceModel = StaticMesh && StaticMesh->IsNaniteEnabled();
		return Options;
	}

	bool ExportMeshWithOptions(UObject* Mesh, const UGLTFExportOptions& Options, const FString& OutPath, FString& OutError)
	{
		const UStaticMesh* StaticMesh = Cast<UStaticMesh>(Mesh);
		const TStrongObjectPtr<UStaticMesh> HiResCopy(StaticMesh && Options.bExportSourceModel ? MakeHiResCopy(*StaticMesh) : nullptr);
		UObject* Exported = HiResCopy ? HiResCopy.Get() : Mesh;

		FGLTFExportMessages Messages;
		const bool bOk = UGLTFExporter::ExportToGLTF(Exported, OutPath, &Options, {}, Messages);
		if (!bOk || !IFileManager::Get().FileExists(*OutPath))
		{
			OutError = Messages.Errors.Num() > 0 ? FString::Join(Messages.Errors, TEXT("; ")) : TEXT("export produced no file");
			return false;
		}
		return true;
	}
}

void RunOnEditorTimer(TFunction<void()> Work, TFunction<void()> OnNoEditor)
{
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[Work = MoveTemp(Work), OnNoEditor = MoveTemp(OnNoEditor)](float) mutable -> bool
	{
		if (!GEditor)
		{
			OnNoEditor();
			return false;
		}
		GEditor->GetTimerManager()->SetTimerForNextTick(MoveTemp(Work));
		return false; // one-shot
	}));
}

bool ExportMeshToGlb(UObject* Mesh, const FString& OutPath, FString& OutError, bool bExportVertexColors)
{
	const TStrongObjectPtr<UGLTFExportOptions> Options(MakeGlbExportOptions(Mesh, bExportVertexColors));
	return ExportMeshWithOptions(Mesh, *Options, OutPath, OutError);
}

bool ExportAssetToGlb(UObject& Asset, const FString& OutPath, FString& OutError)
{
	UGLTFExportOptions* const Options = MakeGlbExportOptions(&Asset, /*bExportVertexColors*/ false);
	const TStrongObjectPtr<UAssetExportTask> Task(NewObject<UAssetExportTask>());
	Task->Object = &Asset;
	Task->Exporter = UExporter::FindExporter(&Asset, TEXT("glb"));
	Task->Options = Options;
	Task->Filename = OutPath;
	Task->bAutomated = true;
	Task->bPrompt = false;
	Task->bReplaceIdentical = true;

	// AssetProvenance writes provenance only for a file whose timestamp the export changed, compared to the second, so
	// overwriting an export made earlier in the same second would look like no write. The earlier file is set aside
	// instead, and put back if the export fails.
	IFileManager& FileManager = IFileManager::Get();
	const FString SetAsidePath = FPaths::CreateTempFilename(
		*FPaths::GetPath(OutPath), *(FPaths::GetBaseFilename(OutPath) + TEXT("-")), TEXT(".previous"));
	const bool bSetAside = FileManager.FileExists(*OutPath)
		&& FileManager.Move(*SetAsidePath, *OutPath, /*Replace*/ false, /*EvenIfReadOnly*/ true, /*Attributes*/ false, /*bDoNotRetryOrError*/ true);

	// Announced around the export instead of run through UExporter::RunAssetExportTask, which would export Task's
	// object itself: a Nanite mesh exports through a transient hi-res copy, which carries no provenance.
	UExporter::OnPreAssetExportTask.Broadcast(*Task);
	const bool bExported = ExportMeshWithOptions(&Asset, *Options, OutPath, OutError);
	if (bSetAside)
	{
		if (bExported)
		{
			FileManager.Delete(*SetAsidePath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
		}
		else
		{
			FileManager.Move(*OutPath, *SetAsidePath);
		}
	}
	if (bExported)
	{
		// An earlier export's sidecar binds the bytes just replaced, and AssetProvenance keeps one it finds in an
		// automated export.
		Provenance::RemoveSidecar(OutPath);
	}
	UExporter::OnPostAssetExportTask.Broadcast(*Task, bExported);
	return bExported;
}
}
