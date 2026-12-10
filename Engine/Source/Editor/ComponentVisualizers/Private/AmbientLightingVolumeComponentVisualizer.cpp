// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AmbientLightingVolumeComponentVisualizer.h"

#include "Components/ActorComponent.h"
#include "Components/AmbientLightingVolumeComponent.h"
#include "SceneView.h"
#include "PrimitiveDrawingUtils.h"

void FAmbientLightingVolumeComponentVisualizer::DrawVisualization(const UActorComponent* Component, const FSceneView* View, FPrimitiveDrawInterface* PDI)
{
	if (View->Family->EngineShowFlags.CompositeEditorPrimitives)
	{
		const UAmbientLightingVolumeComponent* AmbientLightingVolume = Cast<const UAmbientLightingVolumeComponent>(Component);
		if (AmbientLightingVolume != NULL)
		{
			FTransform AmbientLightingVolumeTransform = AmbientLightingVolume->GetComponentTransform();

			FVector Scale = AmbientLightingVolumeTransform.GetScale3D();
			Scale = Scale - AmbientLightingVolume->SoftTransitionDistance;
			Scale = FVector::Max(Scale, FVector::Zero());
			FTransform AmbientLightingVolumeTransformInner = FTransform(AmbientLightingVolumeTransform.GetRotation(), AmbientLightingVolumeTransform.GetTranslation(), Scale);

			if(AmbientLightingVolume->VolumeShape == UAmbientLightingVolumeComponentShape::Sphere)
			{
				// Draw ambient lighting volume spherical shape radius
				DrawWireSphereAutoSides(PDI, AmbientLightingVolumeTransform,      FColor(255, 220, 150), 1.0f, SDPG_World);
				DrawWireSphereAutoSides(PDI, AmbientLightingVolumeTransformInner, FColor(255, 220, 100), 1.0f, SDPG_World);
			}
			else
			{
				// Draw ambient lighting volume box shape extent
				FBox BoxExtent = FBox::BuildAABB(FVector::Zero(), FVector::One());
				DrawWireBox(PDI, AmbientLightingVolumeTransform.ToMatrixWithScale(),      BoxExtent, FColor(255, 220, 150), SDPG_World);
				DrawWireBox(PDI, AmbientLightingVolumeTransformInner.ToMatrixWithScale(), BoxExtent, FColor(255, 220, 100), SDPG_World);
			}

		}
	}
}
