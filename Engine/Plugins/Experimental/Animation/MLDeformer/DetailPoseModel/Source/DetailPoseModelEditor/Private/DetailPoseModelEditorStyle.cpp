// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailPoseModelEditorStyle.h"
#include "Interfaces/IPluginManager.h"
#include "Styling/SlateStyleRegistry.h"
#include "Math/Color.h"
#include "Misc/Paths.h"

namespace UE::DetailPoseModel
{
	FDetailPoseModelEditorStyle::FDetailPoseModelEditorStyle()
		: FSlateStyleSet("DetailPoseModelEditorStyle")
	{
		const FString ResourceDir = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("DetailPoseModel"))->GetBaseDir(), TEXT("Resources"));
		SetContentRoot(ResourceDir);

		// Colors and sizes.
		Set("DetailPoseModel.EditorActor.WireframeColor", FLinearColor(0.0f, 1.0f, 1.0f));
		Set("DetailPoseModel.EditorActor.LabelColor", FLinearColor(0.0f, 1.0f, 1.0f));

		FSlateStyleRegistry::RegisterSlateStyle(*this);
	}

	FDetailPoseModelEditorStyle::~FDetailPoseModelEditorStyle()
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*this);
	}

	FDetailPoseModelEditorStyle& FDetailPoseModelEditorStyle::Get()
	{
		static FDetailPoseModelEditorStyle Inst;
		return Inst;
	}
}	// namespace UE::DetailPoseModel

#undef MLDEFORMER_IMAGE_BRUSH
