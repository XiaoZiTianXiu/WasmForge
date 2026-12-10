// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VisualLogger/VisualLoggerDefines.h"

/**
 * Compile-time gate for the SlateIM control panel.
 * Either VLog arm being live makes the panel meaningful; Shipping / Test exclude it because the interactive UI is dev-only.
 * UE_DEBUG_RECORDING_ENABLED and UE_DEBUG_RENDERING_ENABLED can still be true in Shipping/Test (trace recording, QA debug-draw), so the build-type predicate is not redundant.
 */
#ifndef UE_VISUAL_DEBUG_CONTROL_PANEL_ENABLED
#define UE_VISUAL_DEBUG_CONTROL_PANEL_ENABLED \
	((UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED) && !UE_BUILD_SHIPPING && !UE_BUILD_TEST)
#endif

#if UE_VISUAL_DEBUG_CONTROL_PANEL_ENABLED

#include "AutoRTFM.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/SlateIMStringFilter.h"
#include "SlateIMWidgetBase.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"

/**
 * SlateIM control panel for the runtime visual-debug subsystems (VLog + UE::DebugDraw), exposed as a tabbed UI.
 *
 * Tabs:
 *   - "Categories" - per-category VLog filters (record / render bits, verbosity caps, label gates), primary verbosity toggles, ImmediateRender, search, bulk apply, reset.
 *                    Editor-only deep-links to UVisualLoggerSettings / UVisualLoggerUserSettings.
 *   - "DebugDraw"  - every CVar in UE::DebugDraw::CVarNames, plus a Re-bake button next to Text.FontSize.
 *                    Glyph atlas is baked once at module init; FontSize changes need an explicit rebake.
 *
 * Module is Type=Runtime so the panel runs in standalone game builds and cook tools; editor-only shortcuts (settings deep-links) are #if WITH_EDITOR gated internally.
 * Toggle via console command: vislog.ToggleControlPanel.
 *
 * AUTORTFM_DISABLE on the whole class:
 *   FVisualLogger::SetCategory* and ResetAllCategoryFiltersToDefault are AUTORTFM_DISABLE (their TMap mutations are not transactionally rollback-safe).
 *   DrawCategoriesTab forwards Slate clicks straight into those setters, so every member function must inherit the attribute.
 *   Dispatcher safety: FSlateIMWidgetBase::DrawWidget is bound to FSlateApplication::OnPreTick (SlateIM/Private/SlateIMWidgetBase.cpp:31).
 *   OnPreTick fires from FSlateApplication::Tick on the game thread, outside any closed AutoRTFM transaction.
 *   Callers MUST NOT invoke DrawWindow or any public method from inside a closed transaction.
 */
class AUTORTFM_DISABLE FVisualDebugControlPanel final : public FSlateIMWindowBase
{
public:
	FVisualDebugControlPanel();

	virtual void EnableWidget() override;

protected:
	virtual void DrawWindow(float DeltaTime) override;

private:
	struct FFilterEntry
	{
		FName CategoryName;
		FString DisplayName;
		bool bShouldRecord = false;
		bool bShouldRender = false;
		bool bRecordLabel = false;
		bool bRenderLabel = false;
		int32 RecordingVerbosityIndex = 0;
		int32 RenderingVerbosityIndex = 0;
	};

	void DrawVLogSpecificTab(float DeltaTime);
	void DrawDebugDrawTab();

	/**
	 * One bulk-apply arm row (verbosity combo + Apply / Enable all / Disable all / Enable labels / Disable labels buttons).
	 * Recording and rendering arms share the layout; only the labels, the active gate, the bulk-index ref, and the three setter callbacks differ.
	 */
	void DrawBulkApplyArm(const TCHAR* ArmLabel,
		bool bVerbosityActive,
		int32& BulkVerbosityIndex,
		const TArray<FString>& VerbosityOptions,
		bool bHasFilteredRows,
		TFunctionRef<void(int32)> ApplyVerbosity,
		TFunctionRef<void(bool)> SetAll,
		TFunctionRef<void(bool)> SetAllLabels);

	void RefreshSnapshot();
	void RefreshFilteredView();
	void ApplyBulkRecordingVerbosity(int32 VerbosityIndex);
	void ApplyBulkRenderingVerbosity(int32 VerbosityIndex);
	void SetAllFilteredShouldRecord(bool bShouldRecord);
	void SetAllFilteredShouldRender(bool bShouldRender);
	void SetAllFilteredRecordLabel(bool bRecordLabel);
	void SetAllFilteredRenderLabel(bool bRenderLabel);

	TArray<FFilterEntry> Entries;
	TArray<int32> FilteredIndices;
	FSlateIMStringFilter NameFilter;

	int32 BulkRecordingVerbosityIndex = 0;
	int32 BulkRenderingVerbosityIndex = 0;

	float TimeSinceLastRefresh = 0.0f;
	bool bAutoRefresh = true;
	bool bBulkSelectionInitialized = false;
	bool bNeedsSnapshotRefresh = true;
};

#endif // UE_VISUAL_DEBUG_CONTROL_PANEL_ENABLED
