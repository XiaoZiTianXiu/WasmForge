// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "WorkflowOrientedApp/WorkflowTabFactory.h"

class IDetailsView;

namespace UE::MLDeformer
{
	class FMLDeformerEditorToolkit;

	struct FMLDeformerTimelineTabSummoner : public FWorkflowTabFactory
	{
	public:
		static const FName TabID;

		FMLDeformerTimelineTabSummoner(const TSharedRef<FMLDeformerEditorToolkit>& InEditor);
		virtual TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;
		virtual TSharedPtr<SToolTip> CreateTabToolTipWidget(const FWorkflowTabSpawnInfo& Info) const override;

	protected:
		FMLDeformerEditorToolkit* Editor = nullptr;
		TSharedPtr<IDetailsView> DetailsView;
	};
}	// namespace UE::MLDeformer
