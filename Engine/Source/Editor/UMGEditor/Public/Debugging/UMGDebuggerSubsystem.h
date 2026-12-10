// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Debugging/WidgetLifetimeLogTypes.h"
#include "Debugging/WidgetLifetimeRecorder.h"
#include "EditorSubsystem.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "UMGDebuggerSubsystem.generated.h"

#define UE_API UMGEDITOR_API

/**
 * Debugs UMG at runtime. The widget lifetime log records every user widget constructed,
 * destructed, rebuilt or invalidated while PIE runs, filterable by name, class, event type
 * and player, and the same recording can be opened in the Widget Lifetime Log editor tab.
 * Load this when investigating which widgets are created, rebuilt or torn down in PIE.
 * Widget Blueprint authoring lives in WidgetBlueprintEditorSubsystem.
 */
UCLASS(MinimalAPI)
class UUMGDebuggerSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	/** The editor subsystem, or null when there is no editor. */
	static UE_API UUMGDebuggerSubsystem* Get();

	/** The recording behind the widget lifetime tools. The editor window reads it directly. */
	UE_API FWidgetLifetimeRecorder& GetWidgetLifetimeRecorder() const;

	// ---- Widget Lifetime Logger ----

	/**
	 * Starts recording Constructed, Destructed and Rebuilt events for every user widget, discarding
	 * events already captured. Query them with GetWidgetLifetimeEvents.
	 *
	 * @param BufferSize            Number of events retained before the oldest are dropped (counted in the status).
	 * @param bCaptureInvalidations Also record Invalidated events for each widget's root Slate widget.
	 *                              Off by default because a HUD invalidates every frame.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "UMG|WidgetLogger")
	UE_API void StartWidgetLifetimeLogging(int32 BufferSize = 16384, bool bCaptureInvalidations = false);

	/** Stops recording. Captured events stay queryable until ClearWidgetLifetimeLog or the next start. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "UMG|WidgetLogger")
	UE_API void StopWidgetLifetimeLogging();

	/** Discards all captured events. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "UMG|WidgetLogger")
	UE_API void ClearWidgetLifetimeLog();

	/** Returns whether recording is running plus how many events are held and were dropped. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "UMG|WidgetLogger")
	UE_API FUMGWidgetLifetimeLogStatus GetWidgetLifetimeLogStatus() const;

	/**
	 * Returns captured widget lifetime events, newest first.
	 *
	 * @param NameFilter      Case-insensitive substring of the widget name. Empty matches all.
	 * @param ClassFilter     Case-insensitive substring of the widget class name. Empty matches all.
	 * @param EventTypeFilter "Constructed", "Destructed", "Rebuilt" or "Invalidated", any case. Empty matches all.
	 * @param MaxCount        Events to return, newest first. 0 or less returns all.
	 * @param PlayerFilter    Local player index to keep. -1 keeps every player and widgets with no owning player.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "UMG|WidgetLogger")
	UE_API TArray<FUMGWidgetLifetimeEvent> GetWidgetLifetimeEvents(const FString& NameFilter = TEXT(""), const FString& ClassFilter = TEXT(""), const FString& EventTypeFilter = TEXT(""), int32 MaxCount = 100, int32 PlayerFilter = -1) const;

	/** Opens or focuses the Widget Lifetime Log editor tab, which shows the same recording. Returns false without a Slate UI. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "UMG|WidgetLogger")
	UE_API bool ShowWidgetLifetimeLogWindow();

	//~ Begin USubsystem
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem

	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override { return true; }
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider

private:
	TUniquePtr<FWidgetLifetimeRecorder> WidgetLifetimeRecorder;
};

#undef UE_API
