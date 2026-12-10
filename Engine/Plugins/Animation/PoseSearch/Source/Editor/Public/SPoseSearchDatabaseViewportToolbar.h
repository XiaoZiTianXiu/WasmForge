// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SCommonEditorViewportToolbarBase.h"


namespace UE::PoseSearch
{
	class SDatabaseViewport;

	class SPoseSearchDatabaseViewportToolBar : public SCommonEditorViewportToolbarBase
	{
	public:
		SLATE_BEGIN_ARGS(SPoseSearchDatabaseViewportToolBar)
		{}

		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TSharedPtr<SDatabaseViewport> InViewport);

		// ~SCommonEditorViewportToolbarBase interface
		virtual TSharedRef<SWidget> GenerateShowMenu() const override;
		// ~End of SCommonEditorViewportToolbarBase interface
	};
}
