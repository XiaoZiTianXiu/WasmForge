// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/Graph/MovieGraphConnectedPinUtils.h"
#include "DetailLayoutBuilder.h"
#include "Graph/Nodes/MovieGraphSetCVarValueNode.h"
#include "IDetailCustomization.h"

/** Customize how the Set Console Variable Value node appears in the details panel. */
class FMovieGraphSetCVarValueNodeCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FMovieGraphSetCVarValueNodeCustomization>();
	}

	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override
	{
		CustomizeDetails(*DetailBuilder);
	}

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
	{
		// These properties remain serialized for backward compatibility but must not appear alongside ConsoleVariables.
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphSetCVarValueNode, Name))->MarkHiddenByCustomization();
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphSetCVarValueNode, Value))->MarkHiddenByCustomization();
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphSetCVarValueNode, bOverride_Name))->MarkHiddenByCustomization();
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMovieGraphSetCVarValueNode, bOverride_Value))->MarkHiddenByCustomization();
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		// Dynamic properties only back promoted CVar value pins; the editable source of truth is the CVar array.
		DetailBuilder.HideCategory(TEXT("Properties"));
		UE::MovieRenderPipelineEditor::ApplyConnectedPinLockToNodeProperties(DetailBuilder);
	}
};
