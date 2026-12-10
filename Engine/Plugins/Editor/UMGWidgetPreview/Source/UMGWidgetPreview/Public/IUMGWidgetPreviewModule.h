// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/DelegateCombinations.h"
#include "Framework/Docking/TabManager.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

extern const FLazyName UMGWidgetPreviewAppIdentifier;

namespace UE::UMGWidgetPreview
{
	class IWidgetPreviewToolkit;
}

/** The public interface of the UMG widget preview (editor) module. */
class IUMGWidgetPreviewModule
	: public IModuleInterface
{
public:
	DECLARE_EVENT_TwoParams(IUMGWidgetPreviewModule, FOnRegisterTabs, const TSharedPtr<UE::UMGWidgetPreview::IWidgetPreviewToolkit>&, const TSharedRef<FTabManager>&);
	virtual FOnRegisterTabs& OnRegisterTabsForEditor() = 0;
};
