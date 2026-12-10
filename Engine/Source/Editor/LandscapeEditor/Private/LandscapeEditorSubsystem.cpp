// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LandscapeEditorSubsystem.h"

#include "Algo/Find.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Landscape.h"
#include "LandscapeConfigHelper.h"
#include "LandscapeDataAccess.h"
#include "LandscapeEdit.h"
#include "LandscapeEditLayer.h"
#include "LandscapeEditorModule.h"
#include "LandscapeEditorObject.h"
#include "LandscapeEditorPrivate.h"
#include "LandscapeEditTypes.h"
#include "LandscapeFileFormatInterface.h"
#include "LandscapeImageFileCache.h"
#include "LandscapeImportHelper.h"
#include "LandscapeInfo.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeProxy.h"
#include "LandscapeSettings.h"
#include "LandscapeSubsystem.h"
#include "LandscapeTiledImage.h"
#include "LandscapeUtils.h"
#include "LandscapeScriptUtils.h"
#include "Logging/LogMacros.h"
#include "Materials/MaterialInterface.h"
#include "Math/Interval.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LandscapeEditorSubsystem)

#define LOCTEXT_NAMESPACE "LandscapeEditorSubsystem"

namespace UE::Landscape::EditorSubsystem::Private
{
	/** Raises a script error. Python prefixes the class name. The caller must return straight after. */
	void RaiseError(const FString& Message)
	{
		UE::Landscape::RaiseScriptError(Message);
	}

	/** Raises and returns true unless the landscape is valid, lives in the editor world and has edit layers. */
	bool RaiseErrorIfLandscapeIsInvalid(const ALandscape* Landscape)
	{
		if (!IsValid(Landscape))
		{
			RaiseError(TEXT("landscape is None or has been destroyed."));
			return true;
		}

		const UWorld* World = Landscape->GetWorld();
		if (World == nullptr || World->WorldType != EWorldType::Editor)
		{
			RaiseError(FString::Printf(TEXT("landscape '%s' is not in the editor world. PIE and preview worlds are not supported."),
				*Landscape->GetActorNameOrLabel()));
			return true;
		}

		// A landscape actor spawned directly has no edit layers until it is imported, and ALandscape's selection getter checks for one.
		if (Landscape->GetEditLayersConst().IsEmpty())
		{
			RaiseError(FString::Printf(TEXT("landscape '%s' has no edit layers. It has not been initialized with landscape data."),
				*Landscape->GetActorNameOrLabel()));
			return true;
		}

		return false;
	}

	/** Returns the stack index of the named edit layer, or raises and returns INDEX_NONE. */
	int32 FindEditLayerIndexOrRaise(const ALandscape* Landscape, FName EditLayerName)
	{
		if (RaiseErrorIfLandscapeIsInvalid(Landscape))
		{
			return INDEX_NONE;
		}

		const int32 EditLayerIndex = Landscape->GetLayerIndex(EditLayerName);
		if (EditLayerIndex == INDEX_NONE)
		{
			RaiseError(FString::Printf(TEXT("landscape '%s' has no edit layer named '%s'. Call GetEditLayers() to list them."),
				*Landscape->GetActorNameOrLabel(), *EditLayerName.ToString()));
		}
		return EditLayerIndex;
	}

	/** Returns the editor world, or raises and returns null. */
	UWorld* FindEditorWorldOrRaise()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (World == nullptr)
		{
			RaiseError(TEXT("there is no editor world."));
		}
		return World;
	}

	ULandscapeSubsystem* FindLandscapeSubsystemOrRaise()
	{
		const UWorld* World = FindEditorWorldOrRaise();
		if (World == nullptr)
		{
			return nullptr;
		}

		ULandscapeSubsystem* LandscapeSubsystem = World->GetSubsystem<ULandscapeSubsystem>();
		if (LandscapeSubsystem == nullptr)
		{
			RaiseError(TEXT("there is no landscape subsystem."));
			return nullptr;
		}

		return LandscapeSubsystem;
	}

	/** Raises and returns true if the edit layer is locked, matching the editor UI, which refuses the same operations on locked edit layers. */
	bool RaiseErrorIfEditLayerIsLocked(const ULandscapeEditLayerBase* EditLayer)
	{
		if (EditLayer->IsLocked())
		{
			RaiseError(FString::Printf(TEXT("edit layer '%s' is locked. Call SetLocked(false) on the edit layer first."),
				*EditLayer->GetLayerName().ToString()));
			return true;
		}
		return false;
	}

	/** Returns the named edit layer, or raises and returns null. */
	const ULandscapeEditLayerBase* FindEditLayerOrRaise(const ALandscape* Landscape, FName EditLayerName)
	{
		const int32 EditLayerIndex = FindEditLayerIndexOrRaise(Landscape, EditLayerName);
		return EditLayerIndex != INDEX_NONE ? Landscape->GetEditLayerConst(EditLayerIndex) : nullptr;
	}

	/** Returns the landscape's info, or raises and returns null. */
	ULandscapeInfo* FindLandscapeInfoOrRaise(const ALandscape* Landscape)
	{
		if (RaiseErrorIfLandscapeIsInvalid(Landscape))
		{
			return nullptr;
		}

		ULandscapeInfo* LandscapeInfo = Landscape->GetLandscapeInfo();
		if (LandscapeInfo == nullptr)
		{
			RaiseError(FString::Printf(TEXT("landscape '%s' has no landscape info; it has not been registered with the world."), *Landscape->GetActorNameOrLabel()));
		}
		return LandscapeInfo;
	}

	/** Returns the inclusive vertex extent of the loaded components, or raises and returns false when none is loaded. */
	bool GetLoadedExtentOrRaise(const ULandscapeInfo* LandscapeInfo, FIntRect& OutExtent)
	{
		if (!LandscapeInfo->GetLandscapeExtent(OutExtent.Min.X, OutExtent.Min.Y, OutExtent.Max.X, OutExtent.Max.Y))
		{
			const ALandscape* LandscapeActor = LandscapeInfo->LandscapeActor.Get();
			RaiseError(FString::Printf(TEXT("landscape '%s' has no loaded components."), LandscapeActor ? *LandscapeActor->GetActorNameOrLabel() : TEXT("None")));
			return false;
		}
		return true;
	}

	/** Raises and returns true when part of a World Partition landscape is not loaded, so an edit of its weight data would miss the unloaded proxies. */
	bool RaiseErrorIfLandscapeHasUnloadedComponents(const ULandscapeInfo* LandscapeInfo, const TCHAR* Action)
	{
		const FIntRect CompleteExtent = LandscapeInfo->GetCompleteLandscapeExtent();
		if (LandscapeInfo->HasUnloadedComponentsInRegion(CompleteExtent.Min.X, CompleteExtent.Min.Y, CompleteExtent.Max.X, CompleteExtent.Max.Y))
		{
			const ALandscape* LandscapeActor = LandscapeInfo->LandscapeActor.Get();
			RaiseError(FString::Printf(TEXT("landscape '%s' has unloaded streaming proxies. Load the whole landscape before %s."),
				LandscapeActor ? *LandscapeActor->GetActorNameOrLabel() : TEXT("None"), Action));
			return true;
		}
		return false;
	}

	/**
	 * Returns the inclusive vertex extent of the whole landscape, or raises and returns false when nothing is loaded or a streaming proxy is
	 * unloaded: a whole-landscape read or write must not silently cover the loaded part only.
	 */
	bool GetCompleteExtentOrRaise(const ULandscapeInfo* LandscapeInfo, const TCHAR* Action, FIntRect& OutExtent)
	{
		return !RaiseErrorIfLandscapeHasUnloadedComponents(LandscapeInfo, Action) && GetLoadedExtentOrRaise(LandscapeInfo, OutExtent);
	}

	/** Raises and returns true when the landscape file formats, which report nothing themselves, left no file behind. */
	bool RaiseErrorIfFileWasNotWritten(const FString& FilePath)
	{
		if (IFileManager::Get().FileSize(*FilePath) <= 0)
		{
			RaiseError(FString::Printf(TEXT("'%s' could not be written."), *FilePath));
			return true;
		}
		return false;
	}

	bool IsValidQuadsPerSection(int32 QuadsPerSection)
	{
		return Algo::Find(FLandscapeConfig::SubsectionSizeQuadsValues, QuadsPerSection) != nullptr;
	}

	bool IsValidSectionsPerComponent(int32 SectionsPerComponent)
	{
		return Algo::Find(FLandscapeConfig::NumSectionValues, SectionsPerComponent) != nullptr;
	}

	FString JoinValues(TArrayView<const int32> Values)
	{
		return FString::JoinBy(Values, TEXT(", "), [](int32 Value) { return FString::FromInt(Value); });
	}

	/** The New Landscape panel's size rule: whole components, at most MaxComponents per axis and at most 8192 vertices per axis. */
	constexpr int32 MaxLandscapeQuadsPerAxis = 8191;

	/** Raises and returns true unless the layout is one the New Landscape panel accepts, including the restrictive-mode resolution limits. */
	bool RaiseErrorIfConfigurationIsInvalid(FIntPoint ComponentCount, int32 SectionsPerComponent, int32 QuadsPerSection)
	{
		if (!IsValidQuadsPerSection(QuadsPerSection))
		{
			RaiseError(FString::Printf(TEXT("quads per section %d is not valid. Use one of %s."), QuadsPerSection, *JoinValues(FLandscapeConfig::SubsectionSizeQuadsValues)));
			return true;
		}

		if (!IsValidSectionsPerComponent(SectionsPerComponent))
		{
			RaiseError(FString::Printf(TEXT("sections per component %d is not valid. Use one of %s."), SectionsPerComponent, *JoinValues(FLandscapeConfig::NumSectionValues)));
			return true;
		}

		const int32 QuadsPerComponent = SectionsPerComponent * QuadsPerSection;
		const int32 MaxComponents = FMath::Min(UE::Landscape::Editor::Private::GetMaxSizeInComponents(), MaxLandscapeQuadsPerAxis / QuadsPerComponent);
		if (ComponentCount.X < 1 || ComponentCount.Y < 1 || ComponentCount.X > MaxComponents || ComponentCount.Y > MaxComponents)
		{
			RaiseError(FString::Printf(TEXT("component count %dx%d is out of range. With %d quads per component, use 1 to %d per axis."),
				ComponentCount.X, ComponentCount.Y, QuadsPerComponent, MaxComponents));
			return true;
		}

		const ULandscapeSettings* Settings = GetDefault<ULandscapeSettings>();
		if (Settings->IsLandscapeResolutionRestricted())
		{
			const FIntPoint Resolution(ComponentCount.X * QuadsPerComponent + 1, ComponentCount.Y * QuadsPerComponent + 1);
			if (Resolution.X > Settings->GetSideResolutionLimit() || Resolution.Y > Settings->GetSideResolutionLimit()
				|| Resolution.X * Resolution.Y > Settings->GetTotalResolutionLimit())
			{
				RaiseError(FString::Printf(TEXT("resolution %dx%d exceeds this project's landscape limit of %d vertices per axis and %d in total."),
					Resolution.X, Resolution.Y, Settings->GetSideResolutionLimit(), Settings->GetTotalResolutionLimit()));
				return true;
			}
		}

		return false;
	}

	/** Raises and returns true when a per-proxy export is requested in a world without streaming proxies. The landscape must already be known to be in the editor world. */
	bool RaiseErrorIfTiledExportIsUnsupported(bool bSingleFile)
	{
		if (bSingleFile)
		{
			return false;
		}

		const ULandscapeSubsystem* LandscapeSubsystem = FindLandscapeSubsystemOrRaise();
		if (LandscapeSubsystem == nullptr)
		{
			return true;
		}

		if (!LandscapeSubsystem->IsGridBased())
		{
			RaiseError(TEXT("tiled export (SingleFile=False) needs a World Partition landscape. This world is not partitioned; export a single file."));
			return true;
		}
		return false;
	}

	/** Returns the target layer's settings, or raises and returns null. */
	const FLandscapeTargetLayerSettings* FindTargetLayerOrRaise(const ALandscape* Landscape, FName PaintLayerName)
	{
		if (RaiseErrorIfLandscapeIsInvalid(Landscape))
		{
			return nullptr;
		}

		const FLandscapeTargetLayerSettings* TargetLayer = Landscape->GetTargetLayers().Find(PaintLayerName);
		if (TargetLayer == nullptr)
		{
			RaiseError(FString::Printf(TEXT("landscape '%s' has no target layer named '%s'. Call GetTargetLayerNames() to list them."),
				*Landscape->GetActorNameOrLabel(), *PaintLayerName.ToString()));
		}
		return TargetLayer;
	}

	/** Returns the target layer's layer info, or raises and returns null when the target layer is unknown or has no layer info yet. */
	ULandscapeLayerInfoObject* FindTargetLayerInfoOrRaise(const ALandscape* Landscape, FName PaintLayerName)
	{
		const FLandscapeTargetLayerSettings* TargetLayer = FindTargetLayerOrRaise(Landscape, PaintLayerName);
		if (TargetLayer == nullptr)
		{
			return nullptr;
		}

		if (TargetLayer->LayerInfoObj == nullptr)
		{
			RaiseError(FString::Printf(TEXT("target layer '%s' has no layer info. Call CreateTargetLayerInfo() and SetTargetLayerInfo() first."), *PaintLayerName.ToString()));
			return nullptr;
		}
		return TargetLayer->LayerInfoObj;
	}

	/**
	 * Before a read of the merged result (empty EditLayerName), runs the pending merge, or raises and returns false where there is none.
	 * A script never lets the landscape tick between a write and a read, so the merge has to be forced here. Does nothing for a named layer.
	 */
	bool FlushMergedResultOrRaise(ALandscape* Landscape, FName EditLayerName)
	{
		if (!EditLayerName.IsNone())
		{
			return true;
		}
		// Without rendering the edit layers never merge.
		if (!FApp::CanEverRender())
		{
			RaiseError(FString::Printf(TEXT("landscape '%s' has no merged result without rendering (commandlet or -NullRHI). Read an edit layer by name."),
				*Landscape->GetActorNameOrLabel()));
			return false;
		}
		Landscape->ForceUpdateLayersContent();
		return true;
	}

	/** Returns the guid the data interface should read for EditLayerName (invalid for the merged result), or raises and returns false. */
	bool FindReadLayerGuidOrRaise(ALandscape* Landscape, FName EditLayerName, FGuid& OutLayerGuid)
	{
		if (EditLayerName.IsNone())
		{
			OutLayerGuid.Invalidate();
			return true;
		}

		const ULandscapeEditLayerBase* EditLayer = FindEditLayerOrRaise(Landscape, EditLayerName);
		if (EditLayer == nullptr)
		{
			return false;
		}

		if (!EditLayer->NeedsPersistentTextures())
		{
			RaiseError(FString::Printf(TEXT("edit layer '%s' of type %s has no stored data; it is computed. Read the merged result with an empty EditLayerName instead."),
				*EditLayerName.ToString(), *EditLayer->GetClass()->GetName()));
			return false;
		}

		OutLayerGuid = EditLayer->GetGuid();
		return true;
	}

	/** Returns the edit layer the data setters may write, or raises and returns null: it must be a layer the editing tools can paint and not be locked. */
	const ULandscapeEditLayerBase* FindWritableEditLayerOrRaise(const ALandscape* Landscape, FName EditLayerName)
	{
		const ULandscapeEditLayerBase* EditLayer = FindEditLayerOrRaise(Landscape, EditLayerName);
		if (EditLayer == nullptr)
		{
			return nullptr;
		}

		if (!EditLayer->SupportsEditingTools())
		{
			RaiseError(FString::Printf(TEXT("edit layer '%s' of type %s is computed and can't be written. Write to a standard edit layer."),
				*EditLayerName.ToString(), *EditLayer->GetClass()->GetName()));
			return nullptr;
		}

		return RaiseErrorIfEditLayerIsLocked(EditLayer) ? nullptr : EditLayer;
	}

	/** Raises and returns true unless stored heights map to world-space heights along the actor's Z axis alone, i.e. the landscape is upright with a non-zero Z scale. */
	bool RaiseErrorIfWorldHeightsDoNotMap(const ALandscape* Landscape)
	{
		const FRotator Rotation = Landscape->GetActorRotation();
		if (!FMath::IsNearlyZero(Rotation.Pitch) || !FMath::IsNearlyZero(Rotation.Roll))
		{
			RaiseError(FString::Printf(TEXT("landscape '%s' is tilted (pitch %g, roll %g). Heights in world space need an upright landscape."),
				*Landscape->GetActorNameOrLabel(), Rotation.Pitch, Rotation.Roll));
			return true;
		}

		if (FMath::IsNearlyZero(Landscape->GetActorScale3D().Z))
		{
			RaiseError(FString::Printf(TEXT("landscape '%s' has a zero Z scale, so it has no height range."), *Landscape->GetActorNameOrLabel()));
			return true;
		}
		return false;
	}

	/** Raises and returns true unless the array holds one value per vertex of the extent. */
	bool RaiseErrorIfDataSizeIsWrong(int32 NumValues, const FIntRect& Extent, const TCHAR* What)
	{
		const FIntPoint Resolution(Extent.Width() + 1, Extent.Height() + 1);
		if (NumValues != Resolution.X * Resolution.Y)
		{
			RaiseError(FString::Printf(TEXT("%s has %d values but the loaded components are %dx%d vertices and need %d. Call GetLandscapeResolution()."),
				What, NumValues, Resolution.X, Resolution.Y, Resolution.X * Resolution.Y));
			return true;
		}
		return false;
	}

	/** Raises and returns true when a value is NaN, which the clamp in the conversion would otherwise store as the maximum. */
	template <typename T>
	bool RaiseErrorIfDataHasNaN(const TArray<T>& Values, const TCHAR* What)
	{
		const int32 Index = Values.IndexOfByPredicate([](T Value) { return FMath::IsNaN(Value); });
		if (Index != INDEX_NONE)
		{
			RaiseError(FString::Printf(TEXT("%s has NaN at index %d."), What, Index));
			return true;
		}
		return false;
	}

	/** Raises and returns true unless FilePath is non-empty and has an extension a registered landscape file format handles. */
	bool RaiseErrorIfFileHasNoFormat(const FString& FilePath, bool bHeightmap)
	{
		if (FilePath.IsEmpty())
		{
			RaiseError(TEXT("the file path is empty."));
			return true;
		}

		const ILandscapeEditorModule& LandscapeEditorModule = FModuleManager::GetModuleChecked<ILandscapeEditorModule>("LandscapeEditor");
		const FString Extension = FPaths::GetExtension(FilePath, /*bIncludeDot = */true);
		const bool bHasFormat = bHeightmap
			? LandscapeEditorModule.GetHeightmapFormatByExtension(*Extension) != nullptr
			: LandscapeEditorModule.GetWeightmapFormatByExtension(*Extension) != nullptr;
		if (!bHasFormat)
		{
			RaiseError(FString::Printf(TEXT("'%s' has no %s file format for extension '%s'. Use %s."),
				*FilePath, bHeightmap ? TEXT("heightmap") : TEXT("weightmap"), *Extension, bHeightmap ? TEXT(".png, .r16 or .raw") : TEXT(".png, .r8 or .raw")));
			return true;
		}
		return false;
	}

	/** Raises and returns true unless FilePath can be exported to: a known format, in a folder that exists or could be created. */
	bool RaiseErrorIfExportFileIsInvalid(const FString& FilePath, bool bHeightmap)
	{
		if (RaiseErrorIfFileHasNoFormat(FilePath, bHeightmap))
		{
			return true;
		}

		if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), /*Tree = */true))
		{
			RaiseError(FString::Printf(TEXT("the folder of '%s' can't be created."), *FilePath));
			return true;
		}
		return false;
	}

	/** Runs Export once for the whole loaded extent, or once per proxy with the Import/Export tool's _x<N>_y<M> file naming, and raises for a file that was not written. */
	void ExportPerProxyOrWhole(ALandscape* Landscape, ULandscapeInfo* LandscapeInfo, const FString& FilePath, bool bSingleFile,
		TFunctionRef<void(const FString& Filename, const FIntRect& ExportRegion)> Export)
	{
		// A file left by an earlier export would hide a failed write.
		auto ExportAndCheck = [&Export](const FString& Filename, const FIntRect& ExportRegion)
		{
			IFileManager::Get().Delete(*Filename, /*RequireExists = */false, /*EvenReadOnly = */false, /*Quiet = */true);
			Export(Filename, ExportRegion);
			return !RaiseErrorIfFileWasNotWritten(Filename);
		};

		if (bSingleFile)
		{
			FIntRect ExportRegion;
			if (GetLoadedExtentOrRaise(LandscapeInfo, ExportRegion))
			{
				ExportAndCheck(FilePath, ExportRegion);
			}
			return;
		}

		const FIntRect LandscapeExtent = LandscapeInfo->GetCompleteLandscapeExtent();
		const int32 GridSize = static_cast<int32>(Landscape->GetGridSize());
		const FString BaseFilename = FPaths::GetBaseFilename(FilePath, /*bRemovePath = */false);
		const FString Extension = FPaths::GetExtension(FilePath, /*bIncludeDot = */true);
		LandscapeInfo->ForEachLandscapeProxy([&LandscapeExtent, GridSize, &BaseFilename, &Extension, LandscapeInfo, &ExportAndCheck](ALandscapeProxy* LandscapeProxy)
		{
			FIntRect ExportRegion;
			if (LandscapeInfo->GetLandscapeExtent(LandscapeProxy, ExportRegion))
			{
				const FIntPoint FileOffset((ExportRegion.Min.X - LandscapeExtent.Min.X) / GridSize, (ExportRegion.Min.Y - LandscapeExtent.Min.Y) / GridSize);
				// The row and column shared with the next proxy belong to that proxy's file.
				ExportRegion.Max.X -= 1;
				ExportRegion.Max.Y -= 1;
				return ExportAndCheck(FString::Printf(TEXT("%s_x%d_y%d%s"), *BaseFilename, FileOffset.X, FileOffset.Y, *Extension), ExportRegion);
			}
			return true;
		});
	}

	/** Raises and returns true unless FilePath can be imported: a known format and, for a plain name rather than a <x>/<y> tile pattern, an existing file. */
	bool RaiseErrorIfImportFileIsInvalid(const FString& FilePath, bool bHeightmap)
	{
		if (RaiseErrorIfFileHasNoFormat(FilePath, bHeightmap))
		{
			return true;
		}

		if (!FilePath.Contains(TEXT("<")) && !IFileManager::Get().FileExists(*FilePath))
		{
			RaiseError(FString::Printf(TEXT("'%s' does not exist."), *FilePath));
			return true;
		}
		return false;
	}

	/** Loads a file or tile set as the loaded extent's resolution, resampling when allowed, or raises and returns false. */
	template <typename T>
	bool LoadImportFileOrRaise(const FString& FilePath, const FIntRect& Extent, bool bResample, bool bFlipY, TArray<T>& OutData)
	{
		// The image cache drops a rewritten file only when the directory watcher ticks, so a script that exports, imports and exports
		// again to one path within a frame would import the first file. The Import/Export tool clears it after a region import too.
		FModuleManager::GetModuleChecked<ILandscapeEditorModule>("LandscapeEditor").GetImageFileCache().Clear();

		FLandscapeTiledImage TiledImage;
		const FLandscapeFileInfo FileInfo = TiledImage.Load<T>(*FilePath);
		if (FileInfo.ResultCode == ELandscapeImportResult::Error)
		{
			const TCHAR* TileSetHint = FilePath.Contains(TEXT("<"))
				? TEXT(" (a tile set is named with <x> and <y> in place of the tile numbers, e.g. tiles_x<x>_y<y>.png)")
				: TEXT("");
			RaiseError(FString::Printf(TEXT("'%s' could not be read: %s%s"), *FilePath, *FileInfo.ErrorMessage.ToString(), TileSetHint));
			return false;
		}
		if (FileInfo.ResultCode == ELandscapeImportResult::Warning)
		{
			// E.g. an 8-bit heightmap or a colour image: the format imports it anyway, as the Import/Export tool does after showing this.
			UE_LOGF(LogLandscapeTools, Warning, "LandscapeEditorSubsystem: '%ls' %ls", *FilePath, *FileInfo.ErrorMessage.ToString());
		}

		const FIntPoint FileResolution = TiledImage.GetResolution();
		const FIntPoint Resolution(Extent.Width() + 1, Extent.Height() + 1);
		if (FileResolution != Resolution && !bResample)
		{
			RaiseError(FString::Printf(TEXT("'%s' is %dx%d but the loaded components are %dx%d vertices. Set bResample to resample it to fit."),
				*FilePath, FileResolution.X, FileResolution.Y, Resolution.X, Resolution.Y));
			return false;
		}

		TArray<T> FileData;
		TiledImage.Read<T>(FileData, bFlipY);
		if (FileResolution == Resolution)
		{
			OutData = MoveTemp(FileData);
		}
		else
		{
			FLandscapeImportHelper::TransformImportData<T>(FileData, OutData, FLandscapeImportResolution(FileResolution.X, FileResolution.Y),
				FLandscapeImportResolution(Resolution.X, Resolution.Y), ELandscapeImportTransformType::Resample);
		}
		return true;
	}

	/** Writes stored heights over Extent to the edit layer in one transaction. Same sequence as the Import/Export tool: the scope's callback requests the merge once the accessor has flushed. */
	void WriteStoredHeights(ALandscape* Landscape, ULandscapeInfo* LandscapeInfo, const FGuid& EditLayerGuid, const FIntRect& Extent, const TArray<uint16>& StoredHeights,
		const FText& TransactionText)
	{
		const FScopedSetLandscapeEditingLayer Scope(Landscape, EditLayerGuid, [Landscape] { Landscape->RequestLayersContentUpdate(ELandscapeLayerUpdateMode::Update_Heightmap_All); });
		const FScopedTransaction Transaction(TransactionText);
		FHeightmapAccessor<false> HeightmapAccessor(LandscapeInfo);
		HeightmapAccessor.SetData(Extent.Min.X, Extent.Min.Y, Extent.Max.X, Extent.Max.Y, StoredHeights.GetData());
	}

	/** Writes stored weights of one target layer over Extent to the edit layer in one transaction; the other target layers keep their stored weights. */
	void WriteStoredWeights(ALandscape* Landscape, ULandscapeInfo* LandscapeInfo, const FGuid& EditLayerGuid, ULandscapeLayerInfoObject* LayerInfo, const FIntRect& Extent,
		const TArray<uint8>& StoredWeights, const FText& TransactionText)
	{
		const FScopedSetLandscapeEditingLayer Scope(Landscape, EditLayerGuid, [Landscape] { Landscape->RequestLayersContentUpdate(ELandscapeLayerUpdateMode::Update_Weightmap_All); });
		const FScopedTransaction Transaction(TransactionText);
		TAlphamapAccessor<false> AlphamapAccessor(LandscapeInfo, LayerInfo);
		AlphamapAccessor.SetData(Extent.Min.X, Extent.Min.Y, Extent.Max.X, Extent.Max.Y, StoredWeights.GetData(), ELandscapeLayerPaintingRestriction::None);
	}
}

TArray<ALandscape*> ULandscapeEditorSubsystem::GetLandscapes() const
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	TArray<ALandscape*> Landscapes;

	const ULandscapeSubsystem* LandscapeSubsystem = FindLandscapeSubsystemOrRaise();
	if (LandscapeSubsystem == nullptr)
	{
		return Landscapes;
	}

	LandscapeSubsystem->ForEachLandscapeInfo([&Landscapes](ULandscapeInfo* LandscapeInfo)
	{
		if (ALandscape* Landscape = LandscapeInfo->LandscapeActor.Get())
		{
			Landscapes.Add(Landscape);
		}
		return true;
	});
	return Landscapes;
}

ALandscape* ULandscapeEditorSubsystem::CreateLandscape(
	FVector Location,
	FRotator Rotation,
	FVector Scale,
	FIntPoint ComponentCount,
	int32 SectionsPerComponent,
	int32 QuadsPerSection,
	UMaterialInterface* Material,
	int32 WorldPartitionGridSize)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	UWorld* World = FindEditorWorldOrRaise();
	if (World == nullptr)
	{
		return nullptr;
	}

	const ULevel* CurrentLevel = World->GetCurrentLevel();
	if (CurrentLevel == nullptr || !CurrentLevel->bIsVisible)
	{
		RaiseError(TEXT("the current level is not visible. Landscapes are created in the current level."));
		return nullptr;
	}

	ULandscapeSubsystem* LandscapeSubsystem = FindLandscapeSubsystemOrRaise();
	if (LandscapeSubsystem == nullptr)
	{
		return nullptr;
	}

	if (RaiseErrorIfConfigurationIsInvalid(ComponentCount, SectionsPerComponent, QuadsPerSection))
	{
		return nullptr;
	}

	if (FMath::IsNearlyZero(Scale.X) || FMath::IsNearlyZero(Scale.Y) || FMath::IsNearlyZero(Scale.Z))
	{
		RaiseError(FString::Printf(TEXT("scale (%g, %g, %g) must be non-zero on every axis."), Scale.X, Scale.Y, Scale.Z));
		return nullptr;
	}

	if (LandscapeSubsystem->IsGridBased())
	{
		// Larger landscapes need landscape regions, which save the level and every proxy and can't be undone.
		const int32 RegionSize = static_cast<int32>(GetDefault<ULandscapeEditorObject>()->WorldPartitionRegionSize);
		if (ComponentCount.X > RegionSize || ComponentCount.Y > RegionSize)
		{
			RaiseError(FString::Printf(TEXT("component count %dx%d exceeds %d per axis, the largest World Partition landscape that can be created without landscape regions."),
				ComponentCount.X, ComponentCount.Y, RegionSize));
			return nullptr;
		}

		if (WorldPartitionGridSize < 1 || WorldPartitionGridSize > 16)
		{
			RaiseError(FString::Printf(TEXT("World Partition grid size %d is out of range. Use 1 to 16 components per streaming proxy."), WorldPartitionGridSize));
			return nullptr;
		}
	}

	if (Material == nullptr)
	{
		Material = GetDefault<ULandscapeSettings>()->GetDefaultLandscapeMaterial().LoadSynchronous();
	}

	const int32 QuadsPerComponent = SectionsPerComponent * QuadsPerSection;
	const FIntPoint Resolution(ComponentCount.X * QuadsPerComponent + 1, ComponentCount.Y * QuadsPerComponent + 1);

	// One target layer per material layer, without layer info and without data, as the New Landscape panel creates them.
	TArray<FLandscapeImportLayerInfo> ImportLayers;
	if (Material != nullptr)
	{
		for (const FName LayerName : UE::Landscape::RetrieveTargetLayerNamesFromMaterial(Material, /*bIncludeVisibilityLayer = */false))
		{
			ImportLayers.AddDefaulted_GetRef().LayerName = LayerName;
		}
	}

	// An empty height array imports a flat landscape at mid height.
	TMap<FGuid, TArray<uint16>> HeightDataPerLayer;
	HeightDataPerLayer.Add(FGuid());
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialLayerDataPerLayer;
	MaterialLayerDataPerLayer.Add(FGuid(), ImportLayers);

	const FScopedTransaction Transaction(LOCTEXT("CreateLandscape", "Create Landscape"));

	// Location is the centre; the actor sits at the min corner, as in the New Landscape panel.
	const FVector Offset = FTransform(Rotation, FVector::ZeroVector, Scale).TransformVector(
		FVector(-ComponentCount.X * QuadsPerComponent / 2.0, -ComponentCount.Y * QuadsPerComponent / 2.0, 0.0));
	ALandscape* Landscape = World->SpawnActor<ALandscape>(Location + Offset, Rotation);
	if (Landscape == nullptr)
	{
		RaiseError(TEXT("the editor world refused to spawn a landscape actor."));
		return nullptr;
	}

	Landscape->LandscapeMaterial = Material;
	Landscape->SetActorRelativeScale3D(Scale);
	Landscape->StaticLightingLOD = FMath::DivideAndRoundUp(FMath::CeilLogTwo((Resolution.X * Resolution.Y) / (2048 * 2048) + 1), static_cast<uint32>(2));
	Landscape->Import(FGuid::NewGuid(), 0, 0, Resolution.X - 1, Resolution.Y - 1, SectionsPerComponent, QuadsPerSection, HeightDataPerLayer, TEXT(""),
		MaterialLayerDataPerLayer, ELandscapeImportAlphamapType::Additive, TArrayView<const FLandscapeLayer>());

	ULandscapeInfo* LandscapeInfo = Landscape->GetLandscapeInfo();
	check(LandscapeInfo);

	FActorLabelUtilities::SetActorLabelUnique(Landscape, ALandscape::StaticClass()->GetName());
	LandscapeInfo->UpdateLayerInfoMap(Landscape);
	for (const FLandscapeImportLayerInfo& ImportLayer : ImportLayers)
	{
		Landscape->AddTargetLayer(ImportLayer.LayerName, FLandscapeTargetLayerSettings());
	}

	LandscapeSubsystem->ChangeGridSize(LandscapeInfo, static_cast<uint32>(WorldPartitionGridSize));
	return Landscape;
}

void ULandscapeEditorSubsystem::DeleteLandscape(ALandscape* Landscape)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	if (LandscapeInfo == nullptr)
	{
		return;
	}

	if (RaiseErrorIfLandscapeHasUnloadedComponents(LandscapeInfo, TEXT("deleting it")))
	{
		return;
	}

	TArray<ALandscapeProxy*> StreamingProxies;
	LandscapeInfo->ForEachLandscapeProxy([Landscape, &StreamingProxies](ALandscapeProxy* LandscapeProxy)
	{
		if (LandscapeProxy != Landscape)
		{
			StreamingProxies.Add(LandscapeProxy);
		}
		return true;
	});

	UWorld* World = Landscape->GetWorld();
	const FScopedTransaction Transaction(LOCTEXT("DeleteLandscape", "Delete Landscape"));
	for (ALandscapeProxy* StreamingProxy : StreamingProxies)
	{
		World->EditorDestroyActor(StreamingProxy, /*bShouldModifyLevel = */true);
	}
	World->EditorDestroyActor(Landscape, /*bShouldModifyLevel = */true);
}

FIntPoint ULandscapeEditorSubsystem::GetLandscapeResolution(ALandscape* Landscape) const
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	const ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	FIntRect Extent;
	if (LandscapeInfo == nullptr || !GetLoadedExtentOrRaise(LandscapeInfo, Extent))
	{
		return FIntPoint::ZeroValue;
	}
	return FIntPoint(Extent.Width() + 1, Extent.Height() + 1);
}

TArray<FName> ULandscapeEditorSubsystem::RetrieveTargetLayerNamesFromMaterial(UMaterialInterface* Material)
{
	if (Material == nullptr)
	{
		UE::Landscape::EditorSubsystem::Private::RaiseError(TEXT("material is None."));
		return TArray<FName>();
	}
	return UE::Landscape::RetrieveTargetLayerNamesFromMaterial(Material, /*bIncludeVisibilityLayer = */false);
}

ULandscapeLayerInfoObject* ULandscapeEditorSubsystem::CreateTargetLayerInfo(FName PaintLayerName, const FString& FolderPath)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	if (PaintLayerName.IsNone())
	{
		RaiseError(TEXT("the target layer name must not be None."));
		return nullptr;
	}

	FString Folder = FolderPath;
	if (Folder.IsEmpty())
	{
		const UWorld* World = FindEditorWorldOrRaise();
		if (World == nullptr)
		{
			return nullptr;
		}
		Folder = UE::Landscape::GetSharedAssetsPath(World->GetCurrentLevel());
	}
	Folder.RemoveFromEnd(TEXT("/"));

	const FString AssetName = ObjectTools::SanitizeInvalidChars(PaintLayerName.ToString(), INVALID_LONGPACKAGE_CHARACTERS) + TEXT("_LayerInfo");
	const FString PackageName = Folder / AssetName;
	if (!FPackageName::IsValidLongPackageName(PackageName))
	{
		RaiseError(FString::Printf(TEXT("'%s' is not a valid content folder. Use a mounted path such as '/Game/Landscape'."), *Folder));
		return nullptr;
	}

	if (!IAssetTools::Get().AllPassWritableFolderFilter({ Folder }))
	{
		RaiseError(FString::Printf(TEXT("folder '%s' is not writable in this project."), *Folder));
		return nullptr;
	}

	if (FPackageName::DoesPackageExist(PackageName) || FindPackage(nullptr, *PackageName) != nullptr)
	{
		RaiseError(FString::Printf(TEXT("asset '%s' already exists. Load it with EditorAssetLibrary.load_asset() or choose another folder."), *PackageName));
		return nullptr;
	}

	// Asset creation is deliberately not transactional: the engine avoids RF_Transactional on a new asset so undo can't mark it as garbage.
	ULandscapeLayerInfoObject* LayerInfo = UE::Landscape::CreateTargetLayerInfo(PaintLayerName, Folder, AssetName);
	if (LayerInfo == nullptr)
	{
		RaiseError(FString::Printf(TEXT("the layer info asset '%s' could not be created."), *PackageName));
	}
	return LayerInfo;
}

FString ULandscapeEditorSubsystem::GetTargetLayerInfoDefaultFolder() const
{
	const UWorld* World = UE::Landscape::EditorSubsystem::Private::FindEditorWorldOrRaise();
	if (World == nullptr)
	{
		return FString();
	}

	FString Folder = UE::Landscape::GetSharedAssetsPath(World->GetCurrentLevel());
	Folder.RemoveFromEnd(TEXT("/"));
	return Folder;
}

void ULandscapeEditorSubsystem::ExportHeightmapToFile(ALandscape* Landscape, FName EditLayerName, const FString& FilePath, bool bSingleFile)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	FGuid LayerGuid;
	if (LandscapeInfo == nullptr || !FindReadLayerGuidOrRaise(Landscape, EditLayerName, LayerGuid) || !FlushMergedResultOrRaise(Landscape, EditLayerName)
		|| RaiseErrorIfExportFileIsInvalid(FilePath, /*bHeightmap = */true) || RaiseErrorIfTiledExportIsUnsupported(bSingleFile))
	{
		return;
	}

	const FScopedSetLandscapeEditingLayer Scope(Landscape, LayerGuid);
	ExportPerProxyOrWhole(Landscape, LandscapeInfo, FilePath, bSingleFile, [LandscapeInfo](const FString& Filename, const FIntRect& ExportRegion)
	{
		LandscapeInfo->ExportHeightmap(Filename, ExportRegion);
	});
}

void ULandscapeEditorSubsystem::ExportWeightmapToFile(ALandscape* Landscape, FName EditLayerName, FName PaintLayerName, const FString& FilePath, bool bSingleFile)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	ULandscapeLayerInfoObject* LayerInfo = LandscapeInfo ? FindTargetLayerInfoOrRaise(Landscape, PaintLayerName) : nullptr;
	if (LayerInfo == nullptr)
	{
		return;
	}

	FGuid LayerGuid;
	if (!FindReadLayerGuidOrRaise(Landscape, EditLayerName, LayerGuid) || !FlushMergedResultOrRaise(Landscape, EditLayerName)
		|| RaiseErrorIfExportFileIsInvalid(FilePath, /*bHeightmap = */false) || RaiseErrorIfTiledExportIsUnsupported(bSingleFile))
	{
		return;
	}

	const FScopedSetLandscapeEditingLayer Scope(Landscape, LayerGuid);
	ExportPerProxyOrWhole(Landscape, LandscapeInfo, FilePath, bSingleFile, [LandscapeInfo, LayerInfo](const FString& Filename, const FIntRect& ExportRegion)
	{
		LandscapeInfo->ExportLayer(LayerInfo, Filename, ExportRegion);
	});
}

TArray<double> ULandscapeEditorSubsystem::GetHeightmapData(ALandscape* Landscape, FName EditLayerName) const
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	TArray<double> Heights;
	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	FGuid LayerGuid;
	FIntRect Extent;
	if (LandscapeInfo == nullptr || !FindReadLayerGuidOrRaise(Landscape, EditLayerName, LayerGuid) || !FlushMergedResultOrRaise(Landscape, EditLayerName)
		|| RaiseErrorIfWorldHeightsDoNotMap(Landscape) || !GetCompleteExtentOrRaise(LandscapeInfo, TEXT("reading its heights"), Extent))
	{
		return Heights;
	}

	TArray<uint16> StoredHeights;
	StoredHeights.AddZeroed((Extent.Width() + 1) * (Extent.Height() + 1));
	// An invalid LayerGuid reads the merged result: a component falls back to its final textures for an unknown layer.
	FLandscapeEditDataInterface LandscapeEdit(LandscapeInfo, LayerGuid);
	// The interface calls Modify() on every texture it touches, which would dirty the packages for a read.
	LandscapeEdit.SetShouldDirtyPackage(false);
	LandscapeEdit.GetHeightDataFast(Extent.Min.X, Extent.Min.Y, Extent.Max.X, Extent.Max.Y, StoredHeights.GetData(), /*Stride = */0);

	const double ActorZ = Landscape->GetActorLocation().Z;
	const double ScaleZ = Landscape->GetActorScale3D().Z;
	Heights.Reserve(StoredHeights.Num());
	for (const uint16 StoredHeight : StoredHeights)
	{
		Heights.Add(ActorZ + LandscapeDataAccess::GetLocalHeight(StoredHeight) * ScaleZ);
	}
	return Heights;
}

void ULandscapeEditorSubsystem::SetHeightmapData(ALandscape* Landscape, FName EditLayerName, const TArray<double>& Heights)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	const ULandscapeEditLayerBase* EditLayer = LandscapeInfo ? FindWritableEditLayerOrRaise(Landscape, EditLayerName) : nullptr;
	FIntRect Extent;
	if (EditLayer == nullptr || RaiseErrorIfWorldHeightsDoNotMap(Landscape) || !GetCompleteExtentOrRaise(LandscapeInfo, TEXT("writing its heights"), Extent)
		|| RaiseErrorIfDataSizeIsWrong(Heights.Num(), Extent, TEXT("Heights")) || RaiseErrorIfDataHasNaN(Heights, TEXT("Heights")))
	{
		return;
	}

	const double ActorZ = Landscape->GetActorLocation().Z;
	const double ScaleZ = Landscape->GetActorScale3D().Z;
	TArray<uint16> StoredHeights;
	StoredHeights.Reserve(Heights.Num());
	for (const double Height : Heights)
	{
		StoredHeights.Add(LandscapeDataAccess::GetTexHeight(static_cast<float>((Height - ActorZ) / ScaleZ)));
	}

	WriteStoredHeights(Landscape, LandscapeInfo, EditLayer->GetGuid(), Extent, StoredHeights, LOCTEXT("SetHeightmapData", "Set Heightmap Data"));
}

TArray<float> ULandscapeEditorSubsystem::GetWeightmapData(ALandscape* Landscape, FName EditLayerName, FName PaintLayerName) const
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	TArray<float> Weights;
	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	ULandscapeLayerInfoObject* LayerInfo = LandscapeInfo ? FindTargetLayerInfoOrRaise(Landscape, PaintLayerName) : nullptr;
	FGuid LayerGuid;
	FIntRect Extent;
	if (LayerInfo == nullptr || !FindReadLayerGuidOrRaise(Landscape, EditLayerName, LayerGuid) || !FlushMergedResultOrRaise(Landscape, EditLayerName)
		|| !GetCompleteExtentOrRaise(LandscapeInfo, TEXT("reading its weights"), Extent))
	{
		return Weights;
	}

	TArray<uint8> StoredWeights;
	StoredWeights.AddZeroed((Extent.Width() + 1) * (Extent.Height() + 1));
	FLandscapeEditDataInterface LandscapeEdit(LandscapeInfo, LayerGuid);
	LandscapeEdit.SetShouldDirtyPackage(false);
	LandscapeEdit.GetWeightDataFast(LayerInfo, Extent.Min.X, Extent.Min.Y, Extent.Max.X, Extent.Max.Y, StoredWeights.GetData(), /*Stride = */0);

	Weights.Reserve(StoredWeights.Num());
	for (const uint8 StoredWeight : StoredWeights)
	{
		Weights.Add(StoredWeight / 255.0f);
	}
	return Weights;
}

void ULandscapeEditorSubsystem::SetWeightmapData(ALandscape* Landscape, FName EditLayerName, FName PaintLayerName, const TArray<float>& Weights)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	ULandscapeLayerInfoObject* LayerInfo = LandscapeInfo ? FindTargetLayerInfoOrRaise(Landscape, PaintLayerName) : nullptr;
	const ULandscapeEditLayerBase* EditLayer = LayerInfo ? FindWritableEditLayerOrRaise(Landscape, EditLayerName) : nullptr;
	FIntRect Extent;
	if (EditLayer == nullptr || !GetCompleteExtentOrRaise(LandscapeInfo, TEXT("writing its weights"), Extent) || RaiseErrorIfDataSizeIsWrong(Weights.Num(), Extent, TEXT("Weights"))
		|| RaiseErrorIfDataHasNaN(Weights, TEXT("Weights")))
	{
		return;
	}

	TArray<uint8> StoredWeights;
	StoredWeights.Reserve(Weights.Num());
	for (const float Weight : Weights)
	{
		StoredWeights.Add(static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Weight, 0.0f, 1.0f) * 255.0f)));
	}

	WriteStoredWeights(Landscape, LandscapeInfo, EditLayer->GetGuid(), LayerInfo, Extent, StoredWeights, LOCTEXT("SetWeightmapData", "Set Weightmap Data"));
}

void ULandscapeEditorSubsystem::ImportHeightmapFromFile(ALandscape* Landscape, FName EditLayerName, const FString& FilePath, bool bResample, bool bFlipY)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	const ULandscapeEditLayerBase* EditLayer = LandscapeInfo ? FindWritableEditLayerOrRaise(Landscape, EditLayerName) : nullptr;
	FIntRect Extent;
	TArray<uint16> StoredHeights;
	if (EditLayer == nullptr || RaiseErrorIfImportFileIsInvalid(FilePath, /*bHeightmap = */true) || !GetCompleteExtentOrRaise(LandscapeInfo, TEXT("importing its heights"), Extent)
		|| !LoadImportFileOrRaise<uint16>(FilePath, Extent, bResample, bFlipY, StoredHeights))
	{
		return;
	}

	WriteStoredHeights(Landscape, LandscapeInfo, EditLayer->GetGuid(), Extent, StoredHeights, LOCTEXT("ImportHeightmapFromFile", "Import Heightmap"));
}

void ULandscapeEditorSubsystem::ImportWeightmapFromFile(ALandscape* Landscape, FName EditLayerName, FName PaintLayerName, const FString& FilePath, bool bResample, bool bFlipY)
{
	using namespace UE::Landscape::EditorSubsystem::Private;

	ULandscapeInfo* LandscapeInfo = FindLandscapeInfoOrRaise(Landscape);
	ULandscapeLayerInfoObject* LayerInfo = LandscapeInfo ? FindTargetLayerInfoOrRaise(Landscape, PaintLayerName) : nullptr;
	const ULandscapeEditLayerBase* EditLayer = LayerInfo ? FindWritableEditLayerOrRaise(Landscape, EditLayerName) : nullptr;
	FIntRect Extent;
	TArray<uint8> StoredWeights;
	if (EditLayer == nullptr || RaiseErrorIfImportFileIsInvalid(FilePath, /*bHeightmap = */false) || !GetCompleteExtentOrRaise(LandscapeInfo, TEXT("importing its weights"), Extent)
		|| !LoadImportFileOrRaise<uint8>(FilePath, Extent, bResample, bFlipY, StoredWeights))
	{
		return;
	}

	WriteStoredWeights(Landscape, LandscapeInfo, EditLayer->GetGuid(), LayerInfo, Extent, StoredWeights, LOCTEXT("ImportWeightmapFromFile", "Import Weightmap"));
}

#undef LOCTEXT_NAMESPACE
