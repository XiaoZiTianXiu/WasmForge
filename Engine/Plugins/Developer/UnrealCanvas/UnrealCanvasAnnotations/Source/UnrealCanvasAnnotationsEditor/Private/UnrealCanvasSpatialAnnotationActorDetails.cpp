// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationActorDetails.h"
#include "DetailLayoutBuilder.h"
#include "GameFramework/Actor.h"
#include "UnrealCanvasSpatialAnnotationTargetActor.h"

TSharedRef<IDetailCustomization> FUnrealCanvasSpatialAnnotationActorDetails::MakeInstance()
{
	return MakeShared<FUnrealCanvasSpatialAnnotationActorDetails>();
}

void FUnrealCanvasSpatialAnnotationActorDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);
	// The module registers this layout only for the two annotation actor classes.
	const AActor* Actor = (Objects.Num() == 1) ? Cast<AActor>(Objects[0].Get()) : nullptr;
	if (!Actor)
	{
		return;
	}

	const bool bShowTransform = !Actor->IsA<AUnrealCanvasSpatialAnnotationTargetActor>();
	static const TSet<FName> AnnotationCategories = {
		FName("Unreal Canvas Annotation"),
		FName("UnrealCanvasAnnotation"),
	};
	static const TSet<FName> TransformCategories = {
		FName("TransformCommon"),
		FName("Transform"),
	};
	TArray<FName> CategoryNames;
	DetailBuilder.GetCategoryNames(CategoryNames);
	for (const FName& Category : CategoryNames)
	{
		if (!AnnotationCategories.Contains(Category) && !(bShowTransform && TransformCategories.Contains(Category)))
		{
			DetailBuilder.HideCategory(Category);
		}
	}
}
