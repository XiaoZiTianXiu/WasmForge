// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NeuralMorphEditorProjectSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NeuralMorphEditorProjectSettings)

#define LOCTEXT_NAMESPACE "NeuralMorphEditorProjectSettings"

const UNeuralMorphEditorProjectSettings* UNeuralMorphEditorProjectSettings::Get()
{ 
	return GetDefault<UNeuralMorphEditorProjectSettings>();
}

#if WITH_EDITOR
	FText UNeuralMorphEditorProjectSettings::GetSectionText() const 
	{ 
		return LOCTEXT("NeuralMorphModelProjectSettingsName", "Neural Morph Model"); 
	}

	FText UNeuralMorphEditorProjectSettings::GetSectionDescription() const
	{
		return LOCTEXT("NeuralMorphModelProjectSettingsDescription", "Configure project wide settings related to the Neural Morph Model, which is part of the ML Deformer.");
	}
#endif

#undef LOCTEXT_NAMESPACE
