// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IContentBrowserSingleton.h"
#include "Widgets/SCompoundWidget.h"

class SAssetView;

namespace UE::Editor::ContentBrowser
{
	// Widget to display the old asset based content browser
	// Currently does not contain any logic and simply displays a pre-existing widget that is supplied by SContentBrowser
	class SLegacyContentSource : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SLegacyContentSource) {}
		
		SLATE_END_ARGS()
		
		void Construct(const FArguments& InArgs);
		void SetContent(const TSharedRef<SWidget>& InWidget);
	private:
	};

}
