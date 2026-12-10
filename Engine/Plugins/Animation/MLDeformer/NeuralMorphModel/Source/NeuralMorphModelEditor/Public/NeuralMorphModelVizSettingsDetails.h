// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MLDeformerMorphModelVizSettingsDetails.h"

namespace UE::NeuralMorphModel
{
	/**
	 * The neural morph model visualization settings detail customization.
	 * This is inherited from the Morph Model detail customization.
	 * We do not have to do anything else. We still need this class in order to do our
	 * detail customization correctly. Just using the Morph Model directly would cause issues.
	 */
	class FNeuralMorphModelVizSettingsDetails
		: public UE::MLDeformer::FMLDeformerMorphModelVizSettingsDetails
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance()
		{
			return MakeShareable(new FNeuralMorphModelVizSettingsDetails());
		}
	};
}	// namespace UE::NeuralMorphModel
