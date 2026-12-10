// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorAppToolset.h"

#include "Animation/AnimationAsset.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetThumbnail.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "CollectionManagerModule.h"
#include "CollectionManagerTypes.h"
#include "ContentBrowserModule.h"
#include "ICollectionContainer.h"
#include "ICollectionManager.h"
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SWindow.h"
#include "Editor.h"
#include "Editor/EditorEngineDelegates.h"
#include "EditorAssetLibrary.h"
#include "FileHelpers.h"
#include "EditorModeManager.h"
#include "EditorShowObject.h"
#include "FolderTreeItem.h"
#include "IContentBrowserSingleton.h"
#include "ILevelEditor.h"
#include "ISceneOutliner.h"
#include "SSceneOutliner.h"
#include "Engine/AssetManager.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetSystemLibrary.h"
#include "IAssetViewport.h"
#include "Misc/App.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "LevelUtils.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/ObjectThumbnail.inl"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "PlayInEditorDataTypes.h"
#include "PIEStartupState.h"
#include "RenderingThread.h"
#include "SceneView.h"
#include "ShowFlags.h"
#include "Selection.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Subsystems/UnrealEditorSubsystem.h"
#include "BlueprintEditor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Engine/Blueprint.h"
#include "GraphEditor.h"
#include "IDetailsView.h"
#include "IMaterialEditor.h"
#include "MaterialGraph/MaterialGraph.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Toolkits/IToolkitHost.h"
#include "Toolkits/ToolkitManager.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprintEditor.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Widget.h"
#include "Tools/Modes.h"
#include "Tasks/Task.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "ToolsetRegistry/DelegateHandle.h"
#include "ToolsetRegistry/ToolCallAsyncResultImage.h"
#include "ToolsetRegistry/ToolCallAsyncResultImageArray.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "UnrealClient.h"


#include <atomic>

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorAppToolset)

DEFINE_LOG_CATEGORY_STATIC(LogEditorToolset, Log, All);

namespace
{
	// A UBlueprint subclass can open in a non-Blueprint toolkit (entity prefabs do), so the asset class alone
	// cannot vouch for the FBlueprintEditor downcast; the toolkit can.
	bool IsOpenInBlueprintEditor(const UObject* Asset)
	{
		TSharedPtr<IToolkit> Toolkit = FToolkitManager::Get().FindEditorForAsset(Asset);
		return Toolkit && Toolkit->IsBlueprintEditor();
	}

	// Recursively collects descendant widgets whose runtime type name matches TypeName.
	void FindDescendantWidgetsOfType(
		TArray<TSharedRef<SWidget>>& OutWidgets, const TSharedRef<SWidget>& Root, const FString& TypeName)
	{
		FChildren* Children = Root->GetChildren();
		if (!Children)
		{
			return;
		}
		for (int32 Index = 0; Index < Children->Num(); ++Index)
		{
			TSharedRef<SWidget> Child = Children->GetChildAt(Index);
			if (Child->GetTypeAsString() == TypeName)
			{
				OutWidgets.Add(Child);
			}
			FindDescendantWidgetsOfType(OutWidgets, Child, TypeName);
		}
	}

	// Accept either object paths (/Game/Foo.Foo) or package paths (/Game/Foo). For the
	// latter, synthesize the asset name from the package leaf so downstream APIs that
	// require a complete object path can find the entry. Unparseable inputs (folder
	// paths, empty strings, etc.) yield an invalid path.
	FSoftObjectPath NormalizeAssetPath(const FString& InPath)
	{
		FSoftObjectPath Path(InPath);
		if (Path.IsNull() || !Path.GetAssetFName().IsNone())
		{
			return Path;
		}
		const FString AssetName = FPackageName::GetLongPackageAssetName(InPath);
		if (AssetName.IsEmpty())
		{
			return FSoftObjectPath();
		}
		return FSoftObjectPath(FTopLevelAssetPath(Path.GetLongPackageFName(), FName(*AssetName)));
	}

	// The asset whose thumbnail the Content Browser shows in place of AssetData's own, named by its CustomThumbnail
	// tag: e.g. a Control Rig module shows its module icon texture rather than a 3D render of the rig. Invalid when
	// the asset has no such tag or the named asset doesn't exist.
	FAssetData FindCustomThumbnailAsset(const FAssetData& AssetData)
	{
		FString TagValue;
		if (!AssetData.GetTagValue(FAssetThumbnailPool::CustomThumbnailTagName, TagValue))
		{
			return FAssetData();
		}
		const FString ObjectPath = FPackageName::ExportTextPathToObjectPath(TagValue);
		if (!FPackageName::IsValidObjectPath(ObjectPath))
		{
			return FAssetData();
		}
		return IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
	}

	bool IsImageCaptureSupported(const FAssetData& AssetData)
	{
		return AssetData.IsInstanceOf<UAnimationAsset>() ||
			AssetData.IsInstanceOf<USkeleton>() ||
			AssetData.IsInstanceOf<UStaticMesh>() ||
			AssetData.IsInstanceOf<USkeletalMesh>() ||
			AssetData.IsInstanceOf<UTexture>() ||
			AssetData.IsInstanceOf<UMaterialInterface>();
	}

	// Encodes a rendered or cached FObjectThumbnail as a PNG FToolsetImage.
	// Returns an error string when the thumbnail has no valid pixel data. Shared by the
	// live-render (CaptureAssetImage) and cached (GetAssetThumbnails) paths.
	TValueOrError<FToolsetImage, FString> ToolsetImageFromObjectThumbnail(const FObjectThumbnail& Thumbnail, bool bForceOpaque)
	{
		if (!Thumbnail.HasValidImageData())
		{
			return MakeError(FString(TEXT("thumbnail image data was empty or malformed")));
		}

		FToolsetImage Image;
		if (!Image.SetFromImageView(Thumbnail.GetImage(), bForceOpaque))
		{
			return MakeError(FString(TEXT("failed to encode thumbnail image")));
		}
		return MakeValue(MoveTemp(Image));
	}

	// An explicit switch rather than a value-for-value cast, so EEditorShowFlagGroup and EShowFlagGroup
	// need not stay aligned. The static_assert trips when ShowFlags.h adds or removes a group, forcing
	// this mapping to be revisited; unmapped values fall back to PostProcess.
	EEditorShowFlagGroup ToEditorShowFlagGroup(EShowFlagGroup Group)
	{
		static_assert(static_cast<int32>(EEditorShowFlagGroup::Custom) + 1 == SFG_Max,
			"EShowFlagGroup changed; update ToEditorShowFlagGroup and EEditorShowFlagGroup to match ShowFlags.h.");
		switch (Group)
		{
		case SFG_Normal:				return EEditorShowFlagGroup::Normal;
		case SFG_Advanced:				return EEditorShowFlagGroup::Advanced;
		case SFG_PostProcess:			return EEditorShowFlagGroup::PostProcess;
		case SFG_CollisionModes:		return EEditorShowFlagGroup::CollisionModes;
		case SFG_Developer:				return EEditorShowFlagGroup::Developer;
		case SFG_Visualize:				return EEditorShowFlagGroup::Visualize;
		case SFG_LightTypes:			return EEditorShowFlagGroup::LightTypes;
		case SFG_LightingComponents:	return EEditorShowFlagGroup::LightingComponents;
		case SFG_LightingFeatures:		return EEditorShowFlagGroup::LightingFeatures;
		case SFG_Lumen:					return EEditorShowFlagGroup::Lumen;
		case SFG_MegaLights:			return EEditorShowFlagGroup::MegaLights;
		case SFG_Nanite:				return EEditorShowFlagGroup::Nanite;
		case SFG_Hidden:				return EEditorShowFlagGroup::Hidden;
		case SFG_Transient:				return EEditorShowFlagGroup::Transient;
		case SFG_Custom:				return EEditorShowFlagGroup::Custom;
		default:						return EEditorShowFlagGroup::PostProcess;
		}
	}

	// Helper that renders an asset thumbnail and resolves a result.
	// Initiates an async load then polls each tick until the asset is loaded and
	// all compilation (assets and shaders) is complete before rendering.
	class FAssetThumbnailCapture : public TSharedFromThis<FAssetThumbnailCapture>
	{
	public:
		explicit FAssetThumbnailCapture(const FString& InAssetPath) :
			AssetPath(InAssetPath),
			Result(NewObject<UToolCallAsyncResultImage>()),
			StartTime(FPlatformTime::Seconds())
		{
		}
		~FAssetThumbnailCapture() = default;

		static TStrongObjectPtr<UToolCallAsyncResultImage> Start(const FString& InAssetPath)
		{
			return MakeShared<FAssetThumbnailCapture>(InAssetPath)->StartCapture();
		}

	private:
		TStrongObjectPtr<UToolCallAsyncResultImage> StartCapture()
		{
			// Initiate async load; the ticker polls for completion.
			StreamableHandle = UAssetManager::Get().GetStreamableManager().RequestAsyncLoad(
				FSoftObjectPath(AssetPath), FStreamableDelegate());
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateLambda(
					[This = AsShared().ToSharedPtr()](float) mutable -> bool
					{
						bool bContinue = This->OnTick();
						if (!bContinue) This.Reset();
						return bContinue;
					}));
			return Result;
		}

		// Returns true to keep ticking, false when done.
		bool OnTick()
		{
			if (FPlatformTime::Seconds() - StartTime > 10.0)
			{
				Result->SetError(FString::Printf(TEXT("Timed out loading asset: %s"), *AssetPath));
				return false;
			}

			// Check to see if asset is loaded.
			TObjectPtr<UObject> Asset = FSoftObjectPath(AssetPath).ResolveObject();
			if (!Asset)
			{
				return true;
			}

			// Poll until asset-level and shader compilation are both complete.
			// This matches what the editor thumbnail system does before rendering.
			const IInterface_AsyncCompilation* AsyncComp =
				Cast<IInterface_AsyncCompilation>(Asset);
			if (AsyncComp && AsyncComp->IsCompiling())
			{
				return true;
			}

			// UMaterialInstance::IsCompiling() only checks the instance's own static
			// permutation resources; check the base material separately.
			if (UMaterialInterface* MatInterface = Cast<UMaterialInterface>(Asset))
			{
				if (MatInterface->IsCompiling())
				{
					return true;
				}
				if (UMaterial* Base = MatInterface->GetMaterial(); Base && Base->IsCompiling())
				{
					return true;
				}
			}
			// Poll for texture async build and mip streaming completion.
			if (UTexture* Texture = Cast<UTexture>(Asset))
			{
				if (!Texture->IsAsyncCacheComplete() || Texture->HasPendingInitOrStreaming())
				{
					return true;
				}
			}

			// All compilation and streaming done. Release the streamable handle and render.
			StreamableHandle.Reset();
			TickerHandle.Reset();
			FlushRenderingCommands();

			FObjectThumbnail NewThumbnail;
			ThumbnailTools::RenderThumbnail(
				Asset,
				ThumbnailTools::DefaultThumbnailSize,
				ThumbnailTools::DefaultThumbnailSize,
				ThumbnailTools::EThumbnailTextureFlushMode::NeverFlush,
				nullptr,
				&NewThumbnail);

			// CaptureAssetImage wants an image with no translucency, which thumbnails can have
			constexpr bool bForceOpaque = true;
			TValueOrError<FToolsetImage, FString> Converted =
				ToolsetImageFromObjectThumbnail(NewThumbnail, bForceOpaque);
			if (Converted.HasValue())
			{
				Result->SetValue(Converted.GetValue());
			}
			else
			{
				Result->SetError(FString::Printf(
					TEXT("Failed to render thumbnail for %s: %s"),
					*Asset->GetPathName(), *Converted.GetError()));
			}
			return false;
		}

		FString AssetPath;
		TStrongObjectPtr<UToolCallAsyncResultImage> Result;
		TSharedPtr<FStreamableHandle> StreamableHandle;
		FTSTicker::FDelegateHandle TickerHandle;
		double StartTime;
	};

	// Reads cached asset thumbnails on the game thread, then PNG-compresses them on background tasks,
	// completing an async array result once every task finishes. Mirrors FAssetThumbnailCapture's
	// ticker-driven lifetime.
	class FAssetThumbnailBatch : public TSharedFromThis<FAssetThumbnailBatch>
	{
	public:
		FAssetThumbnailBatch() :
			Result(NewObject<UToolCallAsyncResultImageArray>())
		{
		}

		static TStrongObjectPtr<UToolCallAsyncResultImageArray> Start(const TArray<FString>& InAssetPaths)
		{
			return MakeShared<FAssetThumbnailBatch>()->StartBatch(InAssetPaths);
		}

	private:
		// One unit of compression work: which output slot it fills and the raw thumbnail to encode.
		struct FEncodeJob
		{
			int32 Index;
			FObjectThumbnail Thumbnail;
		};

		TStrongObjectPtr<UToolCallAsyncResultImageArray> StartBatch(const TArray<FString>& AssetPaths)
		{
			const IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();

			// A missing asset is the most likely failure and costs almost nothing to detect, so fail
			// the whole call up front — before any compression work — rather than returning a partial
			// result.
			TArray<FAssetData> AssetDatas;
			AssetDatas.Reserve(AssetPaths.Num());
			TArray<FString> NotFound;
			for (const FString& AssetPath : AssetPaths)
			{
				const FString ObjectPath = NormalizeAssetPath(AssetPath).ToString();
				FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
				if (!AssetData.IsValid())
				{
					NotFound.Add(AssetPath);
				}
				AssetDatas.Add(MoveTemp(AssetData));
			}
			if (NotFound.Num() > 0)
			{
				Result->SetError(FString::Printf(
					TEXT("GetAssetThumbnails: %d of %d asset(s) not found: %s"),
					NotFound.Num(), AssetPaths.Num(), *FString::Join(NotFound, TEXT(", "))));
				return Result;
			}

			Images.SetNum(AssetPaths.Num());

			// Asset registry and package access are game-thread-only, so read the cached thumbnails
			// here. An asset with no saved thumbnail keeps its empty slot — not a failure.
			for (int32 Index = 0; Index < AssetDatas.Num(); ++Index)
			{
				// Prefer the custom thumbnail, as the Content Browser does; the asset's own thumbnail remains the
				// fallback for when the custom thumbnail asset has none saved, or only an empty placeholder.
				const FAssetData CustomThumbnail = FindCustomThumbnailAsset(AssetDatas[Index]);
				FObjectThumbnail Cached;
				if ((CustomThumbnail.IsValid() && ThumbnailTools::LoadThumbnailFromPackage(CustomThumbnail, Cached) && Cached.HasValidImageData())
					|| ThumbnailTools::LoadThumbnailFromPackage(AssetDatas[Index], Cached))
				{
					EncodeJobs.Add(FEncodeJob{ Index, MoveTemp(Cached) });
				}
			}

			// Empty request, or no asset had a saved thumbnail — nothing to compress.
			if (EncodeJobs.Num() == 0)
			{
				Result->SetValue(MoveTemp(Images));
				return Result;
			}

			// Load the image codec on the game thread so the worker tasks can fetch the already-loaded
			// module safely — modules may only be *loaded* from the game thread.
			FModuleManager::Get().LoadModule(TEXT("ImageWrapper"));

			// PNG-compressing a thumbnail is ~7ms, so compress them on background tasks rather than
			// blocking the game thread. One task per thumbnail benchmarked fastest: the scheduler's
			// per-task cost is negligible next to the compress, and finer granularity keeps more
			// workers busy.
			NumTasks = EncodeJobs.Num();
			for (int32 JobIndex = 0; JobIndex < NumTasks; ++JobIndex)
			{
				// Launch and forget — the scheduler owns the task; completion is tracked via
				// CompletedTasks instead of retained handles (which would be O(N) memory). Capturing
				// JobIndex by value is safe because EncodeJobs and Images are never resized after
				// launch and each task writes only its own slot, so no locking is needed.
				UE::Tasks::Launch(TEXT("GetAssetThumbnails.Encode"),
					[this, JobIndex]
					{
						const FEncodeJob& Job = EncodeJobs[JobIndex];
						// Don't convert thumbnail opacity for general usage.
						constexpr bool bForceOpaque = false;
						TValueOrError<FToolsetImage, FString> Converted =
							ToolsetImageFromObjectThumbnail(Job.Thumbnail, bForceOpaque);
						if (Converted.HasValue())
						{
							Images[Job.Index] = Converted.StealValue();
						}
						// A thumbnail that fails to decode keeps its empty slot — not a failure.
						CompletedTasks.fetch_add(1, std::memory_order_acq_rel);
					});
			}

			// The ticker keeps this batch — and the buffers the tasks write into — alive until every
			// compression task has finished.
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateLambda(
					[This = AsShared().ToSharedPtr()](float) mutable -> bool
					{
						bool bContinue = This->OnTick();
						if (!bContinue) This.Reset();
						return bContinue;
					}));
			return Result;
		}

		// Returns true to keep ticking, false once every compression task has completed. Counting
		// completions rather than scanning task handles keeps the per-tick cost O(1).
		bool OnTick()
		{
			if (CompletedTasks.load(std::memory_order_acquire) < NumTasks)
			{
				return true;
			}
			TickerHandle.Reset();
			Result->SetValue(MoveTemp(Images));
			return false;
		}

		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result;
		TArray<FEncodeJob> EncodeJobs;
		TArray<FToolsetImage> Images;
		FTSTicker::FDelegateHandle TickerHandle;
		// acq_rel increments chain each task's image writes into the count, so when OnTick's
		// acquire-load sees CompletedTasks == NumTasks, every image write is visible to it.
		std::atomic<int32> CompletedTasks{ 0 };
		int32 NumTasks = 0;
	};
}


UToolCallAsyncResultImage* UEditorAppToolset::CaptureAssetImage(const FString& AssetPath)
{
	using namespace UE::AsyncFunctionResult;

	const FString ObjectPath = NormalizeAssetPath(AssetPath).ToString();
	// UE 5.9: a loaded level that was never saved (no asset registry entry) is still a level.
	if (UPackage* LoadedPackage = FindPackage(nullptr, *FSoftObjectPath(ObjectPath).GetLongPackageName());
		LoadedPackage && UWorld::FindWorldInPackage(LoadedPackage))
	{
		return MakeErrorResult<UToolCallAsyncResultImage>(FString::Printf(
			TEXT("CaptureAssetImage does not support levels; use SceneCaptureToolset.CaptureEditorViewport for the current level: %s"),
			*ObjectPath));
	}
	const FAssetData AssetData =
		IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
	if (!AssetData.IsValid())
	{
		return MakeErrorResult<UToolCallAsyncResultImage>(FString::Printf(TEXT("Asset not found: %s"), *ObjectPath));
	}
	if (AssetData.IsInstanceOf<UWorld>())
	{
		return MakeErrorResult<UToolCallAsyncResultImage>(FString::Printf(
			TEXT("CaptureAssetImage does not support levels; use SceneCaptureToolset.CaptureEditorViewport for the current level: %s"),
			*ObjectPath));
	}
	// Render what the Content Browser shows, which is the custom thumbnail asset when the asset has one. A custom
	// thumbnail asset of a type this can't render falls back to the asset itself rather than failing the capture.
	const FAssetData CustomThumbnail = FindCustomThumbnailAsset(AssetData);
	const FAssetData& AssetToRender =
		(CustomThumbnail.IsValid() && IsImageCaptureSupported(CustomThumbnail)) ? CustomThumbnail : AssetData;
	if (!IsImageCaptureSupported(AssetToRender))
	{
		return MakeErrorResult<UToolCallAsyncResultImage>(FString::Printf(
			TEXT("Asset type does not support image capture: %s"), *ObjectPath));
	}
	return FAssetThumbnailCapture::Start(AssetToRender.GetObjectPathString()).Get();
}

UToolCallAsyncResultImageArray* UEditorAppToolset::GetAssetThumbnails(const TArray<FString>& AssetPaths)
{
	return FAssetThumbnailBatch::Start(AssetPaths).Get();
}

TArray<AActor*> UEditorAppToolset::GetSelectedActors()
{
	TArray<AActor*> Result;
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return Result;
	}
	for (FSelectionIterator Iter(*GEditor->GetSelectedActors()); Iter; ++Iter)
	{
		if (AActor* Actor = Cast<AActor>(*Iter))
		{
			Result.Add(Actor);
		}
	}
	return Result;
}

FAssetEditorSelection UEditorAppToolset::GetAssetEditorSelection(UObject* Asset)
{
	FAssetEditorSelection Result;
	if (!Asset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Asset is null."));
		return Result;
	}
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return Result;
	}

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		return Result;
	}

	// Null when the asset is not open in an editor, so there is no editor selection to report.
	IAssetEditorInstance* Editor = AssetEditorSubsystem->FindEditorForAsset(Asset, /*bFocusIfOpen=*/false);
	if (!Editor)
	{
		return Result;
	}

	// Graph and widget selection per editor type. Blueprint, Widget, and Material editors derive from
	// FAssetEditorToolkit, so these downcasts from IAssetEditorInstance are valid. Toolkit is set only
	// in these branches; it stays null for editor instances that are not FAssetEditorToolkit (e.g.
	// UAssetEditor-based editors), guarding the details-panel cast below.
	FGraphPanelSelectionSet SelectedNodes;
	FAssetEditorToolkit* Toolkit = nullptr;
	if (Cast<UWidgetBlueprint>(Asset))
	{
		FWidgetBlueprintEditor* WidgetEditor = static_cast<FWidgetBlueprintEditor*>(Editor);
		Toolkit = WidgetEditor;
		Result.FocusedGraph = WidgetEditor->GetFocusedGraph();
		SelectedNodes = WidgetEditor->GetSelectedNodes();
		for (const FWidgetReference& Ref : WidgetEditor->GetSelectedWidgets())
		{
			if (Ref.IsValid())
			{
				if (UWidget* Template = Ref.GetTemplate())
				{
					Result.SelectedObjects.Add(Template);
				}
			}
		}
	}
	else if (IsOpenInBlueprintEditor(Asset))
	{
		FBlueprintEditor* BlueprintEditor = static_cast<FBlueprintEditor*>(Editor);
		Toolkit = BlueprintEditor;
		Result.FocusedGraph = BlueprintEditor->GetFocusedGraph();
		SelectedNodes = BlueprintEditor->GetSelectedNodes();
	}
	else if (UMaterial* Material = Cast<UMaterial>(Asset))
	{
		IMaterialEditor* MaterialEditor = static_cast<IMaterialEditor*>(Editor);
		Toolkit = MaterialEditor;
		Result.FocusedGraph = Material->MaterialGraph.Get();
		SelectedNodes = MaterialEditor->GetSelectedNodes();
	}
	for (UObject* Node : SelectedNodes)
	{
		if (UEdGraphNode* GraphNode = Cast<UEdGraphNode>(Node))
		{
			Result.SelectedObjects.Add(GraphNode);
		}
	}

	// Objects shown in the editor's details panels (captures selections the graph query misses, e.g.
	// components picked in a Blueprint's components panel).
	if (Toolkit)
	{
		TArray<TSharedRef<SWidget>> DetailsViewWidgets;
		FindDescendantWidgetsOfType(DetailsViewWidgets, Toolkit->GetToolkitHost()->GetParentWidget(), TEXT("SDetailsView"));
		for (const TSharedRef<SWidget>& DetailsWidget : DetailsViewWidgets)
		{
			TSharedRef<IDetailsView> DetailsView = StaticCastSharedRef<IDetailsView>(DetailsWidget);
			for (const TWeakObjectPtr<UObject>& WeakObj : DetailsView->GetSelectedObjects())
			{
				if (UObject* Obj = WeakObj.Get())
				{
					Result.SelectedObjects.AddUnique(Obj);
				}
			}
		}
	}

	return Result;
}

void UEditorAppToolset::SelectAssetEditorObjects(UObject* Asset, const TArray<UObject*>& Objects)
{
	if (!Asset)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Asset is null."));
		return;
	}
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return;
	}

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Asset editor subsystem not found."));
		return;
	}

	IAssetEditorInstance* Editor = AssetEditorSubsystem->FindEditorForAsset(Asset, /*bFocusIfOpen=*/false);
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Asset is not open in an editor."));
		return;
	}

	// Blueprint and Widget editors derive from FBlueprintEditor. The downcasts from IAssetEditorInstance
	// are valid because both derive from FAssetEditorToolkit (see GetAssetEditorSelection).
	FBlueprintEditor* BlueprintEditor = nullptr;
	FWidgetBlueprintEditor* WidgetEditor = nullptr;
	if (Cast<UWidgetBlueprint>(Asset))
	{
		WidgetEditor = static_cast<FWidgetBlueprintEditor*>(Editor);
		BlueprintEditor = WidgetEditor;
	}
	else if (IsOpenInBlueprintEditor(Asset))
	{
		BlueprintEditor = static_cast<FBlueprintEditor*>(Editor);
	}
	else if (Cast<UMaterial>(Asset))
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("Setting selection is not supported for material editors."));
		return;
	}
	else
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("Setting selection is not supported for this asset editor."));
		return;
	}

	// Objects are validated and partitioned before anything is applied, so a bad object leaves the
	// existing selection untouched rather than half-replaced.
	TSet<FWidgetReference> WidgetRefs;
	TArray<UEdGraphNode*> GraphNodes;
	for (UObject* Object : Objects)
	{
		if (UWidget* Widget = Cast<UWidget>(Object); Widget && WidgetEditor)
		{
			WidgetRefs.Add(WidgetEditor->GetReferenceFromTemplate(Widget));
		}
		else if (UEdGraphNode* Node = Cast<UEdGraphNode>(Object))
		{
			if (!BlueprintEditor->IsGraphInCurrentBlueprint(Node->GetGraph()))
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("Node '%s' is not in the blueprint open in this editor."), *Node->GetName()));
				return;
			}
			GraphNodes.Add(Node);
		}
		else
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Cannot select '%s' in a %s editor; expected %s."),
				Object ? *Object->GetName() : TEXT("null"),
				WidgetEditor ? TEXT("widget") : TEXT("blueprint"),
				WidgetEditor ? TEXT("a widget or graph node") : TEXT("a graph node")));
			return;
		}
	}

	// Opened before the selection changes: opening a graph can leave Designer mode, and a failure must
	// not disturb the existing selection.
	TMap<UEdGraph*, TSharedRef<SGraphEditor>> GraphEditors;
	for (UEdGraphNode* Node : GraphNodes)
	{
		UEdGraph* Graph = Node->GetGraph();
		if (GraphEditors.Contains(Graph))
		{
			continue;
		}
		TSharedPtr<SGraphEditor> GraphEditor = BlueprintEditor->OpenGraphAndBringToFront(Graph, /*bSetFocus=*/false);
		if (!GraphEditor.IsValid())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Could not open a graph editor for graph '%s'."), *Graph->GetName()));
			return;
		}
		GraphEditors.Add(Graph, GraphEditor.ToSharedRef());
	}

	if (WidgetEditor)
	{
		WidgetEditor->SelectWidgets(WidgetRefs, /*bAppendOrToggle=*/false);
	}
	BlueprintEditor->ClearSelectionStateFor(FBlueprintEditor::SelectionState_Graph);
	for (UEdGraphNode* Node : GraphNodes)
	{
		GraphEditors.FindChecked(Node->GetGraph())->SetNodeSelection(Node, /*bSelect=*/true);
	}
}

TArray<FString> UEditorAppToolset::GetSelectedOutlinerFolders()
{
	TArray<FString> Result;
	FLevelEditorModule* LevelEditorModule =
		FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor"));
	if (!LevelEditorModule)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("LevelEditor module is not loaded."));
		return Result;
	}
	TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule->GetFirstLevelEditor();
	if (!LevelEditor.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No level editor is open."));
		return Result;
	}

	// Up to four outliners can be docked side-by-side and simultaneously visible;
	// union across all of them so the agent doesn't quietly drop selections in
	// secondary outliners the user can see.
	for (const TWeakPtr<ISceneOutliner>& WeakOutliner : LevelEditor->GetAllSceneOutliners())
	{
		TSharedPtr<ISceneOutliner> Outliner = WeakOutliner.Pin();
		if (!Outliner.IsValid())
		{
			continue;
		}
		FSceneOutlinerItemSelection Selection(Outliner->GetTree().GetSelectedItems());
		TArray<FFolderTreeItem*> FolderItems;
		Selection.Get<FFolderTreeItem>(FolderItems);
		for (const FFolderTreeItem* FolderItem : FolderItems)
		{
			if (FolderItem)
			{
				Result.AddUnique(FolderItem->GetPath().ToString());
			}
		}
	}
	return Result;
}

void UEditorAppToolset::SelectOutlinerFolders(const TArray<FString>& FolderPaths)
{
	FLevelEditorModule* LevelEditorModule =
		FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor"));
	if (!LevelEditorModule)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("LevelEditor module is not loaded."));
		return;
	}
	TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule->GetFirstLevelEditor();
	if (!LevelEditor.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No level editor is open."));
		return;
	}

	TSet<FName> RequestedPaths;
	RequestedPaths.Reserve(FolderPaths.Num());
	for (const FString& Path : FolderPaths)
	{
		RequestedPaths.Add(FName(*Path));
	}

	TSet<FName> MatchedPaths;
	for (const TWeakPtr<ISceneOutliner>& WeakOutliner : LevelEditor->GetAllSceneOutliners())
	{
		TSharedPtr<ISceneOutliner> Outliner = WeakOutliner.Pin();
		if (!Outliner.IsValid())
		{
			continue;
		}

		// Snapshot non-folder selections so we don't clobber actor selection as
		// a side effect of replacing the outliner's tree selection.
		TSet<FSceneOutlinerTreeItemID> PreservedIDs;
		for (const FSceneOutlinerTreeItemPtr& Item : Outliner->GetTree().GetSelectedItems())
		{
			if (Item.IsValid() && !Item->IsA<FFolderTreeItem>())
			{
				PreservedIDs.Add(Item->GetID());
			}
		}

		Outliner->SetSelection([&RequestedPaths, &MatchedPaths, &PreservedIDs](ISceneOutlinerTreeItem& Item)
		{
			if (FFolderTreeItem* Folder = Item.CastTo<FFolderTreeItem>())
			{
				const FName Path = Folder->GetPath();
				if (RequestedPaths.Contains(Path))
				{
					MatchedPaths.Add(Path);
					return true;
				}
				return false;
			}
			return PreservedIDs.Contains(Item.GetID());
		});
	}

	TArray<FString> NotFound;
	for (const FName& Requested : RequestedPaths)
	{
		if (!MatchedPaths.Contains(Requested))
		{
			NotFound.Add(Requested.ToString());
		}
	}
	if (!NotFound.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Folder(s) not found in any outliner: %s"),
			*FString::Join(NotFound, TEXT(", "))));
	}
}

void UEditorAppToolset::SelectActors(const TArray<AActor*>& Actors, bool bSelectSelectionParents)
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return;
	}
	USelection* Selection = GEditor->GetSelectedActors();
	Selection->Modify();
	Selection->BeginBatchSelectOperation();
	GEditor->SelectNone(false, true, false);
	for (AActor* Actor : Actors)
	{
		if (Actor)
		{
			// SelectActor ignores an actor with a selection parent.
			AActor* SelectionParent = bSelectSelectionParents ? Actor->GetRootSelectionParent() : nullptr;
			GEditor->SelectActor(SelectionParent ? SelectionParent : Actor, true, false);
		}
	}
	Selection->EndBatchSelectOperation();
	GEditor->NoteSelectionChange();
}

FTransform UEditorAppToolset::GetCameraTransform()
{
	if (!GCurrentLevelEditingViewportClient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("There is no current level camera."));
		return FTransform::Identity;
	}
	return FTransform(
		GCurrentLevelEditingViewportClient->GetViewRotation(),
		GCurrentLevelEditingViewportClient->GetViewLocation());
}

void UEditorAppToolset::SetCameraTransform(TOptional<FVector> Translation, TOptional<FRotator> Rotation)
{
	if (!GCurrentLevelEditingViewportClient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("There is no current level camera."));
		return;
	}
	if (!Translation.IsSet() && !Rotation.IsSet())
	{
		return;
	}
	// TransitionToLocation with bInstant=true sets the position AND cancels any
	// in-flight camera lerp (e.g. from a recent FocusOnActors call) — without this,
	// the next tick's UpdateTransition would keep moving the camera toward the
	// previous focus target. It's done even when only the rotation is set, with the
	// current position, so that still holds.
	GCurrentLevelEditingViewportClient->GetViewTransform().TransitionToLocation(
		Translation.Get(GCurrentLevelEditingViewportClient->GetViewLocation()), nullptr, /*bInstant=*/true);
	if (Rotation.IsSet())
	{
		GCurrentLevelEditingViewportClient->SetViewRotation(Rotation.GetValue());
	}
}

void UEditorAppToolset::FocusOnActors(const TArray<AActor*>& Actors)
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return;
	}
	if (GEditor->PlayWorld)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("FocusOnActors is not supported during PIE."));
		return;
	}

	GEditor->MoveViewportCamerasToActor(Actors, true);
}

void UEditorAppToolset::ShowObject(UObject* Object)
{
	if (!Object)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Object is null."));
		return;
	}
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return;
	}
	// A class, its default object, and what they own, such as a default subobject, a component template or a child actor
	// template, hold a Blueprint's defaults. They aren't assets or in a level, so they are shown in the Blueprint's editor.
	const UClass* OwningClass = nullptr;
	for (const UObject* Outer = Object; Outer && !OwningClass; Outer = Outer->GetOuter())
	{
		if (Outer->HasAnyFlags(RF_ClassDefaultObject))
		{
			OwningClass = Outer->GetClass();
		}
		else if (const UClass* Class = Cast<UClass>(Outer))
		{
			OwningClass = Class;
		}
	}
	if (OwningClass)
	{
		UBlueprint* Blueprint = UBlueprint::GetBlueprintFromClass(OwningClass);
		if (!Blueprint)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s is part of a native class, which has no editor."), *Object->GetPathName()));
			return;
		}
		if (!GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Blueprint))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to open editor for asset: %s"), *Blueprint->GetPathName()));
		}
		return;
	}
	// The shared helper, which assistant links also use, reveals the map for anything in it, so actors are framed here.
	if (AActor* Actor = Cast<AActor>(Object))
	{
		// An actor in an asset editor's preview world or in PIE isn't in the level the viewport shows.
		if (Actor->GetWorld() != GEditor->GetEditorWorldContext().World())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s is not in the editor's level, so it can't be framed."), *Actor->GetPathName()));
			return;
		}
		// Framing an actor in a hidden level shows a modal warning, which would block the tool call.
		if (!FLevelUtils::IsLevelVisible(Actor->GetLevel()))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s is in a hidden level, so it can't be framed."), *Actor->GetPathName()));
			return;
		}
		// FocusOnActors moves only the active level viewport, and does nothing without one.
		if (!GCurrentLevelEditingViewportClient)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("No level viewport is open, so %s can't be framed."), *Actor->GetPathName()));
			return;
		}
		FocusOnActors({ Actor });
		return;
	}
	FString FailureReason;
	if (!UE::Editor::ShowObject(FSoftObjectPath(Object), &FailureReason))
	{
		UKismetSystemLibrary::RaiseScriptError(FailureReason);
	}
}

FVector UEditorAppToolset::GetPivotLocation()
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return FVector::ZeroVector;
	}
	return GEditor->GetPivotLocation();
}

void UEditorAppToolset::SetPivotLocation(const FVector& Location, bool bSnapToGrid)
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return;
	}
	GEditor->SetPivot(Location, bSnapToGrid, /*bIgnoreAxis=*/true, /*bAssignPivot=*/false);
}

TArray<AActor*> UEditorAppToolset::GetVisibleActors()
{
	TArray<AActor*> Result;
	if (!GEditor || !GCurrentLevelEditingViewportClient || !GCurrentLevelEditingViewportClient->Viewport)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return Result;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No world to query."));
		return Result;
	}
	FLevelEditorViewportClient* LevelVC = GCurrentLevelEditingViewportClient;
	FSceneViewFamily ViewFamily(FSceneViewFamily::ConstructionValues(
		LevelVC->Viewport, LevelVC->GetScene(), LevelVC->EngineShowFlags)
		.SetRealtimeUpdate(LevelVC->IsRealtime()));
	const TSharedPtr<FSceneView> SceneView = MakeShareable<>(LevelVC->CalcSceneView(&ViewFamily));
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const FBox Box = It->GetComponentsBoundingBox(/*bNonColliding=*/true);
		const bool bInFrustum = Box.IsValid
			? SceneView->ViewFrustum.IntersectBox(Box.GetCenter(), Box.GetExtent())
			: SceneView->ViewFrustum.IntersectSphere(It->GetActorLocation(), 0.f);
		if (bInFrustum)
		{
			Result.Add(*It);
		}
	}
	return Result;
}

FVector2D UEditorAppToolset::WorldPosToScreenCoords(FVector Position)
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return FVector2D::ZeroVector;
	}
	UUnrealEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();
	check(Subsystem);
	FVector2D ScreenCoords;
	if (!Subsystem->WorldToScreen(Position, ScreenCoords))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Unable to convert position into screen space."));
		return FVector2D::ZeroVector;
	}
	FIntPoint Size;
	if (!Subsystem->GetLevelViewportSize(Size))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Unable to retrieve viewport size."));
		return FVector2D::ZeroVector;
	}
	return FVector2D(ScreenCoords.X / Size.X, ScreenCoords.Y / Size.Y);
}

FVector UEditorAppToolset::ScreenCoordsToWorld(FVector2D Coords, float TraceDistance)
{
	if (Coords.X < 0 || Coords.X > 1 || Coords.Y < 0 || Coords.Y > 1)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Invalid viewport coords (%f, %f)."), Coords.X, Coords.Y));
		return FVector::ZeroVector;
	}
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return FVector::ZeroVector;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No world to query."));
		return FVector::ZeroVector;
	}
	UUnrealEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();
	check(Subsystem);
	FIntPoint Size;
	if (!Subsystem->GetLevelViewportSize(Size))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Unable to retrieve viewport size."));
		return FVector::ZeroVector;
	}
	FVector Origin, Direction;
	const FVector2D PixelCoords(Coords.X * Size.X, Coords.Y * Size.Y);
	if (!Subsystem->ScreenToWorld(PixelCoords, Origin, Direction))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Unable to convert screen coordinates into world space."));
		return FVector::ZeroVector;
	}
	FHitResult HitResult;
	TArray<AActor*> ActorsToIgnore;
	const bool bHit = UKismetSystemLibrary::LineTraceSingle(
		World,
		Origin,
		Origin + Direction * TraceDistance,
		ETraceTypeQuery::TraceTypeQuery1,
		true,
		ActorsToIgnore,
		EDrawDebugTrace::None,
		HitResult,
		true);
	if (!bHit)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Unable to find a solid surface at the given screen coordinates."));
		return FVector::ZeroVector;
	}
	return HitResult.Location;
}

TArray<FString> UEditorAppToolset::GetSelectedAssets()
{
	FContentBrowserModule& ContentBrowserModule =
		FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	TArray<FAssetData> AssetData;
	ContentBrowserModule.Get().GetAllSelectedAssets(AssetData);
	TArray<FString> Result;
	for (const FAssetData& Data : AssetData)
	{
		Result.Add(Data.GetSoftObjectPath().ToString());
	}
	return Result;
}

UAsyncFunctionResultVoid* UEditorAppToolset::SelectAssets(const TArray<FString>& AssetPaths)
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();

	IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	TSet<FName> ExpectedPackages;
	for (const FString& Path : AssetPaths)
	{
		// Accept either /Pkg.Asset (canonical) or bare /Pkg form; ObjectPathToPackageName
		// returns the input unchanged when no '.' separator is present.
		const FString PackageName = FPackageName::ObjectPathToPackageName(Path);
		TArray<FAssetData> Found;
		AssetRegistry.GetAssetsByPackageName(FName(*PackageName), Found);
		if (Found.Num() > 0)
		{
			ExpectedPackages.Add(Found[0].PackageName);
		}
	}

	UEditorAssetLibrary::SyncBrowserToObjects(AssetPaths);

	// Selection is applied asynchronously by the content browser. Poll each tick
	// until all expected assets appear in the selection or the timeout elapses.
	TStrongObjectPtr<UAsyncFunctionResultVoid> StrongResult(Result);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[StrongResult, ExpectedPackages, StartTime = FPlatformTime::Seconds()](float) mutable -> bool
		{
			FContentBrowserModule& CBModule =
				FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
			TArray<FAssetData> SelectedAssets;
			CBModule.Get().GetAllSelectedAssets(SelectedAssets);
			TSet<FName> SelectedPackages;
			for (const FAssetData& Data : SelectedAssets)
			{
				SelectedPackages.Add(Data.PackageName);
			}
			bool bAllSelected = true;
			for (const FName& Expected : ExpectedPackages)
			{
				if (!SelectedPackages.Contains(Expected))
				{
					bAllSelected = false;
					break;
				}
			}
			if (bAllSelected)
			{
				StrongResult->SetCompleted();
				StrongResult.Reset();
				return false;
			}
			const float MaxSelectionTime = 5.f;
			if (FPlatformTime::Seconds() - StartTime > MaxSelectionTime)
			{
				StrongResult->SetError(TEXT("Timed out waiting for asset selection."));
				StrongResult.Reset();
				return false;
			}
			return true; // keep polling
		}));

	return Result;
}

FString UEditorAppToolset::GetContentBrowserPath()
{
	FContentBrowserModule& ContentBrowserModule =
		FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	const FContentBrowserItemPath CurrentPath = ContentBrowserModule.Get().GetCurrentPath();
	return CurrentPath.HasInternalPath() ? CurrentPath.GetInternalPathString() : FString();
}

void UEditorAppToolset::SetContentBrowserPath(const FString& Path)
{
	FContentBrowserModule& ContentBrowserModule =
		FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	ContentBrowserModule.Get().SetSelectedPaths({Path});
	const FString ResultPath = UEditorAppToolset::GetContentBrowserPath();
	if (ResultPath != Path)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to navigate content browser to '%s': ended up at '%s'."),
			*Path, *ResultPath));
	}
}

void UEditorAppToolset::OpenEditorForAsset(const FString& AssetPath)
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return;
	}
	const FString ObjectPath = NormalizeAssetPath(AssetPath).ToString();
	UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath);
	if (!Asset)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("%s is not a valid asset path."), *AssetPath));
		return;
	}
	// Opening a World reloads the level from disk via a full MAP LOAD. When it is already the
	// current editor world, that reload silently discards unsaved changes and can fatally fail the
	// map-load GC leak check if anything still references the outgoing world, so treat it as a no-op.
	// This guard lives here rather than in UAssetEditorSubsystem::OpenEditorForAsset on purpose: that
	// method also backs Content Browser activation, whose reload-on-double-click of the open world is
	// intended behavior. Guarding the subsystem regressed that path, so keep the no-op local to this tool.
	if (const UWorld* World = Cast<UWorld>(Asset); World && World == GEditor->GetEditorWorldContext().World())
	{
		return;
	}
	UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	check(Subsystem);
	if (!Subsystem->OpenEditorForAsset(Asset))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Failed to open editor for asset: %s"), *AssetPath));
	}
}

int32 UEditorAppToolset::CloseEditorForAsset(
	const FString& AssetPath, const EEditorCloseUnsavedChanges UnsavedChanges)
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return 0;
	}
	const FString ObjectPath = NormalizeAssetPath(AssetPath).ToString();
	UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath);
	if (!Asset)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("%s is not a valid asset path."), *AssetPath));
		return 0;
	}
	UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	check(Subsystem);
	if (Subsystem->FindEditorsForAssetAndSubObjects(Asset).IsEmpty())
	{
		return 0;
	}

	// Resolve unsaved changes before closing so a failure leaves the editor open.
	if (Asset->GetPackage()->IsDirty())
	{
		switch (UnsavedChanges)
		{
		case EEditorCloseUnsavedChanges::Fail:
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("%s has unsaved changes. Choose Save or Discard to close its editor."), *AssetPath));
			return 0;
		case EEditorCloseUnsavedChanges::Save:
			if (!UEditorAssetLibrary::SaveLoadedAsset(Asset, /*bOnlyIfIsDirty=*/ true))
			{
				UKismetSystemLibrary::RaiseScriptError(
					FString::Printf(TEXT("Failed to save %s, so its editor was not closed."), *AssetPath));
				return 0;
			}
			break;
		case EEditorCloseUnsavedChanges::Discard:
			break;
		}
	}

	return Subsystem->CloseAllEditorsForAsset(Asset);
}

TArray<FString> UEditorAppToolset::GetOpenAssets()
{
	TArray<FString> Result;
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return Result;
	}
	UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	check(Subsystem);
	for (UObject* Asset : Subsystem->GetAllEditedAssets())
	{
		if (Asset)
		{
			Result.Add(Asset->GetPathName());
		}
	}
	return Result;
}

namespace
{
	// Returns nullptr (and raises a script error) if the CollectionManager module isn't loaded.
	ICollectionContainer* GetProjectCollectionContainer()
	{
		if (!FCollectionManagerModule::IsModuleAvailable())
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("CollectionManager module is not loaded."));
			return nullptr;
		}
		return &FCollectionManagerModule::GetModule().Get().GetProjectCollectionContainer().Get();
	}

	ECollectionShareType::Type ToEngineShareType(ECollectionScriptingShareType InShare)
	{
		switch (InShare)
		{
		case ECollectionScriptingShareType::Local:   return ECollectionShareType::CST_Local;
		case ECollectionScriptingShareType::Private: return ECollectionShareType::CST_Private;
		case ECollectionScriptingShareType::Shared:  return ECollectionShareType::CST_Shared;
		}
		checkNoEntry();
		return ECollectionShareType::CST_Local;
	}

	// System collections are engine-managed and not part of the scripting enum; callers should
	// filter them out before calling this.
	ECollectionScriptingShareType FromEngineShareType(ECollectionShareType::Type InType)
	{
		switch (InType)
		{
		case ECollectionShareType::CST_Local:   return ECollectionScriptingShareType::Local;
		case ECollectionShareType::CST_Private: return ECollectionScriptingShareType::Private;
		case ECollectionShareType::CST_Shared:  return ECollectionScriptingShareType::Shared;
		default: break;
		}
		checkNoEntry();
		return ECollectionScriptingShareType::Local;
	}

}

TArray<FContentBrowserCollectionInfo> UEditorAppToolset::ListCollections()
{
	TArray<FContentBrowserCollectionInfo> Result;
	ICollectionContainer* Container = GetProjectCollectionContainer();
	if (!Container)
	{
		return Result;
	}

	TArray<FCollectionNameType> Collections;
	Container->GetCollections(Collections);
	Result.Reserve(Collections.Num());
	for (const FCollectionNameType& Collection : Collections)
	{
		// System collections are engine-managed and not representable in
		// ECollectionScriptingShareType; skip them.
		if (Collection.Type == ECollectionShareType::CST_System)
		{
			continue;
		}

		FContentBrowserCollectionInfo Info;
		Info.Name = Collection.Name.ToString();
		Info.ShareType = FromEngineShareType(Collection.Type);
		Result.Add(MoveTemp(Info));
	}
	return Result;
}

TArray<FString> UEditorAppToolset::GetCollectionAssets(const FContentBrowserCollectionInfo& Collection)
{
	TArray<FString> Result;
	ICollectionContainer* Container = GetProjectCollectionContainer();
	if (!Container)
	{
		return Result;
	}

	const ECollectionShareType::Type EngineShareType = ToEngineShareType(Collection.ShareType);
	const FName Name(*Collection.Name);
	if (!Container->CollectionExists(Name, EngineShareType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Collection not found: '%s' (%s)"), *Collection.Name,
			ECollectionShareType::ToString(EngineShareType)));
		return Result;
	}
	TArray<FSoftObjectPath> AssetPaths;
	Container->GetAssetsInCollection(Name, EngineShareType, AssetPaths);
	Result.Reserve(AssetPaths.Num());
	for (const FSoftObjectPath& Path : AssetPaths)
	{
		Result.Add(Path.ToString());
	}
	return Result;
}

void UEditorAppToolset::CreateCollection(const FString& CollectionName, ECollectionScriptingShareType ShareType)
{
	ICollectionContainer* Container = GetProjectCollectionContainer();
	if (!Container) return;

	FText Error;
	if (!Container->CreateCollection(FName(*CollectionName), ToEngineShareType(ShareType),
		ECollectionStorageMode::Static, &Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.ToString());
	}
}

void UEditorAppToolset::DestroyCollection(const FContentBrowserCollectionInfo& Collection)
{
	ICollectionContainer* Container = GetProjectCollectionContainer();
	if (!Container) return;

	FText Error;
	if (!Container->DestroyCollection(FName(*Collection.Name), ToEngineShareType(Collection.ShareType), &Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.ToString());
	}
}

void UEditorAppToolset::AddAssetsToCollection(const FContentBrowserCollectionInfo& Collection, const TArray<FString>& AssetPaths)
{
	ICollectionContainer* Container = GetProjectCollectionContainer();
	if (!Container) return;

	const ECollectionShareType::Type EngineShareType = ToEngineShareType(Collection.ShareType);
	const FName Name(*Collection.Name);
	if (!Container->CollectionExists(Name, EngineShareType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Collection not found: '%s' (%s)"), *Collection.Name,
			ECollectionShareType::ToString(EngineShareType)));
		return;
	}

	// Filter to items not already in the collection: the engine treats "all items
	// already present" as a failure, but for the agent that's the desired-state-met
	// case and should be a no-op.
	TArray<FSoftObjectPath> ToAdd;
	ToAdd.Reserve(AssetPaths.Num());
	for (const FString& Path : AssetPaths)
	{
		FSoftObjectPath Obj = NormalizeAssetPath(Path);
		if (!Container->IsObjectInCollection(Obj, Name, EngineShareType))
		{
			ToAdd.Add(MoveTemp(Obj));
		}
	}
	if (ToAdd.IsEmpty()) return;

	FText Error;
	if (!Container->AddToCollection(Name, EngineShareType, ToAdd, /*OutNumAdded=*/nullptr, &Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.ToString());
	}
}

void UEditorAppToolset::RemoveAssetsFromCollection(const FContentBrowserCollectionInfo& Collection, const TArray<FString>& AssetPaths)
{
	ICollectionContainer* Container = GetProjectCollectionContainer();
	if (!Container) return;

	const ECollectionShareType::Type EngineShareType = ToEngineShareType(Collection.ShareType);
	const FName Name(*Collection.Name);
	if (!Container->CollectionExists(Name, EngineShareType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Collection not found: '%s' (%s)"), *Collection.Name,
			ECollectionShareType::ToString(EngineShareType)));
		return;
	}

	// Filter to items currently in the collection: removing items that aren't there
	// is the desired-state-met case and should be a no-op rather than an error.
	TArray<FSoftObjectPath> ToRemove;
	ToRemove.Reserve(AssetPaths.Num());
	for (const FString& Path : AssetPaths)
	{
		FSoftObjectPath Obj = NormalizeAssetPath(Path);
		if (Container->IsObjectInCollection(Obj, Name, EngineShareType))
		{
			ToRemove.Add(MoveTemp(Obj));
		}
	}
	if (ToRemove.IsEmpty()) return;

	FText Error;
	if (!Container->RemoveFromCollection(Name, EngineShareType, ToRemove, /*OutNumRemoved=*/nullptr, &Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.ToString());
	}
}

/**
 * Re-renders every visible editor viewport so a subsequent capture reflects current scene state.
 *
 * Slate's screenshot path redraws the window, but that only recomposites each viewport's existing
 * render target - the 3D scene itself is only re-rendered by UpdateSingleViewportClient. Without
 * this, a capture taken while the editor is backgrounded (or of a non-realtime viewport) returns
 * whatever was last drawn, which can be arbitrarily stale.
 */
static void RedrawVisibleEditorViewports()
{
	if (!GEditor)
	{
		return;
	}

	// GetAllViewportClients() returns a reference to the live array; UpdateSingleViewportClient can
	// tick level streaming and so mutate it, so iterate a copy.
	TArray<FEditorViewportClient*> ViewportClients = GEditor->GetAllViewportClients();
	for (FEditorViewportClient* ViewportClient : ViewportClients)
	{
		if (!ViewportClient || !ViewportClient->Viewport || !ViewportClient->IsVisible())
		{
			continue;
		}

		constexpr bool bForceChildViewportRedraw = false;
		constexpr bool bInvalidateHitProxies = false;
		ViewportClient->Invalidate(bForceChildViewportRedraw, bInvalidateHitProxies);

		constexpr bool bAllowNonRealtimeViewportToDraw = true;
		constexpr bool bLinkedOrthoMovement = false;
		GEditor->UpdateSingleViewportClient(ViewportClient, bAllowNonRealtimeViewportToDraw, bLinkedOrthoMovement);
	}

	// UpdateSingleViewportClient enqueues render commands; the screenshot reads back the render
	// target, so the scene draws must have landed before Slate's readback is issued.
	FlushRenderingCommands();
}

FToolsetImage UEditorAppToolset::CaptureEditorImage()
{
	// Under -nullrhi FSlateNullRenderer returns zero-filled screenshots, which would composite into an all-black image.
	if (!FApp::CanEverRender())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT(
			"CaptureEditorImage needs rendering, and this process renders nothing (it runs with -nullrhi, or as a server or commandlet). "
			"Restart the editor without -nullrhi (add -RenderOffscreen to run without a visible window), "
			"or use SlateInspectorToolset's Snapshot to read the widget tree."));
		return FToolsetImage{};
	}

	RedrawVisibleEditorViewports();

	// Capture every visible Slate window (main window, asset editors, detached panels, etc.)
	// back-to-front, then composite them into a single image using their screen positions.
	struct FCapturedWindow
	{
		FSlateRect ScreenRect;
		TArray<FColor> Colors;
		FIntVector Size;
	};

	TArray<TSharedRef<SWindow>> Windows;
	FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);

	TArray<FCapturedWindow> Captured;
	float MinX = TNumericLimits<float>::Max();
	float MinY = TNumericLimits<float>::Max();
	float MaxX = TNumericLimits<float>::Lowest();
	float MaxY = TNumericLimits<float>::Lowest();

	for (const TSharedRef<SWindow>& Window : Windows)
	{
		FCapturedWindow& Entry = Captured.AddDefaulted_GetRef();
		Entry.ScreenRect = Window->GetRectInScreen();
		if (!FSlateApplication::Get().TakeScreenshot(Window, Entry.Colors, Entry.Size) ||
			Entry.Colors.IsEmpty())
		{
			Captured.Pop();
			continue;
		}
		MinX = FMath::Min(MinX, Entry.ScreenRect.Left);
		MinY = FMath::Min(MinY, Entry.ScreenRect.Top);
		MaxX = FMath::Max(MaxX, Entry.ScreenRect.Left + Entry.Size.X);
		MaxY = FMath::Max(MaxY, Entry.ScreenRect.Top + Entry.Size.Y);
	}

	if (Captured.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to capture any editor windows."));
		return FToolsetImage{};
	}

	const FIntPoint TotalSize(
		FMath::Max(1, FMath::RoundToInt(MaxX - MinX)),
		FMath::Max(1, FMath::RoundToInt(MaxY - MinY)));

	// Blit each window into the canvas at its screen-relative offset, back-to-front.
	TArray<FColor> Canvas;
	Canvas.SetNumZeroed(TotalSize.X * TotalSize.Y);
	for (const FCapturedWindow& Win : Captured)
	{
		const int32 OffsetX = FMath::RoundToInt(Win.ScreenRect.Left - MinX);
		const int32 OffsetY = FMath::RoundToInt(Win.ScreenRect.Top - MinY);
		for (int32 Row = 0; Row < Win.Size.Y; ++Row)
		{
			const int32 CanvasY = OffsetY + Row;
			if (CanvasY < 0 || CanvasY >= TotalSize.Y) continue;
			const int32 SrcX0 = FMath::Max(0, -OffsetX);
			const int32 SrcX1 = FMath::Min(Win.Size.X, TotalSize.X - OffsetX);
			if (SrcX0 >= SrcX1) continue;
			FMemory::Memcpy(
				&Canvas[CanvasY * TotalSize.X + OffsetX + SrcX0],
				&Win.Colors[Row * Win.Size.X + SrcX0],
				(SrcX1 - SrcX0) * sizeof(FColor));
		}
	}

	FIntPoint Dimensions = TotalSize;
	TArray<FColor> ScaledPixels;
	const int32 MaxImageSize = 1280;
	if (Dimensions.X > MaxImageSize || Dimensions.Y > MaxImageSize)
	{
		const float Scale = (Dimensions.X >= Dimensions.Y)
			? (float)MaxImageSize / Dimensions.X
			: (float)MaxImageSize / Dimensions.Y;
		const FIntPoint Scaled(
			FMath::Max(1, (int32)(Dimensions.X * Scale)),
			FMath::Max(1, (int32)(Dimensions.Y * Scale)));
		ScaledPixels.SetNumUninitialized(Scaled.X * Scaled.Y);
		for (int32 Y = 0; Y < Scaled.Y; ++Y)
		{
			for (int32 X = 0; X < Scaled.X; ++X)
			{
				ScaledPixels[Y * Scaled.X + X] =
					Canvas[(int32)(Y / Scale) * Dimensions.X + (int32)(X / Scale)];
			}
		}
		Dimensions = Scaled;
	}

	constexpr bool bForceOpaque = true;
	FToolsetImage Image;
	const TArray<FColor>& Final = ScaledPixels.Num() > 0 ? ScaledPixels : Canvas;
	if (!Image.SetFromImageView(FImageView(Final.GetData(), Dimensions.X, Dimensions.Y), bForceOpaque))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to encode editor screenshot."));
		return FToolsetImage{};
	}
	return Image;
}

UE::EditorToolset::EPIEStartupStatus UE::EditorToolset::FPIEStartupState::Tick(double Now, bool bHasSession, bool bHasWorld)
{
	if (!bHasSession)
	{
		Phase = EPIEStartupPhase::Requested;
	}
	else
	{
		Phase = bPostStarted && bHasWorld ? EPIEStartupPhase::WarmingUp : EPIEStartupPhase::Starting;
	}

	// Phase changes must not extend the deadline.
	if (Now - RequestTime > TimeoutSeconds)
	{
		return EPIEStartupStatus::TimedOut;
	}

	// Queued requests may have no session or world yet.
	if (!bPostStarted)
	{
		return EPIEStartupStatus::Waiting;
	}

	// Require a live session through startup, login, and warmup.
	if (!bHasSession)
	{
		return EPIEStartupStatus::Ended;
	}

	// Local worlds normally exist here; online login can defer creation.
	if (!bHasWorld)
	{
		return EPIEStartupStatus::Waiting;
	}

	// Warmup excludes time spent waiting for a world.
	if (!WarmupStartTime.IsSet())
	{
		WarmupStartTime = Now;
	}

	return Now - WarmupStartTime.GetValue() < WarmupSeconds
		? EPIEStartupStatus::Waiting : EPIEStartupStatus::Ready;
}

namespace
{
	// A session that outlives the wait keeps loading, so the agent has to know not to start another one.
	const TCHAR* GetStartupTimeoutError(UE::EditorToolset::EPIEStartupPhase Phase)
	{
		switch (Phase)
		{
		case UE::EditorToolset::EPIEStartupPhase::Requested:
			return TEXT("Timed out waiting for PIE to start.");
		case UE::EditorToolset::EPIEStartupPhase::Starting:
			return TEXT("PIE is still starting: a play session exists, but it had not finished starting when the wait ran out. Do not call StartPIE again. The editor can refuse or not answer tool calls while PIE loads; wait and retry them.");
		case UE::EditorToolset::EPIEStartupPhase::WarmingUp:
			return TEXT("PIE started, but the wait ran out before it settled, so it may still be loading. The session is running; do not call StartPIE again. The editor can refuse or not answer tool calls while PIE loads; wait and retry them.");
		}

		checkNoEntry();
		return TEXT("");
	}

	/**
	 * Completes StartPIE after startup and warmup. Local single-player worlds normally exist
	 * at OnPostStarted; deferred online login adds a wait for world creation.
	 * The core ticker works without a world and owns this watcher until completion.
	 * The watcher retains the result; its weak startup binding is removed on destruction.
	 */
	class FPIEStartupWatcher : public TSharedFromThis<FPIEStartupWatcher>
	{
	public:
		FPIEStartupWatcher(double RequestTime, double WarmupSeconds, double TimeoutSeconds)
			: StartupState(RequestTime, WarmupSeconds, TimeoutSeconds)
		{
		}

		static void Start(TNotNull<UAsyncFunctionResultVoid*> InResult, double InWarmupSeconds, double InTimeoutSeconds)
		{
			TSharedRef<FPIEStartupWatcher> Watcher = MakeShared<FPIEStartupWatcher>(FPlatformTime::Seconds(), InWarmupSeconds, InTimeoutSeconds);
			Watcher->Result = TStrongObjectPtr<UAsyncFunctionResultVoid>(InResult);
			Watcher->PIEFailedHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
				UE::Editor::PIE::OnStartupFailed,
				UE::Editor::PIE::OnStartupFailed.AddLambda(
					[WeakWatcher = Watcher->AsWeak()](const FText& FailureReason)
					{
						if (TSharedPtr<FPIEStartupWatcher> Pinned = WeakWatcher.Pin())
						{
							if (Pinned->StartupFailure.IsEmpty())
							{
								Pinned->StartupFailure = FailureReason.ToString();
							}
						}
					}));

			// Subscribe before kicking the play request to avoid missing the event.
			Watcher->PIEStartedHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
				UE::Editor::PIE::OnPostStarted,
				UE::Editor::PIE::OnPostStarted.AddLambda(
					[WeakWatcher = Watcher->AsWeak()](const bool /*bIsSimulating*/) mutable
					{
						if (TSharedPtr<FPIEStartupWatcher> Pinned = WeakWatcher.Pin())
						{
							Pinned->StartupState.OnPostStarted();
						}
					}));

			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[This = Watcher.ToSharedPtr()](float) mutable -> bool
				{
					bool bContinue = This->OnTick();
					if (!bContinue)
					{
						This.Reset();
					}
					return bContinue;
				}));
		}

	private:
		// Completes the tool result; false releases ticker ownership.
		bool OnTick()
		{
			// Complete after the engine has unwound its failed startup.
			if (!StartupFailure.IsEmpty())
			{
				Result->SetError(StartupFailure);
				return false;
			}

			const UE::EditorToolset::EPIEStartupStatus Status = StartupState.Tick(
				FPlatformTime::Seconds(), GEditor && GEditor->IsPlayingSessionInEditor(), GEditor && GEditor->PlayWorld);
			switch (Status)
			{
			case UE::EditorToolset::EPIEStartupStatus::TimedOut:
				Result->SetError(GetStartupTimeoutError(StartupState.GetPhase()));
				return false;
			case UE::EditorToolset::EPIEStartupStatus::Ended:
				Result->SetError(TEXT("PIE ended before warmup completed."));
				return false;
			case UE::EditorToolset::EPIEStartupStatus::Ready:
				Result->SetCompleted();
				return false;
			case UE::EditorToolset::EPIEStartupStatus::Waiting:
				return true;
			}

			checkNoEntry();
			return true;
		}

	private:
		// Keeps the pending result alive through GC.
		TStrongObjectPtr<UAsyncFunctionResultVoid> Result;
		// Unsubscribes when the watcher is released.
		UE::ToolsetRegistry::FDelegateHandleRaii PIEStartedHandle;
		UE::ToolsetRegistry::FDelegateHandleRaii PIEFailedHandle;
		FString StartupFailure;
		UE::EditorToolset::FPIEStartupState StartupState;
	};

	// Waits for ShutdownPIE to fire (PIE session has completely shutdown - the
	// symmetric counterpart to PostPIEStarted) and then completes the result.
	class FPIEShutdownWatcher : public TSharedFromThis<FPIEShutdownWatcher>
	{
	public:
		static void Start(TNotNull<UAsyncFunctionResultVoid*> InResult, double InTimeoutSeconds)
		{
			TSharedRef<FPIEShutdownWatcher> Watcher = MakeShared<FPIEShutdownWatcher>();
			Watcher->Result = TStrongObjectPtr<UAsyncFunctionResultVoid>(InResult);
			Watcher->TimeoutSeconds = InTimeoutSeconds;
			Watcher->RequestTime = FPlatformTime::Seconds();

			// Subscribe before kicking the end request to avoid missing the event.
			Watcher->ShutdownHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
				UE::Editor::PIE::OnShutdown,
				UE::Editor::PIE::OnShutdown.AddLambda(
					[WeakWatcher = Watcher->AsWeak()](const bool /*bIsSimulating*/) mutable
					{
						if (TSharedPtr<FPIEShutdownWatcher> Pinned = WeakWatcher.Pin())
						{
							Pinned->bShutdownFired = true;
						}
					}));

			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[This = Watcher.ToSharedPtr()](float) mutable -> bool
				{
					bool bContinue = This->OnTick();
					if (!bContinue)
					{
						This.Reset();
					}
					return bContinue;
				}));
		}

	private:
		// Returns true to keep ticking, false when done.
		bool OnTick()
		{
			if (bShutdownFired)
			{
				Result->SetCompleted();
				return false;
			}

			if (FPlatformTime::Seconds() - RequestTime > TimeoutSeconds)
			{
				Result->SetError(TEXT("Timed out waiting for PIE to stop."));
				return false;
			}

			// Stop requests need a world; retry if online login delayed its creation.
			if (GEditor && GEditor->PlayWorld)
			{
				GEditor->RequestEndPlayMap();
			}

			return true;
		}

	private:
		// The result object passed in externally. We hold a strong ref to it so it doesn't get GC'd.
		TStrongObjectPtr<UAsyncFunctionResultVoid> Result;
		UE::ToolsetRegistry::FDelegateHandleRaii ShutdownHandle;
		double RequestTime = 0.0;
		double TimeoutSeconds = 30.0;
		bool bShutdownFired = false;
	};

	// Shared setup for StartPIE. Assumes the caller has verified GEditor is valid
	// and no session is active. The watcher subscribes to UE::Editor::PIE::OnPostStarted,
	// which fires for in-process PIE only, so out-of-process editor play modes
	// are downgraded to in-viewport with a warning.
	void StartPlaySession(TNotNull<UAsyncFunctionResultVoid*> Result, const FPIESessionOptions& Options)
	{
		FPIEStartupWatcher::Start(Result, /*WarmupSeconds=*/FMath::Max(0.f, Options.WarmupSeconds), /*TimeoutSeconds=*/30.0);

		FRequestPlaySessionParams Params;
		Params.SessionDestination = EPlaySessionDestinationType::InProcess;
		Params.WorldType = Options.bSimulate
			? EPlaySessionWorldType::SimulateInEditor
			: EPlaySessionWorldType::PlayInEditor;

		// Caller-supplied transform overrides the GameMode's default spawn logic.
		if (Options.StartTransform.IsSet())
		{
			Params.StartLocation = Options.StartTransform->GetLocation();
			Params.StartRotation = Options.StartTransform->Rotator();
		}

		// Attach to the active level viewport so the session plays inside the editor
		// viewport instead of spawning a floating window. Mirrors the editor's own
		// Play button (FLevelEditorModule::StartPlayInEditorSession).
		TSharedPtr<IAssetViewport> ActiveLevelViewport;
		if (FModuleManager::Get().IsModuleLoaded(TEXT("LevelEditor")))
		{
			FLevelEditorModule& LevelEditorModule =
				FModuleManager::GetModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
			ActiveLevelViewport = LevelEditorModule.GetFirstActiveViewport();
		}

		switch (Options.PlayMode.GetValue())
		{
		case PlayMode_InEditorFloating:
			// Caller asked for a floating window — leave DestinationSlateViewport unset.
			break;

		case PlayMode_InNewProcess:
		case PlayMode_InMobilePreview:
		case PlayMode_InVR:
		case PlayMode_QuickLaunch:
			UE_LOGF(LogEditorToolset, Warning, "Requested play mode is out-of-process and incompatible with "
				"this tool (the watcher needs in-process PIE). Falling back to Play In Viewport.");
			// fall through to attach to viewport
		default:
			if (ActiveLevelViewport.IsValid())
			{
				Params.DestinationSlateViewport = ActiveLevelViewport;
			}
			break;
		}

		GEditor->RequestPlaySession(Params);
	}
}

UAsyncFunctionResultVoid* UEditorAppToolset::StartPIE(TOptional<FPIESessionOptions> Options)
{
	using namespace UE::AsyncFunctionResult;

	if (!GEditor)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Editor not found."));
	}
	// Reject duplicates during active and queued startup.
	if (GEditor->IsPlaySessionInProgress())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("A play session is already running."));
	}

	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	StartPlaySession(Result, Options.Get(FPIESessionOptions()));
	return Result;
}

UAsyncFunctionResultVoid* UEditorAppToolset::StopPIE()
{
	using namespace UE::AsyncFunctionResult;

	if (!GEditor)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Editor not found."));
	}
	if (!GEditor->IsPlayingSessionInEditor())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("A play session is not currently running."));
	}

	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	FPIEShutdownWatcher::Start(Result, /*TimeoutSeconds=*/30.0);
	GEditor->RequestEndPlayMap();
	return Result;
}

bool UEditorAppToolset::IsPIERunning()
{
	// Includes active play and online login before world creation.
	return GEditor && GEditor->IsPlayingSessionInEditor();
}

void UEditorAppToolset::ShowNotification(const FString& Message, EEditorNotificationState State, float ExpireDuration)
{
	// Map the toolset enum onto Slate's completion state, which drives the icon.
	SNotificationItem::ECompletionState CompletionState = SNotificationItem::CS_None;
	switch (State)
	{
	case EEditorNotificationState::Pending: CompletionState = SNotificationItem::CS_Pending; break;
	case EEditorNotificationState::Success: CompletionState = SNotificationItem::CS_Success; break;
	case EEditorNotificationState::Fail:    CompletionState = SNotificationItem::CS_Fail;    break;
	case EEditorNotificationState::None:    CompletionState = SNotificationItem::CS_None;    break;
	}

	FNotificationInfo Info(FText::FromString(Message));
	Info.ExpireDuration = ExpireDuration;
	Info.bUseSuccessFailIcons = true;
	Info.bFireAndForget = true;

	TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
	if (Item.IsValid())
	{
		Item->SetCompletionState(CompletionState);
	}
}

void UEditorAppToolset::SetViewportViewMode(TEnumAsByte<EViewModeIndex> ViewMode)
{
	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (!ViewportClient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No active level editor viewport."));
		return;
	}

	ViewportClient->SetViewMode(ViewMode);
	ViewportClient->Invalidate();
}

TArray<FShowFlagInfo> UEditorAppToolset::ListShowFlags()
{
	// Static catalog — independent of any viewport. Walks every built-in and custom
	// show flag via FEngineShowFlags' visitor interface, recording its display name
	// and editor group.
	struct FShowFlagInfoCollector
	{
		TArray<FShowFlagInfo> Infos;

		void Collect(const FString& Name)
		{
			FShowFlagInfo Info;
			Info.Name = Name;
			FText DisplayName;
			Info.DisplayName = FEngineShowFlags::FindShowFlagDisplayName(Name, DisplayName)
				? DisplayName.ToString() : Name;

			Info.Group = ToEditorShowFlagGroup(FEngineShowFlags::FindShowFlagGroup(*Name));
			Infos.Add(MoveTemp(Info));
		}
		bool OnEngineShowFlag(uint32 Index, const FString& Name) { Collect(Name); return true; }
		bool OnCustomShowFlag(uint32 Index, const FString& Name) { Collect(Name); return true; }
	};

	FShowFlagInfoCollector Collector;
	FEngineShowFlags::IterateAllFlags(Collector);
	Collector.Infos.Sort([](const FShowFlagInfo& A, const FShowFlagInfo& B) { return A.Name < B.Name; });
	return Collector.Infos;
}

bool UEditorAppToolset::GetShowFlag(const FString& FlagName)
{
	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (!ViewportClient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No active level editor viewport."));
		return false;
	}

	const int32 FlagIndex = FEngineShowFlags::FindIndexByName(*FlagName);
	if (FlagIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Unknown show flag '%s'."), *FlagName));
		return false;
	}

	return ViewportClient->EngineShowFlags.GetSingleFlag(FlagIndex);
}

void UEditorAppToolset::SetShowFlag(const FString& FlagName, bool bEnabled)
{
	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (!ViewportClient)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("No active level editor viewport."));
		return;
	}

	const int32 FlagIndex = FEngineShowFlags::FindIndexByName(*FlagName);
	if (FlagIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Unknown show flag '%s'."), *FlagName));
		return;
	}

	ViewportClient->EngineShowFlags.SetSingleFlag(FlagIndex, bEnabled);
	ViewportClient->Invalidate();
}

TArray<FString> UEditorAppToolset::ListEditorModes()
{
	TArray<FString> ModeIds;
	UAssetEditorSubsystem* AssetEditorSubsystem =
		GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!AssetEditorSubsystem)
	{
		return ModeIds;
	}
	for (const FEditorModeInfo& Info : AssetEditorSubsystem->GetEditorModeInfoOrderedByPriority())
	{
		ModeIds.Add(Info.ID.ToString());
	}
	return ModeIds;
}

TArray<FString> UEditorAppToolset::GetActiveEditorModes()
{
	TArray<FString> ActiveIds;
	UAssetEditorSubsystem* AssetEditorSubsystem =
		GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!AssetEditorSubsystem)
	{
		return ActiveIds;
	}
	FEditorModeTools& ModeTools = GLevelEditorModeTools();
	for (const FEditorModeInfo& Info : AssetEditorSubsystem->GetEditorModeInfoOrderedByPriority())
	{
		if (ModeTools.IsModeActive(Info.ID))
		{
			ActiveIds.Add(Info.ID.ToString());
		}
	}
	return ActiveIds;
}

void UEditorAppToolset::SetEditorMode(const FString& ModeId)
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return;
	}
	if (GEditor->PlayWorld)
	{
		UKismetSystemLibrary::RaiseScriptError(
			TEXT("Cannot change the editor mode while a play session is active."));
		return;
	}

	FEditorModeTools& ModeTools = GLevelEditorModeTools();

	// Empty or "EM_Default" returns to the standard placement/select mode.
	if (ModeId.IsEmpty() || ModeId == TEXT("EM_Default"))
	{
		ModeTools.ActivateDefaultMode();
		return;
	}

	const FEditorModeID Mode(*ModeId);
	UAssetEditorSubsystem* AssetEditorSubsystem =
		GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	FEditorModeInfo ModeInfo;
	if (!AssetEditorSubsystem || !AssetEditorSubsystem->FindEditorModeInfo(Mode, ModeInfo))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Unknown editor mode '%s'. Use ListEditorModes to discover valid IDs."), *ModeId));
		return;
	}

	ModeTools.ActivateMode(Mode, /*bToggle=*/false);
}

void UEditorAppToolset::ExitEditor(bool bDiscardUnsavedChanges)
{
	if (!GEditor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Editor not found."));
		return;
	}

	if (!bDiscardUnsavedChanges)
	{
		TArray<UPackage*> DirtyPackages;
		FEditorFileUtils::GetDirtyWorldPackages(DirtyPackages);
		FEditorFileUtils::GetDirtyContentPackages(DirtyPackages);
		if (!DirtyPackages.IsEmpty())
		{
			TArray<FString> Names;
			for (const UPackage* Package : DirtyPackages)
			{
				Names.Add(Package->GetName());
			}
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("%d package(s) have unsaved changes, so the editor was not exited: %s. Save them or pass bDiscardUnsavedChanges."),
				Names.Num(), *FString::Join(Names, TEXT(", "))));
			return;
		}
	}

	// Deferred so the tool call can return its result before the process goes away.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[](float) -> bool
		{
			FPlatformMisc::RequestExit(/*Force=*/false, TEXT("UEditorAppToolset::ExitEditor"));
			return false;
		}));
}

TArray<FName> UEditorAppToolset::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (Provider->IsRestricted() || Provider->GetGrantedRoles().Contains(TEXT("VKCreateUGC")))
	{
		// A restricted host, or any session granted the role checked above, runs the game its own way (that role's
		// editor plays via PIC and disables PIE outright), so driving editor PIE underneath it does not
		// produce a session the agent can reason about.
		return {
			GET_FUNCTION_NAME_CHECKED(UEditorAppToolset, StartPIE),
			GET_FUNCTION_NAME_CHECKED(UEditorAppToolset, StopPIE),
			GET_FUNCTION_NAME_CHECKED(UEditorAppToolset, IsPIERunning)
		};
	}

	return {};
}
