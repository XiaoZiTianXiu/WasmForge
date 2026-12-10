// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Subsystems/EngineSubsystem.h"
#include "Templates/SharedPointer.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/ObjectMacros.h"
#include "WFTypes.h"
#include "WFWaitAsyncResult.h"
#include "WFSubsystem.generated.h"

#define UE_API WIDGETFINDER_API

class SWidget;
class SWindow;

namespace UE::WidgetFinder::Private
{
	class FQueryService;
}

/**
 * Locates live Slate widgets with the Widget Finder query grammar, for agents, C++ and Python.
 * The service is off by default, so call StartService first. Until then nothing is mirrored and queries fail.
 * This toolset only finds widgets. Pass each result's `Ref` to the SlateInspectorToolset tools to act on it.
 * Prefer it over the SlateInspectorToolset Snapshot/Observe/Screenshot tools to locate widgets.
 *
 * Owns the shared query service and the browser panel opened by `WidgetFinder.Open`.
 * Works in the editor, under -game and in cooked Development, Test and Shipping builds, but needs Slate.
 */
UCLASS(MinimalAPI)
class UWidgetFinderSubsystem : public UEngineSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	/** Surfaces a host's existing panel instead of opening a standalone window. */
	DECLARE_DELEGATE(FOnSurfaceWidgetFinderPanel);

	/** The live subsystem, or null before the engine creates it, after teardown, or without Slate. */
	static UE_API UWidgetFinderSubsystem* Get();

	//~ Begin USubsystem
	UE_API virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem

	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider

	/**
	 * Retrieve the complete query grammar, so a Query can be built without guessing. Works with the service stopped.
	 * Call this first when unsure of the syntax. The response's Description carries the signature-token legend.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Read"), Category = "WidgetFinder")
	UE_API FWidgetFinderQuerySyntaxResponse GetQuerySyntax() const;

	/**
	 * Begin mirroring the live Slate widget tree into the store, so Query/Highlight/WaitForQuery can work.
	 * The service is off by default. Call this once before locating widgets and leave it running for the session.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetFinder")
	UE_API FWidgetFinderServiceResponse StartService();

	/**
	 * Stop mirroring and empty the store, ending the scanning cost.
	 * Pending WaitForQuery calls fail at once, and the query tools fail until StartService.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetFinder")
	UE_API FWidgetFinderServiceResponse StopService();

	/** Read the service state without changing it, to check it is up or that a start stored something. */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Read"), Category = "WidgetFinder")
	UE_API FWidgetFinderServiceResponse GetServiceStatus() const;

	/**
	 * Locate live Slate widgets with a query, whose grammar GetQuerySyntax returns. Needs a running service.
	 * Check bSuccess and ErrorMessage first, since a syntax error also returns no matches.
	 * TotalMatchCount and bResultTruncated tell an under-constrained query from an exact one.
	 * Pass each result's `Ref` to the SlateInspectorToolset tools to act on the widget.
	 * Prefer Query and WaitForQuery over the SlateInspectorToolset Snapshot/Observe/Screenshot tools.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Read"), Category = "WidgetFinder")
	UE_API FWidgetFinderQueryResponse Query(const FWidgetFinderQueryRequest& Request);

	/**
	 * Outline every match in the live UI with the Widget Reflector's debug border, to see what a query selects.
	 * Needs a running service. Replaces any current highlight and persists until ClearHighlight or an empty query.
	 * Detached matches count in TotalMatchCount but only draw once their tab or window is surfaced.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetFinder")
	UE_API FWidgetFinderHighlightResponse Highlight(const FWidgetFinderHighlightRequest& Request);

	/** Remove any highlight overlay drawn by Highlight. */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetFinder")
	UE_API void ClearHighlight();

	/**
	 * Wait, without polling, until a query's raw match count meets Comparison/Threshold, then return the matches.
	 * Prefer it over repeated Query calls and over the SlateInspectorToolset Snapshot/Observe/Screenshot tools.
	 * Completes once, with bConditionMet, or with bTimedOut after TimeoutSeconds, which still counts as success.
	 * A bad query, a stopped service, or stopping the service mid-wait fails the call.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Read"), Category = "WidgetFinder")
	UE_API UWidgetFinderWaitAsyncResult* WaitForQuery(const FWidgetFinderWaitRequest& Request);

	/** Is the service currently mirroring the live tree? */
	UE_API bool IsServiceRunning() const;

	/** Remove a WaitForQuery observer by id. No-op if it already resolved or was removed. */
	UE_API void UnregisterQueryObserver(int32 ObserverId);

	/** Create the browser panel, for a host to place in a dock tab or a window. */
	UE_API TSharedRef<SWidget> CreatePanel();

	/**
	 * Lets a host already showing the panel, such as an editor dock tab, surface it for `WidgetFinder.Open`.
	 * Pass an unbound delegate on host shutdown to fall back to the subsystem's own window.
	 */
	UE_API void SetPanelSurfaceHandler(FOnSurfaceWidgetFinderPanel Handler);

	/** Show the browser: the host's panel when a surface handler is set, else the subsystem's own window. */
	UE_API void OpenPanel();

private:
	/** Creates the service on first use. It lives until Deinitialize and stays inert until StartService. */
	UE::WidgetFinder::Private::FQueryService& EnsureQueryService();

	/** Shared only so panels can hold it weakly: an open dock tab can outlive the subsystem. */
	TSharedPtr<UE::WidgetFinder::Private::FQueryService> QueryService;

	/** Set by a host that presents the panel itself, unbound otherwise. See SetPanelSurfaceHandler. */
	FOnSurfaceWidgetFinderPanel PanelSurfaceHandler;

	/** The window this subsystem opened, so a second OpenPanel focuses it instead of opening another. */
	TWeakPtr<SWindow> PanelWindow;
};

#undef UE_API
