// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

namespace UE::UMGWidgetPreview
{
	class IWidgetPreviewToolkit;
}

namespace UE::MVVM::Private
{

class SPreviewSourceView;
class SPreviewSourceEntry;

/** */
class SMVVMPreviewViewmodels : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMVVMPreviewViewmodels) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedPtr<UMGWidgetPreview::IWidgetPreviewToolkit> InPreviewEditor);

private:
	TSharedPtr<SWidget> SourcePanel;
	TSharedPtr<SWidget> BindingLog;
};

}
