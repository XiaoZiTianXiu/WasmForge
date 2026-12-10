// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SlateFwd.h"
#include "Animation/CurveSequence.h"
#include "Layout/Visibility.h"
#include "Widgets/SWidget.h"
#include "Editor/UnrealEdTypes.h"
#include "Application/ThrottleManager.h"
#include "EditorViewportLayout.h"
#include "TickableEditorObject.h"
#include "SEditorViewport.h"

class FAssetEditorViewportLayout;
class SAssetEditorViewportsOverlay;
class SWindow;
class SAssetEditorViewport;
class FEditorViewportTabContent;
class FViewportTabContent;

/** Arguments for constructing a viewport */
struct FAssetEditorViewportConstructionArgs
{
	FAssetEditorViewportConstructionArgs()
		: ViewportType(LVT_Perspective)
		, bRealtime(false)
	{}

	/** The viewport's parent layout */
	TSharedPtr<FAssetEditorViewportLayout> ParentLayout;
	/** The viewport's desired type */
	ELevelViewportType ViewportType;
	/** Whether the viewport should default to realtime */
	bool bRealtime;
	/** A config key for loading/saving settings for the viewport */
	FName ConfigKey;
	/** Widget enabled attribute */
	TAttribute<bool> IsEnabled;
};
using AssetEditorViewportFactoryFunction = TFunction<TSharedRef<SAssetEditorViewport>(const FAssetEditorViewportConstructionArgs&)>;


namespace EditorViewportConfigurationNames
{
	static const FName TwoPanesHoriz("TwoPanesHoriz");
	static const FName TwoPanesVert("TwoPanesVert");
	static const FName ThreePanesLeft("ThreePanesLeft");
	static const FName ThreePanesRight("ThreePanesRight");
	static const FName ThreePanesTop("ThreePanesTop");
	static const FName ThreePanesBottom("ThreePanesBottom");
	static const FName FourPanesLeft("FourPanesLeft");
	static const FName FourPanesRight("FourPanesRight");
	static const FName FourPanesTop("FourPanesTop");
	static const FName FourPanesBottom("FourPanesBottom");
	static const FName FourPanes2x2("FourPanes2x2");
	static const FName OnePane("OnePane");
}

/**
* Overlay wrapper class so that we can cache the size of the widget
* It will also store the ViewportLayout data because that data can't be stored
* per app; it must be stored per viewport overlay in case the app that made it closes.
*/
class SAssetEditorViewportsOverlay : public SCompoundWidget
{

public:

	SLATE_BEGIN_ARGS(SAssetEditorViewportsOverlay) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ARGUMENT(TSharedPtr<FViewportTabContent>, ViewportTab)
	SLATE_END_ARGS()

		UNREALED_API void Construct(const FArguments& InArgs);

	/** Default constructor */
	SAssetEditorViewportsOverlay()
		: CachedSize(FVector2D::ZeroVector)
	{}

	/** Overridden from SWidget */
	UNREALED_API virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Wraps SOverlay::AddSlot() */
	UNREALED_API SOverlay::FScopedWidgetSlotArguments AddSlot();

	/** Wraps SOverlay::RemoveSlot() */
	UNREALED_API void RemoveSlot();

	/**
	* Returns the cached size of this viewport overlay
	*
	* @return	The size that was cached
	*/
	UNREALED_API const FVector2D& GetCachedSize() const;

	/** Gets the  Viewport Tab that created this overlay */
	UNREALED_API TSharedPtr<FViewportTabContent> GetViewportTab() const;

private:

	/** Reference to the owning  viewport tab */
	TSharedPtr<FViewportTabContent> ViewportTab;

	/** The overlay widget we're containing */
	TSharedPtr< SOverlay > OverlayWidget;

	/** Cache our size, so that we can use this when animating a viewport maximize/restore */
	FVector2D CachedSize;
};

class FAssetEditorViewportPaneLayout
{
public:
	virtual ~FAssetEditorViewportPaneLayout() = default;

	/**
	 * Sets up the layout based on the specific layout configuration implementation.
	 *
	 * @param SpecificLayoutString		The layout string loaded from a file.
	 * @return The base widget representing the layout.  This is commonly a splitter.
	 */
	virtual TSharedRef<SWidget> MakeViewportLayout(TSharedPtr<FAssetEditorViewportLayout> InParentLayout, const FString& LayoutString) = 0;

	/**
	 * Returns the typename of this layout
	 * Generally one of EditorViewportConfigurationNames
	 */
	virtual const FName& GetLayoutTypeName() const = 0;

	UNREALED_API void LoadConfig(const FString& LayoutString, TFunction<void(const FString&, const FName)> LoadAdditionalLayoutInfoCallback = nullptr);

	UNREALED_API void SaveConfig(const FString& LayoutString, TFunction<void(const FString&)> SaveAdditionalLayoutInfoCallback = nullptr) const;

	virtual void ReplaceWidget(TSharedRef<SWidget> OriginalWidget, TSharedRef<SWidget> ReplacementWidget) = 0;

protected:
	UNREALED_API FString GetTypeSpecificLayoutString(const FString& LayoutString) const;
	virtual void SaveLayoutString(const FString& LayoutString) const {}
	virtual void LoadLayoutString(const FString& LayoutString) {}

	FName PerspectiveViewportConfigKey;
};

/** Event triggered on maximize animation process */
DECLARE_DELEGATE_OneParam(FOnMaximizeTransitionEvent, TSharedPtr<IEditorViewportLayoutEntity>);

/**
 * Base class for viewport layout configurations.
 * Handles maximizing, restoring, immersive mode, and visibility of specific viewports.
 */
class FAssetEditorViewportLayout : public TSharedFromThis<FAssetEditorViewportLayout>, public FEditorViewportLayout, public FTickableEditorObject
{
public:
	UNREALED_API FAssetEditorViewportLayout();
	UNREALED_API virtual ~FAssetEditorViewportLayout();

	/** Create an instance of a custom viewport from the specified viewport type name */
	UNREALED_API virtual TSharedRef<SWidget> FactoryViewport(FName InTypeName, const FAssetEditorViewportConstructionArgs& ConstructionArgs);

	UNREALED_API virtual void FactoryPaneConfigurationFromTypeName(const FName& InLayoutConfigTypeName) override;
	UNREALED_API virtual const FName GetActivePaneConfigurationTypeName() const override;

	/**
	 * Builds a viewport layout and returns the widget containing the layout
	 *
	 * @param InParentDockTab		The parent dock tab widget of this viewport configuration
	 * @param InParentTab			The parent tab object
	 * @param LayoutString			The layout string loaded from file to custom build the layout with
	 */
	UNREALED_API virtual TSharedRef<SWidget> BuildViewportLayout(TSharedPtr<SDockTab> InParentDockTab, TSharedPtr<FEditorViewportTabContent> InParentTab, const FString& LayoutString);

	/** Returns the parent tab content object */
	TWeakPtr< FEditorViewportTabContent > GetParentTabContent() const { return ParentTabContent; }

	/**
	 * Sets up the layout based on the specific layout configuration implementation.
	 * 
	 * @param LayoutString		The layout string loaded from a file.
	 * @return The base widget representing the layout.  This is commonly a splitter.
	 */
	UE_DEPRECATED(5.0, "This functionality has moved to the layout configurations. Use BuildViewportLayout.")
	UNREALED_API virtual TSharedRef<SWidget> MakeViewportLayout(const FString& LayoutString) final;

	UNREALED_API virtual void LoadConfig(const FString& LayoutString);
	UNREALED_API virtual void SaveConfig(const FString& LayoutString) const;

	/**
	 * Makes a request to maximize a specific viewport and hide the others in this layout
	 *
	 * @param	ViewportToMaximize	The viewport that should be maximized
	 * @param	bWantMaximize		True to maximize or false to "restore"
	 * @param	bWantImmersive		True to perform an "immersive" maximize, which transitions the viewport to fill the entire application window
	 * @param	bAllowAnimation		True if an animated transition should be used
	 */
	UNREALED_API void RequestMaximizeViewport(FName ViewportToMaximize, const bool bWantMaximize, const bool bWantImmersive, const bool bAllowAnimation = true);

	/** Checks to see if the specified viewport supports maximizing one pane */
	bool IsMaximizeSupported() const { return bIsMaximizeSupported; }

	/** @return true if any viewport is maximized */
	bool IsMaximized() const { return bIsMaximized; }

	/**
	 * Checks to see if the specified viewport is maximized
	 *
	 * @param InViewport	The viewport to check
	 * @return true if the viewport is maximized, false otherwise
	 */
	UNREALED_API bool IsViewportMaximized(FName InViewport) const;

	/**
	 * Checks to see if the specified viewport is in immersive mode
	 *
	 * @param InViewport	The viewport to check
	 * @return true if the viewport is immersive, false otherwise
	 */
	UNREALED_API bool IsViewportImmersive(FName InViewport) const;

	/**
	 * Checks to see the specified viewport is visible in this layout.
	 * A viewport is visible in a layout if the layout is visible and the viewport is the maximized viewport or there is no maximized viewport.
	 *
	 * @param InViewport	The viewport within this layout that should be checked
	 * @return true if the viewport is visible.
	 */
	UNREALED_API bool IsViewportVisible(FName InViewport) const;

	/** Returns whether a viewport animation is currently taking place */
	bool IsTransitioning() const { return bIsTransitioning; }

	/** Tells this layout whether it was the initial layout or replaced an existing one when the user switched layouts */
	void SetIsReplacement(bool bInIsReplacement) { bIsReplacement = bInIsReplacement; }

	/** FTickableEditorObject interface */
	UNREALED_API virtual void Tick(float DeltaTime) override;
	UNREALED_API virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override { return TStatId(); }

	/** Return the current active viewports. If maximized or immersive, returns the maximized viewport; else returns all viewports of the layout. */
	UNREALED_API TArray<TSharedPtr<IEditorViewportLayoutEntity>> GetActiveViewportEntities() const;

protected:
	/**
	 * Maximizes a specific viewport and hides the others in this layout
	 *
	 * @param	ViewportToMaximize	The viewport that should be maximized
	 * @param	bWantMaximize		True to maximize or false to "restore"
	 * @param	bWantImmersive		True to perform an "immersive" maximize, which transitions the viewport to fill the entire application window
	 * @param	bAllowAnimation		True if an animated transition should be used
	 */
	UNREALED_API void MaximizeViewport(FName ViewportToMaximize, const bool bWantMaximize, const bool bWantImmersive, const bool bAllowAnimation);

	/** Override to invalidate/redraw viewports after maximize transitions. Default is empty. */
	virtual void InvalidateViewports() {}

	FOnMaximizeTransitionEvent& GetOnMaximizeTransitionEvent() { return OnMaximizeTransitionEvent;}

	/**
	 * Delegate called to get the visibility of the non-maximized viewports.
	 * The non-maximized viewports are not visible if there is a maximized viewport on top of them.
	 */
	UNREALED_API virtual EVisibility OnGetNonMaximizedVisibility() const;

	/** Returns the widget position for viewport transition animations */
	UNREALED_API FVector2D GetMaximizedViewportPositionOnCanvas() const;

	/** Returns the widget size for viewport transition animations */
	UNREALED_API FVector2D GetMaximizedViewportSizeOnCanvas() const;

	/** If a viewport animation is in progress, finishes that transition immediately */
	UNREALED_API void FinishMaximizeTransition();

	/** Begins a draw throttle for responsiveness when animating a viewport's size */
	UNREALED_API void BeginThrottleForAnimatedResize();

	/** Ends a draw throttle for responsiveness when animating a viewport's size */
	UNREALED_API void EndThrottleForAnimatedResize();

	/** Called in LoadConfig for derived types of layout to init values common to all types */
	UNREALED_API void InitCommonLayoutFromString(const FString& LayoutString, const FName PerspectiveViewportKey);

	/** Called in SaveConfig for derived types of layout to save values common to all types */
	UNREALED_API void SaveCommonLayoutString(const FString& SpecificLayoutString) const;

protected:
	/** The overlay widget that handles what viewports should be on top (non-maximized or maximized) */
	TWeakPtr< SAssetEditorViewportsOverlay > ViewportsOverlayPtr;

	/** The parent tab content object where this layout resides */
	TWeakPtr< FEditorViewportTabContent > ParentTabContent;

	/** The parent tab where this layout resides */
	TWeakPtr< SDockTab > ParentTab;

	TSharedPtr<FAssetEditorViewportPaneLayout> LayoutConfiguration;

	/** True if we've started an animation and are waiting for it to finish */
	bool bIsTransitioning = false;

	/** Curve for animating from a "restored" state to a maximized state */
	FCurveSequence MaximizeAnimation;

	/** The current maximized viewport if any */
	FName MaximizedViewport;

	/** True if the user selected this layout, false if it's the initial layout loaded */
	bool bIsReplacement = false;

	/** Temporarily set to true while we are querying layout metrics and want all widgets to be visible */
	bool bIsQueryingLayoutMetrics = false;

	/** True if the layout supports maximizing one viewport, false if the feature is disabled */
	bool bIsMaximizeSupported = true;

	/** True if we're currently maximized */
	bool bIsMaximized = false;

	/** True when transitioning from a maximized state */
	bool bWasMaximized = false;

	/** True if we're currently in immersive mode */
	bool bIsImmersive = false;

	/** True when transitioning from an immersive state */
	bool bWasImmersive = false;

	/** Window-space start position of the viewport that's currently being maximized */
	FVector2D MaximizedViewportStartPosition = FVector2D::ZeroVector;

	/** Window-space start size of the viewport that's currently being maximized */
	FVector2D MaximizedViewportStartSize = FVector2D::ZeroVector;

	/** When maximizing viewports, this stores the widget we create to wrap the viewport */
	TSharedPtr<SWidget> ViewportsOverlayWidget;

	/** Dummy widget that we'll inline-replace viewport widgets with while a view is maximized */
	TSharedPtr<SWidget> ViewportReplacementWidget;

	/** Caches the window that our widgets are contained within */
	TWeakPtr<SWindow> CachedOwnerWindow;

	/** Viewport resize draw throttle request */
	FThrottleRequest ViewportResizeThrottleRequest;

	/** On maximize transition event */
	FOnMaximizeTransitionEvent OnMaximizeTransitionEvent;

	/**
	 * Maximize commands can be queued up at startup to be executed on the first tick.
	 * This is necessary, because these commands can't be executed until the viewport has a parent window,
	 * which might not be there upon viewport initialization.
	 */
	struct FMaximizeViewportCommand
	{
		FMaximizeViewportCommand(FName InViewport, bool bInMaximize, bool bInImmersive, bool bInToggle = true, bool bInAllowAnimation = true)
			: Viewport(InViewport)
			, bMaximize(bInMaximize)
			, bImmersive(bInImmersive)
			, bToggle(bInToggle)
			, bAllowAnimation(bInAllowAnimation)
		{}

		FName Viewport;
		bool bMaximize;
		bool bImmersive;
		bool bToggle;
		bool bAllowAnimation;
	};
	TArray<FMaximizeViewportCommand> DeferredMaximizeCommands;
};
