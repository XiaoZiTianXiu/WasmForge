// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTrajectoryDrawing.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "DrawDebugLibrary.h"

namespace UE::AnimGenOffline
{
	void DrawGeneratedTrajectory(const FDebugDrawer& Drawer,
	                             const UAnimGenOfflineGeneratorSection& Section,
	                             const FGeneratedTrajectoryDrawParams& Params)
	{
		// The trajectory transforms are what the bake keys onto the actor's transform track, one per
		// generated frame in world space, so connecting them shows the exact path the actor travels.
		const FAnimGenOfflineFrameData& FrameData = Section.GetFrameData();
		if (!FrameData.IsValid() || !FrameData.ShouldTrajectoryDriveActor())
		{
			return;
		}

		const TArray<FTransform>& TrajectoryTransforms = FrameData.GetTrajectoryTransforms();
		if (TrajectoryTransforms.Num() < 2)
		{
			return;
		}

		const FLinearColor LineColor = GetDefault<UAnimGenOfflineEditorSettings>()->GetGeneratedTrajectoryLineColor();
		const FDrawDebugLineStyle LineStyle(LineColor, Params.LineThicknessCm);
		const FVector LineLift(0.0, 0.0, Params.LineLiftZCm);

		FVector PreviousPosition = TrajectoryTransforms[0].GetTranslation() + LineLift;
		for (int32 FrameIndex = 1; FrameIndex < TrajectoryTransforms.Num(); ++FrameIndex)
		{
			const FVector CurrentPosition = TrajectoryTransforms[FrameIndex].GetTranslation() + LineLift;
			UDrawDebugLibrary::DrawDebugLine(Drawer, PreviousPosition, CurrentPosition, LineStyle);
			PreviousPosition = CurrentPosition;
		}
	}
}
