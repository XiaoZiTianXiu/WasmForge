// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/DoodleScriptSubsystem.h"
#include "Algo/Sort.h"
#include "Algo/StableSort.h"
#include "AssetScriptingUtils.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "DoodleEditorModule.h"
#include "DoodleLog.h"
#include "DoodleScene.h"
#include "DoodleSceneChange.h"
#include "DoodleSceneFunctions.h"
#include "DoodleSceneProvider.h"
#include "DoodleSceneProviderRegistry.h"
#include "DoodleView.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "Geometry/DoodleGeoCoverage.h"
#include "ILevelEditor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LevelEditor.h"
#include "Math/IntPoint.h"
#include "Misc/Guid.h"
#include "Misc/ITransaction.h"
#include "Misc/Optional.h"
#include "Modes/DoodleEditorContext.h"
#include "Modes/DoodleEditorDefaultMode.h"
#include "Modules/ModuleManager.h"
#include "Primitives/DoodleBrushStyle.h"
#include "Primitives/DoodlePrimitive.h"
#include "Primitives/DoodleSceneTransform.h"
#include "ScopedTransaction.h"
#include "SLevelViewport.h"
#include "Templates/Function.h"
#include "UObject/Stack.h"
#include "Viewport/DoodleEditorViewportFunctions.h"
#include "Widgets/SDoodleEditorOverlay.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DoodleScriptSubsystem)

#define LOCTEXT_NAMESPACE "DoodleScriptSubsystem"

namespace UE::Doodle
{
namespace Private
{
namespace
{

namespace ErrorCode
{
	constexpr const TCHAR* InvalidArgument = TEXT("InvalidArgument");
	constexpr const TCHAR* NotFound = TEXT("NotFound");
	constexpr const TCHAR* OperationFailed = TEXT("OperationFailed");
	constexpr const TCHAR* NotSupported = TEXT("NotSupported");
	constexpr const TCHAR* ReadOnly = TEXT("ReadOnly");
}

/** Raises a script error starting with "[Code:Argument]", which Python gets as an exception */
void RaiseError(const TCHAR* InCode, const TCHAR* InArgument, const FString& InMessage)
{
	const FString FullMessage = FString::Printf(TEXT("[%s:%s] %s"), InCode, InArgument, *InMessage);
	if (FFrame::GetThreadLocalTopStackFrame())
	{
		UKismetSystemLibrary::RaiseScriptError(FullMessage);
	}
	else
	{
		// RaiseScriptError does nothing without a script frame, for example when C++ calls this function
		UE_LOGF(LogDoodle, Error, "%ls", *FullMessage);
	}
}

/** Returns the access the user has to the asset the scene belongs to. A scene that belongs to no asset is allowed. */
AssetScriptingUtils::EAssetAccess GetSceneAccess(const UDoodleSceneObject& InScene, bool bInForWrite)
{
	const UObject* const Asset = AssetScriptingUtils::GetOwningAsset(&InScene);
	if (!Asset)
	{
		return AssetScriptingUtils::EAssetAccess::Allowed;
	}
	return AssetScriptingUtils::GetAssetAccess(*Asset, bInForWrite);
}

/** Returns true if the scene is set and the user can see it, and also edit it if bInForWrite is true. Raises if not. */
bool ValidateScene(const UDoodleSceneObject* InScene, bool bInForWrite)
{
	if (!InScene)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Scene"), TEXT("The scene is null. GetLevelEditorScene, OpenLevelEditorOverlay and GetScenes return scenes."));
		return false;
	}

	const AssetScriptingUtils::EAssetAccess Access = GetSceneAccess(*InScene, bInForWrite);
	if (Access == AssetScriptingUtils::EAssetAccess::ReadOnly)
	{
		RaiseError(ErrorCode::ReadOnly, TEXT("Scene"), TEXT("The scene belongs to a read-only asset."));
		return false;
	}
	if (Access != AssetScriptingUtils::EAssetAccess::Allowed)
	{
		RaiseError(ErrorCode::NotFound, TEXT("Scene"), TEXT("The scene was not found."));
		return false;
	}
	return true;
}

bool IsFiniteVector(FVector2D InVector)
{
	return FMath::IsFinite(InVector.X) && FMath::IsFinite(InVector.Y);
}

/** Returns true if the point is finite. Raises if not. */
bool ValidatePoint(FVector2D InPoint, const TCHAR* InArgument)
{
	if (!IsFiniteVector(InPoint))
	{
		RaiseError(ErrorCode::InvalidArgument, InArgument, FString::Printf(TEXT("The point %s is not finite."), *InPoint.ToString()));
		return false;
	}
	return true;
}

/** Returns true if there are at least the given number of points and every point is finite. Raises if not. */
bool ValidatePoints(const TArray<FVector2D>& InPoints, int32 InMinNum)
{
	if (InPoints.Num() < InMinNum)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Points"), FString::Printf(TEXT("At least %d points are needed, not %d."), InMinNum, InPoints.Num()));
		return false;
	}

	for (const FVector2D& Point : InPoints)
	{
		if (!ValidatePoint(Point, TEXT("Points")))
		{
			return false;
		}
	}
	return true;
}

/** Returns true if both axes of the size are finite and not negative. Raises if not. */
bool ValidateSize(FVector2D InSize, const TCHAR* InArgument)
{
	if (!IsFiniteVector(InSize) || InSize.X < 0. || InSize.Y < 0.)
	{
		RaiseError(ErrorCode::InvalidArgument, InArgument, FString::Printf(TEXT("The size %s must be finite and not negative."), *InSize.ToString()));
		return false;
	}
	return true;
}

/** Returns true if the opacity is from 0 to 1. Raises if not. */
bool ValidateOpacity(float InOpacity, const TCHAR* InArgument)
{
	if (!FMath::IsFinite(InOpacity) || InOpacity < 0.f || InOpacity > 1.f)
	{
		RaiseError(ErrorCode::InvalidArgument, InArgument, FString::Printf(TEXT("The opacity %g is not from 0 to 1."), InOpacity));
		return false;
	}
	return true;
}

/** Returns true if the brush size is above 0 and the color is finite, with an alpha from 0 to 1. Raises if not. */
bool ValidateBrush(const FDoodleScriptBrush& InBrush)
{
	if (!FMath::IsFinite(InBrush.Size) || InBrush.Size <= 0.f)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Brush"), FString::Printf(TEXT("The brush size must be above 0, not %g."), InBrush.Size));
		return false;
	}

	const FLinearColor& Color = InBrush.Color;
	const bool bIsColorFinite = FMath::IsFinite(Color.R) && FMath::IsFinite(Color.G) && FMath::IsFinite(Color.B);
	if (!bIsColorFinite)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Brush"), FString::Printf(TEXT("The brush color %s is not finite."), *Color.ToString()));
		return false;
	}
	return ValidateOpacity(Color.A, TEXT("Brush"));
}

/** Checks that ids were given and that the scene has a primitive for each. Raises if not. */
bool ValidatePrimitiveIds(const FDoodleScene& InScene, TConstArrayView<FGuid> InIds)
{
	if (InIds.IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("PrimitiveIds"), TEXT("No primitive ids were given."));
		return false;
	}

	TSet<FGuid> SceneIds;
	SceneIds.Reserve(GetPrimitiveCount(InScene));
	ForEachPrimitiveDescs(InScene,
		[&SceneIds](const FDoodlePrimitiveDescs& InDescs)
		{
			for (const FGuid& Id : InDescs.GetPrimitiveIds())
			{
				SceneIds.Add(Id);
			}
		});

	for (const FGuid& Id : InIds)
	{
		if (!SceneIds.Contains(Id))
		{
			RaiseError(ErrorCode::NotFound, TEXT("PrimitiveIds"), FString::Printf(TEXT("The scene has no primitive '%s'. GetSceneInfo lists the ids of the primitives."), *Id.ToString(EGuidFormats::DigitsWithHyphens)));
			return false;
		}
	}
	return true;
}

FBrushStyle ToBrushStyle(const FDoodleScriptBrush& InBrush)
{
	return FBrushStyle
		{
			.Size = InBrush.Size,
			.Color = InBrush.Color,
		};
}

TArray<FVector2f> ToPoints(const TArray<FVector2D>& InPoints)
{
	TArray<FVector2f> Points;
	Points.Reserve(InPoints.Num());
	for (const FVector2D& Point : InPoints)
	{
		Points.Add(FVector2f(Point));
	}
	return Points;
}

/** Returns the descs of the primitives of the given type */
const FDoodlePrimitiveDescs& GetPrimitiveDescs(const FDoodleScene& InScene, EDoodleScriptPrimitiveType InType)
{
	switch (InType)
	{
	case EDoodleScriptPrimitiveType::Line:
		return InScene.Lines.GetDescs();

	case EDoodleScriptPrimitiveType::FreeLine:
		return InScene.FreeLines.GetDescs();

	case EDoodleScriptPrimitiveType::Lasso:
		return InScene.Lassos.GetDescs();

	case EDoodleScriptPrimitiveType::Ellipse:
		return InScene.Ellipses.GetDescs();

	case EDoodleScriptPrimitiveType::Rectangle:
		return InScene.Rectangles.GetDescs();

	case EDoodleScriptPrimitiveType::Triangle:
		return InScene.Triangles.GetDescs();

	case EDoodleScriptPrimitiveType::Arrow:
		return InScene.Arrows.GetDescs();
	}

	checkNoEntry();
	return InScene.Lines.GetDescs();
}

/** Calls the function with the type and index of each primitive of the scene */
void ForEachPrimitive(const FDoodleScene& InScene, TFunctionRef<void(EDoodleScriptPrimitiveType, int32)> InFunc)
{
	constexpr EDoodleScriptPrimitiveType Types[] =
		{
			EDoodleScriptPrimitiveType::Line,
			EDoodleScriptPrimitiveType::FreeLine,
			EDoodleScriptPrimitiveType::Lasso,
			EDoodleScriptPrimitiveType::Ellipse,
			EDoodleScriptPrimitiveType::Rectangle,
			EDoodleScriptPrimitiveType::Triangle,
			EDoodleScriptPrimitiveType::Arrow,
		};

	for (const EDoodleScriptPrimitiveType Type : Types)
	{
		const int32 Num = GetPrimitiveDescs(InScene, Type).Num();
		for (int32 Index = 0; Index < Num; ++Index)
		{
			InFunc(Type, Index);
		}
	}
}

/** Sets the id, draw order, brush and points of the info to those of the primitive at the given index */
void FillPrimitiveInfo(const FDoodlePrimitiveDescs& InDescs, const FDoodleBrushStyles& InBrushStyles, const FDoodleSceneTransforms& InSceneTransforms, int32 InIndex, TConstArrayView<FVector2f> InPoints, FDoodleScriptPrimitiveInfo& OutInfo)
{
	OutInfo.Id = InDescs.GetPrimitiveIds()[InIndex];
	OutInfo.DrawOrder = InDescs.GetDrawOrders()[InIndex];
	OutInfo.Brush.Size = InBrushStyles.GetBrushSizes()[InIndex];
	OutInfo.Brush.Color = InBrushStyles.GetBrushColors()[InIndex];

	const FPrimitiveSceneTransform SceneTransform = InSceneTransforms.GetSceneTransform(InIndex);
	OutInfo.Points.Reserve(InPoints.Num());

	for (const FVector2f& Point : InPoints)
	{
		OutInfo.Points.Add(FVector2D(SceneTransform.TransformPoint(Point)));
	}
}

FDoodleScriptPrimitiveInfo MakePrimitiveInfo(const FDoodleScene& InScene, EDoodleScriptPrimitiveType InType, int32 InIndex)
{
	FDoodleScriptPrimitiveInfo Info;
	Info.Type = InType;

	switch (InType)
	{
	case EDoodleScriptPrimitiveType::Line:
		FillPrimitiveInfo(InScene.Lines.GetDescs(), InScene.Lines.GetBrushStyles(), InScene.Lines.GetSceneTransforms(), InIndex, InScene.Lines.GetPoints(InIndex), Info);
		break;

	case EDoodleScriptPrimitiveType::FreeLine:
		FillPrimitiveInfo(InScene.FreeLines.GetDescs(), InScene.FreeLines.GetBrushStyles(), InScene.FreeLines.GetSceneTransforms(), InIndex, InScene.FreeLines.GetPoints(InIndex), Info);
		break;

	case EDoodleScriptPrimitiveType::Lasso:
		FillPrimitiveInfo(InScene.Lassos.GetDescs(), InScene.Lassos.GetBrushStyles(), InScene.Lassos.GetSceneTransforms(), InIndex, InScene.Lassos.GetPoints(InIndex), Info);
		Info.FillOpacity = InScene.Lassos.GetFillOpacities()[InIndex];
		break;

	case EDoodleScriptPrimitiveType::Ellipse:
		FillPrimitiveInfo(InScene.Ellipses.GetDescs(), InScene.Ellipses.GetBrushStyles(), InScene.Ellipses.GetSceneTransforms(), InIndex, InScene.Ellipses.GetCenters().Slice(InIndex, 1), Info);
		Info.Size = FVector2D(InScene.Ellipses.GetRadii()[InIndex]);
		Info.FillOpacity = InScene.Ellipses.GetFillOpacities()[InIndex];
		break;

	case EDoodleScriptPrimitiveType::Rectangle:
		FillPrimitiveInfo(InScene.Rectangles.GetDescs(), InScene.Rectangles.GetBrushStyles(), InScene.Rectangles.GetSceneTransforms(), InIndex, InScene.Rectangles.GetPoints().Slice(InIndex, 1), Info);
		Info.Size = FVector2D(InScene.Rectangles.GetSizes()[InIndex]);
		Info.FillOpacity = InScene.Rectangles.GetFillOpacities()[InIndex];
		break;

	case EDoodleScriptPrimitiveType::Triangle:
		FillPrimitiveInfo(InScene.Triangles.GetDescs(), InScene.Triangles.GetBrushStyles(), InScene.Triangles.GetSceneTransforms(), InIndex, InScene.Triangles.GetPoints(InIndex), Info);
		Info.FillOpacity = InScene.Triangles.GetFillOpacities()[InIndex];
		break;

	case EDoodleScriptPrimitiveType::Arrow:
		FillPrimitiveInfo(InScene.Arrows.GetDescs(), InScene.Arrows.GetBrushStyles(), InScene.Arrows.GetSceneTransforms(), InIndex, InScene.Arrows.GetPoints(InIndex), Info);
		Info.bBidirectional = EnumHasAnyFlags(InScene.Arrows.GetProperties()[InIndex], EDoodleArrowProperties::Bidirectional);
		break;
	}

	return Info;
}

/** Returns the infos of the primitives with the given ids */
TArray<FDoodleScriptPrimitiveInfo> MakePrimitiveInfos(const FDoodleScene& InScene, const TSet<FGuid>& InIds)
{
	TArray<FDoodleScriptPrimitiveInfo> Infos;
	Infos.Reserve(InIds.Num());
	ForEachPrimitive(InScene,
		[&Infos, &InScene, &InIds](EDoodleScriptPrimitiveType InType, int32 InIndex)
		{
			if (InIds.Contains(GetPrimitiveDescs(InScene, InType).GetPrimitiveIds()[InIndex]))
			{
				Infos.Add(MakePrimitiveInfo(InScene, InType, InIndex));
			}
		});
	return Infos;
}

/** Returns a draw order above that of every primitive of the scene */
uint32 GetNextDrawOrder(const FDoodleScene& InScene)
{
	uint32 HighestDrawOrder = 0;
	ForEachPrimitiveDescs(InScene,
		[&HighestDrawOrder](const FDoodlePrimitiveDescs& InDescs)
		{
			for (const uint32 DrawOrder : InDescs.GetDrawOrders())
			{
				HighestDrawOrder = FMath::Max(HighestDrawOrder, DrawOrder);
			}
		});
	return HighestDrawOrder + 1;
}

/** Returns the active level editor viewport, or null */
TSharedPtr<SLevelViewport> FindActiveLevelViewport()
{
	const FLevelEditorModule* const LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
	if (!LevelEditorModule)
	{
		return nullptr;
	}

	const TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule->GetFirstLevelEditor();
	if (!LevelEditor.IsValid())
	{
		return nullptr;
	}
	return LevelEditor->GetActiveViewportInterface();
}

/** Returns the default mode of the doodle overlay open on the active level editor viewport, or null */
TSharedPtr<FDefaultMode> FindLevelEditorDefaultMode()
{
	const TSharedPtr<SEditorOverlay> Overlay = FindViewportOverlay(FindActiveLevelViewport());
	if (!Overlay.IsValid())
	{
		return nullptr;
	}
	return Overlay->FindMode<FDefaultMode>();
}

FEditorModule& GetEditorModule()
{
	return FModuleManager::LoadModuleChecked<FEditorModule>(UE_MODULE_NAME);
}

/** Returns the default mode of the overlay in the doodle debug canvas tab, or null */
TSharedPtr<FDefaultMode> FindDebugCanvasDefaultMode()
{
	const TSharedPtr<SEditorOverlay> Overlay = GetEditorModule().FindDebugCanvasOverlay();
	if (!Overlay.IsValid())
	{
		return nullptr;
	}
	return Overlay->FindMode<FDefaultMode>();
}

/** Returns the scratch scene of the overlay, and creates the overlay's default mode if needed. Returns null for a null overlay. */
UDoodleSceneObject* FindOrCreateScratchScene(TSharedPtr<SEditorOverlay> InOverlay)
{
	if (!InOverlay.IsValid())
	{
		return nullptr;
	}

	const TSharedPtr<FDefaultMode> DefaultMode = InOverlay->FindOrCreateMode<FDefaultMode>();
	if (!DefaultMode.IsValid())
	{
		return nullptr;
	}
	return DefaultMode->GetScratchSceneObject();
}

/** Returns the scratch scene of the default mode, or null for a null mode */
UDoodleSceneObject* FindScratchScene(TSharedPtr<FDefaultMode> InDefaultMode)
{
	return InDefaultMode.IsValid()
		? InDefaultMode->GetScratchSceneObject()
		: nullptr;
}

/** Returns the name of the object that the editor shows, for example the label of an actor */
FString GetObjectLabel(const UObject* InObject)
{
	if (const AActor* const Actor = Cast<AActor>(InObject))
	{
		return Actor->GetActorLabel();
	}
	return InObject
		? InObject->GetName()
		: FString();
}

/** Makes the script info of an object that the context shows in a mask with the given number of covered pixels */
FDoodleScriptCoveredObject MakeCoveredObject(const FEditorContextCoveredObject& InObject, int32 InCoveredCount)
{
	FDoodleScriptCoveredObject Object;
	Object.Object = InObject.Object;
	Object.Subobject = InObject.Subobject;
	Object.Label = GetObjectLabel(InObject.Object);
	Object.PrimitiveCoverage = InCoveredCount > 0 ? static_cast<float>(InObject.PixelCount) / static_cast<float>(InCoveredCount) : 0.f;
	Object.ObjectCoverage = InObject.TotalPixelCount > 0 ? static_cast<float>(InObject.PixelCount) / static_cast<float>(InObject.TotalPixelCount) : 0.f;
	return Object;
}

/** Sorts the objects from the highest object coverage, and ties from the highest primitive coverage */
void SortCoveredObjects(TArray<FDoodleScriptCoveredObject>& InOutObjects)
{
	// Objects fully inside the primitive tie at 1, so the larger one comes first
	Algo::Sort(InOutObjects,
		[](const FDoodleScriptCoveredObject& InA, const FDoodleScriptCoveredObject& InB)
		{
			if (InA.ObjectCoverage != InB.ObjectCoverage)
			{
				return InA.ObjectCoverage > InB.ObjectCoverage;
			}
			return InA.PrimitiveCoverage > InB.PrimitiveCoverage;
		});
}

/** Resets the draw order of the canvases of the level editor overlay and of the debug canvas tab, for those that are open */
void ResetCanvasDrawOrders()
{
	if (const TSharedPtr<FDefaultMode> DefaultMode = FindLevelEditorDefaultMode())
	{
		DefaultMode->ResetDrawOrder();
	}
	if (const TSharedPtr<FDefaultMode> DefaultMode = FindDebugCanvasDefaultMode())
	{
		DefaultMode->ResetDrawOrder();
	}
}

} // Anonymous namespace
} // Private

void UDoodleScriptSubsystem::Initialize(FSubsystemCollectionBase& InCollection)
{
	Super::Initialize(InCollection);
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void UDoodleScriptSubsystem::Deinitialize()
{
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

bool UDoodleScriptSubsystem::UsesInstanceDispatch() const
{
	return true;
}

UObject* UDoodleScriptSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UDoodleScriptSubsystem>() : nullptr;
}

TArray<FDoodleScriptSceneEntry> UDoodleScriptSubsystem::GetScenes(UObject* Scope) const
{
	if (!Scope)
	{
		Private::RaiseError(Private::ErrorCode::InvalidArgument, TEXT("Scope"), TEXT("The scope is null. Pass the world of a level for the doodle tracks of its level sequences."));
		return {};
	}

	FSceneProviderRegistry& Registry = FSceneProviderRegistry::Get();

	TSet<const IDoodleSceneObjectProvider*> ActiveProviders;
	Registry.ForEachActiveProvider(Scope,
		[&ActiveProviders](TWeakInterfacePtr<const IDoodleSceneObjectProvider> InProviderWeak)
		{
			if (const IDoodleSceneObjectProvider* const Provider = InProviderWeak.Get())
			{
				ActiveProviders.Add(Provider);
			}
		});

	TArray<FDoodleScriptSceneEntry> Entries;
	Registry.ForEachProvider(Scope,
		[&Entries, &ActiveProviders](TWeakInterfacePtr<const IDoodleSceneObjectProvider> InProviderWeak)
		{
			const IDoodleSceneObjectProvider* const Provider = InProviderWeak.Get();
			if (!Provider)
			{
				return;
			}

			UDoodleSceneObject* const SceneObject = Provider->GetSceneObject();
			if (!SceneObject)
			{
				return;
			}

			if (Private::GetSceneAccess(*SceneObject, /*bInForWrite*/false) != AssetScriptingUtils::EAssetAccess::Allowed)
			{
				return;
			}

			FDoodleScriptSceneEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.Scene = SceneObject;
			Entry.DisplayName = Provider->GetSceneDisplayName().ToString();
			Entry.bActive = ActiveProviders.Contains(Provider);
		});
	return Entries;
}

bool UDoodleScriptSubsystem::IsLevelEditorOverlayOpen() const
{
	return FindViewportOverlay(Private::FindActiveLevelViewport()).IsValid();
}

UDoodleSceneObject* UDoodleScriptSubsystem::OpenLevelEditorOverlay()
{
	const TSharedPtr<SLevelViewport> LevelViewport = Private::FindActiveLevelViewport();
	if (!LevelViewport.IsValid())
	{
		Private::RaiseError(Private::ErrorCode::NotFound, TEXT("Viewport"), TEXT("No level editor viewport is open."));
		return nullptr;
	}

	UDoodleSceneObject* const SceneObject = Private::FindOrCreateScratchScene(OpenViewportOverlay(LevelViewport));
	if (!SceneObject)
	{
		Private::RaiseError(Private::ErrorCode::OperationFailed, TEXT("Viewport"), TEXT("The doodle overlay could not be opened."));
		return nullptr;
	}
	return SceneObject;
}

UDoodleSceneObject* UDoodleScriptSubsystem::GetLevelEditorScene() const
{
	UDoodleSceneObject* const SceneObject = Private::FindScratchScene(Private::FindLevelEditorDefaultMode());
	if (!SceneObject)
	{
		Private::RaiseError(Private::ErrorCode::NotFound, TEXT("Viewport"), TEXT("The doodle overlay is not open on the level editor viewport. OpenLevelEditorOverlay opens it."));
		return nullptr;
	}
	return SceneObject;
}

bool UDoodleScriptSubsystem::IsDebugCanvasOpen() const
{
	return Private::GetEditorModule().FindDebugCanvasOverlay().IsValid();
}

UDoodleSceneObject* UDoodleScriptSubsystem::OpenDebugCanvas()
{
	FEditorModule& EditorModule = Private::GetEditorModule();
	EditorModule.OpenDebugCanvasTab();

	UDoodleSceneObject* const SceneObject = Private::FindOrCreateScratchScene(EditorModule.FindDebugCanvasOverlay());
	if (!SceneObject)
	{
		Private::RaiseError(Private::ErrorCode::OperationFailed, TEXT("DebugCanvas"), TEXT("The debug canvas tab could not be opened."));
		return nullptr;
	}
	return SceneObject;
}

UDoodleSceneObject* UDoodleScriptSubsystem::GetDebugCanvasScene() const
{
	UDoodleSceneObject* const SceneObject = Private::FindScratchScene(Private::FindDebugCanvasDefaultMode());
	if (!SceneObject)
	{
		Private::RaiseError(Private::ErrorCode::NotFound, TEXT("DebugCanvas"), TEXT("The debug canvas tab is not open. OpenDebugCanvas opens it."));
		return nullptr;
	}
	return SceneObject;
}

FDoodleScriptSceneInfo UDoodleScriptSubsystem::GetSceneInfo(UDoodleSceneObject* Scene, int32 MaxPrimitives) const
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/false))
	{
		return {};
	}
	if (MaxPrimitives < 0)
	{
		Private::RaiseError(Private::ErrorCode::InvalidArgument, TEXT("MaxPrimitives"), FString::Printf(TEXT("MaxPrimitives must not be negative, not %d."), MaxPrimitives));
		return {};
	}

	struct FPrimitiveEntry
	{
		EDoodleScriptPrimitiveType Type = EDoodleScriptPrimitiveType::Line;
		int32 Index = INDEX_NONE;
		uint32 DrawOrder = 0;
	};

	const FDoodleScene& DoodleScene = Scene->GetScene();

	TArray<FPrimitiveEntry> Entries;
	Entries.Reserve(GetPrimitiveCount(DoodleScene));
	Private::ForEachPrimitive(DoodleScene,
		[&Entries, &DoodleScene](EDoodleScriptPrimitiveType InType, int32 InIndex)
		{
			Entries.Add({
				.Type = InType,
				.Index = InIndex,
				.DrawOrder = Private::GetPrimitiveDescs(DoodleScene, InType).GetDrawOrders()[InIndex],
			});
		});
	Algo::StableSortBy(Entries, &FPrimitiveEntry::DrawOrder);

	FDoodleScriptSceneInfo Info;
	Info.NumPrimitives = Entries.Num();
	Info.bHasErasedParts = DoodleScene.Erasers.Num() > 0;

	const int32 NumToReturn = FMath::Min(Entries.Num(), MaxPrimitives);
	Info.Primitives.Reserve(NumToReturn);
	for (int32 EntryIndex = 0; EntryIndex < NumToReturn; ++EntryIndex)
	{
		Info.Primitives.Add(Private::MakePrimitiveInfo(DoodleScene, Entries[EntryIndex].Type, Entries[EntryIndex].Index));
	}
	return Info;
}

void UDoodleScriptSubsystem::ClearScene(UDoodleSceneObject* Scene)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return;
	}

	ModifyScene(*Scene, LOCTEXT("ClearScene", "Clear Doodle"),
		[](FDoodleScene& InOutScene)
		{
			if (GetPrimitiveCount(InOutScene) == 0)
			{
				return false;
			}
			ResetPrimitives(InOutScene);
			return true;
		});
}

FDoodleScriptPrimitiveInfo UDoodleScriptSubsystem::AddLine(UDoodleSceneObject* Scene, FVector2D Start, FVector2D End, const FDoodleScriptBrush& Brush)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return {};
	}
	if (!Private::ValidatePoint(Start, TEXT("Start")))
	{
		return {};
	}
	if (!Private::ValidatePoint(End, TEXT("End")))
	{
		return {};
	}
	if (!Private::ValidateBrush(Brush))
	{
		return {};
	}

	return AddPrimitive(*Scene, LOCTEXT("AddLine", "Add Doodle Line"), EDoodleScriptPrimitiveType::Line,
		[Start, End, &Brush](FDoodleScene& OutScene, const FPrimitiveDesc& InDesc)
		{
			return OutScene.Lines.AddLine({
				.Start = FVector2f(Start),
				.End = FVector2f(End),
				.BrushStyle = Private::ToBrushStyle(Brush),
				.Desc = InDesc,
			});
		});
}

FDoodleScriptPrimitiveInfo UDoodleScriptSubsystem::AddArrow(UDoodleSceneObject* Scene, FVector2D Start, FVector2D End, bool bBidirectional, const FDoodleScriptBrush& Brush)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return {};
	}
	if (!Private::ValidatePoint(Start, TEXT("Start")))
	{
		return {};
	}
	if (!Private::ValidatePoint(End, TEXT("End")))
	{
		return {};
	}
	if (!Private::ValidateBrush(Brush))
	{
		return {};
	}

	return AddPrimitive(*Scene, LOCTEXT("AddArrow", "Add Doodle Arrow"), EDoodleScriptPrimitiveType::Arrow,
		[Start, End, bBidirectional, &Brush](FDoodleScene& OutScene, const FPrimitiveDesc& InDesc)
		{
			return OutScene.Arrows.AddArrow({
				.Start = FVector2f(Start),
				.End = FVector2f(End),
				.Properties = bBidirectional
					? EDoodleArrowProperties::Bidirectional
					: EDoodleArrowProperties::None,
				.BrushStyle = Private::ToBrushStyle(Brush),
				.Desc = InDesc,
			});
		});
}

FDoodleScriptPrimitiveInfo UDoodleScriptSubsystem::AddFreeLine(UDoodleSceneObject* Scene, const TArray<FVector2D>& Points, const FDoodleScriptBrush& Brush)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return {};
	}
	if (!Private::ValidatePoints(Points, /*InMinNum*/1))
	{
		return {};
	}
	if (!Private::ValidateBrush(Brush))
	{
		return {};
	}

	return AddPrimitive(*Scene, LOCTEXT("AddFreeLine", "Add Doodle Free Line"), EDoodleScriptPrimitiveType::FreeLine,
		[&Points, &Brush](FDoodleScene& OutScene, const FPrimitiveDesc& InDesc)
		{
			return OutScene.FreeLines.AddFreeLine({
				.Stroke = { .Points = Private::ToPoints(Points) },
				.BrushStyle = Private::ToBrushStyle(Brush),
				.Desc = InDesc,
			});
		});
}

FDoodleScriptPrimitiveInfo UDoodleScriptSubsystem::AddLasso(UDoodleSceneObject* Scene, const TArray<FVector2D>& Points, float FillOpacity, const FDoodleScriptBrush& Brush)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return {};
	}
	if (!Private::ValidatePoints(Points, /*InMinNum*/3))
	{
		return {};
	}
	if (!Private::ValidateOpacity(FillOpacity, TEXT("FillOpacity")))
	{
		return {};
	}
	if (!Private::ValidateBrush(Brush))
	{
		return {};
	}

	return AddPrimitive(*Scene, LOCTEXT("AddLasso", "Add Doodle Lasso"), EDoodleScriptPrimitiveType::Lasso,
		[&Points, FillOpacity, &Brush](FDoodleScene& OutScene, const FPrimitiveDesc& InDesc)
		{
			return OutScene.Lassos.AddLasso({
				.Stroke = { .Points = Private::ToPoints(Points) },
				.FillOpacity = FillOpacity,
				.BrushStyle = Private::ToBrushStyle(Brush),
				.Desc = InDesc,
			});
		});
}

FDoodleScriptPrimitiveInfo UDoodleScriptSubsystem::AddRectangle(UDoodleSceneObject* Scene, FVector2D TopLeft, FVector2D Size, float FillOpacity, const FDoodleScriptBrush& Brush)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return {};
	}
	if (!Private::ValidatePoint(TopLeft, TEXT("TopLeft")))
	{
		return {};
	}
	if (!Private::ValidateSize(Size, TEXT("Size")))
	{
		return {};
	}
	if (!Private::ValidateOpacity(FillOpacity, TEXT("FillOpacity")))
	{
		return {};
	}
	if (!Private::ValidateBrush(Brush))
	{
		return {};
	}

	return AddPrimitive(*Scene, LOCTEXT("AddRectangle", "Add Doodle Rectangle"), EDoodleScriptPrimitiveType::Rectangle,
		[TopLeft, Size, FillOpacity, &Brush](FDoodleScene& OutScene, const FPrimitiveDesc& InDesc)
		{
			return OutScene.Rectangles.AddRectangle({
				.Point = FVector2f(TopLeft),
				.Size = FVector2f(Size),
				.FillOpacity = FillOpacity,
				.BrushStyle = Private::ToBrushStyle(Brush),
				.Desc = InDesc,
			});
		});
}

FDoodleScriptPrimitiveInfo UDoodleScriptSubsystem::AddEllipse(UDoodleSceneObject* Scene, FVector2D Center, FVector2D Radius, float FillOpacity, const FDoodleScriptBrush& Brush)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return {};
	}
	if (!Private::ValidatePoint(Center, TEXT("Center")))
	{
		return {};
	}
	if (!Private::ValidateSize(Radius, TEXT("Radius")))
	{
		return {};
	}
	if (!Private::ValidateOpacity(FillOpacity, TEXT("FillOpacity")))
	{
		return {};
	}
	if (!Private::ValidateBrush(Brush))
	{
		return {};
	}

	return AddPrimitive(*Scene, LOCTEXT("AddEllipse", "Add Doodle Ellipse"), EDoodleScriptPrimitiveType::Ellipse,
		[Center, Radius, FillOpacity, &Brush](FDoodleScene& OutScene, const FPrimitiveDesc& InDesc)
		{
			return OutScene.Ellipses.AddEllipse({
				.Center = FVector2f(Center),
				.Radius = FVector2f(Radius),
				.FillOpacity = FillOpacity,
				.BrushStyle = Private::ToBrushStyle(Brush),
				.Desc = InDesc,
			});
		});
}

FDoodleScriptPrimitiveInfo UDoodleScriptSubsystem::AddTriangle(UDoodleSceneObject* Scene, FVector2D PointA, FVector2D PointB, FVector2D PointC, float FillOpacity, const FDoodleScriptBrush& Brush)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return {};
	}
	if (!Private::ValidatePoint(PointA, TEXT("PointA")))
	{
		return {};
	}
	if (!Private::ValidatePoint(PointB, TEXT("PointB")))
	{
		return {};
	}
	if (!Private::ValidatePoint(PointC, TEXT("PointC")))
	{
		return {};
	}
	if (!Private::ValidateOpacity(FillOpacity, TEXT("FillOpacity")))
	{
		return {};
	}
	if (!Private::ValidateBrush(Brush))
	{
		return {};
	}

	return AddPrimitive(*Scene, LOCTEXT("AddTriangle", "Add Doodle Triangle"), EDoodleScriptPrimitiveType::Triangle,
		[PointA, PointB, PointC, FillOpacity, &Brush](FDoodleScene& OutScene, const FPrimitiveDesc& InDesc)
		{
			return OutScene.Triangles.AddTriangle({
				.Points = { FVector2f(PointA), FVector2f(PointB), FVector2f(PointC) },
				.FillOpacity = FillOpacity,
				.BrushStyle = Private::ToBrushStyle(Brush),
				.Desc = InDesc,
			});
		});
}

TArray<FDoodleScriptPrimitiveInfo> UDoodleScriptSubsystem::MovePrimitives(UDoodleSceneObject* Scene, const TArray<FGuid>& PrimitiveIds, FVector2D Offset)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return {};
	}
	if (!Private::IsFiniteVector(Offset))
	{
		Private::RaiseError(Private::ErrorCode::InvalidArgument, TEXT("Offset"), FString::Printf(TEXT("The offset %s is not finite."), *Offset.ToString()));
		return {};
	}
	if (!Private::ValidatePrimitiveIds(Scene->GetScene(), PrimitiveIds))
	{
		return {};
	}

	TSet<FGuid> IdSet;
	IdSet.Append(PrimitiveIds);

	ModifyScene(*Scene, LOCTEXT("MovePrimitives", "Move Doodle Primitives"),
		[&IdSet, Offset](FDoodleScene& InOutScene)
		{
			return OffsetPrimitives(InOutScene, FScenePrimitiveIndices::Find(InOutScene, IdSet), FVector2f(Offset));
		});

	return Private::MakePrimitiveInfos(Scene->GetScene(), IdSet);
}

void UDoodleScriptSubsystem::RemovePrimitives(UDoodleSceneObject* Scene, const TArray<FGuid>& PrimitiveIds)
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/true))
	{
		return;
	}
	if (!Private::ValidatePrimitiveIds(Scene->GetScene(), PrimitiveIds))
	{
		return;
	}

	TSet<FGuid> IdSet;
	IdSet.Append(PrimitiveIds);

	ModifyScene(*Scene, LOCTEXT("RemovePrimitives", "Remove Doodle Primitives"),
		[&IdSet](FDoodleScene& InOutScene)
		{
			return UE::Doodle::RemovePrimitives(InOutScene, IdSet);
		});
}

TArray<FDoodleScriptPrimitiveObjects> UDoodleScriptSubsystem::GetObjectsUnderPrimitives(UDoodleSceneObject* Scene, const TArray<FGuid>& PrimitiveIds) const
{
	if (!Private::ValidateScene(Scene, /*bInForWrite*/false))
	{
		return {};
	}
	if (!Private::ValidatePrimitiveIds(Scene->GetScene(), PrimitiveIds))
	{
		return {};
	}

	const TSharedPtr<SEditorOverlay> Overlay = FindViewportOverlay(Private::FindActiveLevelViewport());
	const TSharedPtr<FDefaultMode> DefaultMode = Overlay.IsValid() ? Overlay->FindMode<FDefaultMode>() : nullptr;
	if (!DefaultMode.IsValid() || !DefaultMode->DrawsScene(Scene))
	{
		Private::RaiseError(Private::ErrorCode::NotSupported, TEXT("Scene"), TEXT("The doodle overlay on the level editor viewport does not draw the scene. OpenLevelEditorOverlay opens the overlay, and GetLevelEditorScene returns its drawing."));
		return {};
	}

	const TSharedRef<IEditorContext> Context = Overlay->GetOverlayContext();
	const TOptional<FIntPoint> CaptureSize = Context->GetCaptureSize();
	if (!CaptureSize.IsSet() || CaptureSize->X <= 0 || CaptureSize->Y <= 0)
	{
		Private::RaiseError(Private::ErrorCode::OperationFailed, TEXT("Viewport"), TEXT("The level editor viewport has no pixels to look under the scene in."));
		return {};
	}

	TArray<FPrimitiveCoverage> Coverages;
	if (!BuildPrimitiveCoverages(Coverages, Scene->GetScene(), PrimitiveIds))
	{
		Private::RaiseError(Private::ErrorCode::OperationFailed, TEXT("PrimitiveIds"), TEXT("The areas of the primitives could not be built."));
		return {};
	}

	// The canvas covers the viewport, so the canvas at the size of the viewport's pixels places the scene on them
	const FViewTransform Transform = DefaultMode->MakeCanvasTransform(FVector2f(*CaptureSize));

	struct FMaskEntry
	{
		int32 ResultIndex = INDEX_NONE;
		bool bTips = false;
		int32 CoveredCount = 0;
	};

	TArray<FDoodleScriptPrimitiveObjects> Results;
	Results.Reserve(PrimitiveIds.Num());

	// Each primitive has a mask of its area, and an arrow has a second one of its tips
	TArray<FPixelMask> Masks;
	Masks.Reserve(PrimitiveIds.Num() * 2);

	TArray<FMaskEntry> MaskEntries;
	MaskEntries.Reserve(PrimitiveIds.Num() * 2);

	// The primitives are rasterized together, because some enclose an area only together
	TArray<bool> CoversInside;
	TArray<FPixelMask> AreaMasks = RasterizeCoverages(Coverages, Transform, *CaptureSize, CoversInside);

	for (int32 Index = 0; Index < PrimitiveIds.Num(); ++Index)
	{
		const FPrimitiveCoverage& Coverage = Coverages[Index];

		FDoodleScriptPrimitiveObjects& Result = Results.AddDefaulted_GetRef();
		Result.Id = PrimitiveIds[Index];
		Result.bCoversInside = CoversInside[Index];

		MaskEntries.Add({ .ResultIndex = Index, .CoveredCount = AreaMasks[Index].GetCoveredCount() });
		Masks.Add(MoveTemp(AreaMasks[Index]));

		if (!Coverage.Tips.IsEmpty())
		{
			FPixelMask TipMask = RasterizeCoverageTips(Coverage, Transform, *CaptureSize);
			MaskEntries.Add({ .ResultIndex = Index, .bTips = true, .CoveredCount = TipMask.GetCoveredCount() });
			Masks.Add(MoveTemp(TipMask));
		}
	}

	const bool bVisited = Context->VisitCoveredObjects(Masks,
		[&Results, &MaskEntries](int32 InMaskIndex, const FEditorContextCoveredObject& InObject)
		{
			const FMaskEntry& MaskEntry = MaskEntries[InMaskIndex];
			FDoodleScriptPrimitiveObjects& Result = Results[MaskEntry.ResultIndex];
			TArray<FDoodleScriptCoveredObject>& Objects = MaskEntry.bTips
				? Result.PointedObjects
				: Result.Objects;
			Objects.Add(Private::MakeCoveredObject(InObject, MaskEntry.CoveredCount));
		});

	if (!bVisited)
	{
		Private::RaiseError(Private::ErrorCode::NotSupported, TEXT("Scene"), TEXT("The level editor viewport can't tell what it shows under the scene."));
		return {};
	}

	for (FDoodleScriptPrimitiveObjects& Result : Results)
	{
		Private::SortCoveredObjects(Result.Objects);
		Private::SortCoveredObjects(Result.PointedObjects);
	}
	return Results;
}

void UDoodleScriptSubsystem::ModifyScene(UDoodleSceneObject& InScene, const FText& InDescription, TFunctionRef<bool(FDoodleScene&)> InModify)
{
	const FScopedTransaction Transaction(InDescription);

	// Store one scene change per transaction
	if (GUndo)
	{
		const FGuid TransactionId = GUndo->GetContext().TransactionId;
		if (TransactionId != UndoTransactionId)
		{
			UndoTransactionId = TransactionId;
			UndoStoredScenes.Reset();
		}
	}

	TOptional<FDoodleScene> UndoScene;
	if (GUndo && InScene.HasAnyFlags(RF_Transactional) && !UndoStoredScenes.Contains(FObjectKey(&InScene)))
	{
		UndoScene.Emplace(InScene.GetScene());
	}

	if (!InModify(InScene.GetSceneMutable()))
	{
		return;
	}

	if (UndoScene.IsSet())
	{
		GUndo->StoreUndo(&InScene, MakeUnique<FSceneChange>(MoveTemp(*UndoScene)));
		UndoStoredScenes.Add(FObjectKey(&InScene));
	}
	InScene.Modify();
}

FDoodleScriptPrimitiveInfo UDoodleScriptSubsystem::AddPrimitive(UDoodleSceneObject& InScene, const FText& InDescription, EDoodleScriptPrimitiveType InType, TFunctionRef<int32(FDoodleScene&, const FPrimitiveDesc&)> InAdd)
{
	int32 Index = INDEX_NONE;
	ModifyScene(InScene, InDescription,
		[&Index, &InAdd](FDoodleScene& InOutScene)
		{
			Index = InAdd(InOutScene, FPrimitiveDesc{ .DrawOrder = Private::GetNextDrawOrder(InOutScene) });
			if (Index == INDEX_NONE)
			{
				return false;
			}
			InOutScene.MarkDirty();
			return true;
		});

	if (Index == INDEX_NONE)
	{
		Private::RaiseError(Private::ErrorCode::OperationFailed, TEXT("Scene"), TEXT("The primitive could not be added."));
		return {};
	}

	// The next stroke drawn by hand must go on top of the new primitive
	Private::ResetCanvasDrawOrders();

	return Private::MakePrimitiveInfo(InScene.GetScene(), InType, Index);
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
