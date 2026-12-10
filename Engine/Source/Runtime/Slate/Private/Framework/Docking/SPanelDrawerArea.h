// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/CurveSequence.h"
#include "Application/ThrottleManager.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/SCompoundWidget.h"

class FWeakWidgetPath;
class FWidgetPath;
class SDockTab;
class SDockingArea;

struct FFocusEvent;

namespace UE::Slate::Private
{

struct FPanelDrawerData
{
	FTabManager::FPanelDrawerSize Size;
	TSharedPtr<SDockTab> HostedTab;
};

/**
 * A widget that hold the content where a panel drawer can be invoked.
 */
class SPanelDrawerArea : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPanelDrawerArea)
		: _TopBandWidget(SNullWidget::NullWidget)
		{}
		/**
		 * Optional widget that fills the top region of the drawer's panel content.
		 */
		SLATE_ARGUMENT(TSharedRef<SWidget>, TopBandWidget)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<SWidget>& InContent);

	virtual ~SPanelDrawerArea();

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	void OpenPanel(bool bWithAnimation, const TSharedRef<UE::Slate::Private::FPanelDrawerData>& InData);
	void ClosePanel(bool bWithAnimation, bool bIsTabBeingTransfered = false);

	bool IsOpen() const;
	bool IsHostingTab(TSharedPtr<SDockTab> InDockTab) const;
	TSharedPtr<SDockTab> GetHostedTab() const;
	TSharedPtr<UE::Slate::Private::FPanelDrawerData> GetHostedPanelDrawerData() const;

private:
	void RequestSaveLayout();

	void SetupAnimationLayout();

	void SetupOpenedLayout();
	void SetupClosedLayout();

	void OnMainContentSlotResized(float InContentSlotSize);
	void OnPanelDrawerSlotResized(float InOpenPanelDrawerSize);

	float GetMainContentCoefficient() const;
	float GetPanelDrawerCoefficient() const;

	void PlayAnimation(bool bIsOpening);
	EActiveTimerReturnType UpdateAnimation(const double InCurrentTime, const float InDeltaTime);
	void UpdateAnimatedSlideWidth();

	FOptionalSize GetAnimatedWidthOverrideForSpacer() const;
	FOptionalSize GetAnimatedWidthOverrideForPanelDrawer() const;
	EVisibility GetAnimatedSpacerVisibility() const;
	EVisibility GetAnimatedDrawerPanelVisibility() const;

	void SetPanelDrawerData(TSharedPtr<UE::Slate::Private::FPanelDrawerData>&& InNewData);
	TSharedRef<SWidget> MakePanelDrawerContent() const;
	void OnFocusChanging(const FWeakWidgetPath& PreviousFocusPath, const FWidgetPath& NewWidgetPath, const FFocusEvent& InFocusEvent);


	bool bIsOpen = false;

	TSharedPtr<SWidget> AreaContent;
	TSharedPtr<SWidget> PanelDrawerContent;
	TSharedPtr<UE::Slate::Private::FPanelDrawerData> PanelDrawerData;

	/** Widget placed at the top of the drawer's panel content; supplied by the caller (defaults to SNullWidget). */
	TSharedRef<SWidget> TopBandWidget = SNullWidget::NullWidget;

	// Animation Data
	bool bRequestedAnimation = false;
	FCurveSequence OpenCloseAnimation;
	FThrottleRequest AnimationThrottle;
	TSharedPtr<FActiveTimerHandle> OpenCloseTimer;

	float DesiredOpenWidth = 0.f;
	// The animated include also sliding in of the splitter handle
	float AnimatedSlideWidth = 0.f;
};
}
