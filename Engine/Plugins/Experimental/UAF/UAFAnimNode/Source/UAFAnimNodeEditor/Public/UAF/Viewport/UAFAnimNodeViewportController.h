// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "UAF/Viewport/UAFViewportControllerBase.h"

#define UE_API UAFANIMNODEEDITOR_API

namespace UE::UAF::AnimNodeEditor
{

// Hosts the previewed asset as a single anim node instead of letting the asset factory pick a host
class FUAFAnimNodeViewportController : public Editor::FUAFViewportControllerBase
{
public:
	UE_API virtual ~FUAFAnimNodeViewportController() override;

	UE_API virtual void OnEnter(const FViewportContext& InViewportContext) override;
	UE_API virtual void OnExit(FAdvancedPreviewScene* InPreviewScene) override;

protected:
	UE_API virtual bool CanRunAsset(const UObject* InAsset) const override;
	UE_API virtual bool ApplyAsset(UUAFComponent* InComponent, UObject* InAsset) const override;

private:
	void StopListeningForInputKindChanges();

	// Rebuilds the preview when a save changes the input kind of the previewed anim tree.
	FDelegateHandle InputKindChangedHandle;
	FTSTicker::FDelegateHandle PendingRebuildHandle;
};

}

#undef UE_API
