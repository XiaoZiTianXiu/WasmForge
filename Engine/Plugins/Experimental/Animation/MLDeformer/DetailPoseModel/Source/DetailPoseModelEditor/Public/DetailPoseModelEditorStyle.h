// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::DetailPoseModel
{
	/**
	 * The styles used in the Detail Pose editor model.
	 * This contains things like colors for the label of the Detail Pose model rendered in the viewport.
	 */
	class DETAILPOSEMODELEDITOR_API FDetailPoseModelEditorStyle
		: public FSlateStyleSet
	{
	public:
		FDetailPoseModelEditorStyle();
		virtual ~FDetailPoseModelEditorStyle();

		static FDetailPoseModelEditorStyle& Get();
	};
}	// namespace UE::DetailPoseModel
