// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeatures.h"
#include "Hash/ShaderHash.h"
#include "Templates/Function.h"

struct FShaderAuditSession;
class FMenuBuilder;
class SWidget;

/**
 * Identifies one or more shaders for context-menu actions issued by an extension.
 * Carries everything an extension needs to look up bytecode and metadata without
 * ShaderAuditCore depending on ShaderProcessor / shader-format modules.
 *
 * To resolve a hash back to a session entry (e.g. for the shader's target format), use:
 *   const int32* Id = Session->ShaderHashToIndex.Find(Hash);
 *   const int32 EntryIdx = Session->UniqueShaders[*Id].FirstEntryIdx;
 *   const FStableShaderKeyAndValue& Entry = Session->StableShaderKeyAndValueArray[EntryIdx];
 */
struct FShaderAuditMenuShaderContext
{
	/** Session the shaders belong to. Guaranteed valid for the lifetime of the menu callback. */
	const FShaderAuditSession* Session = nullptr;

	/** Selected shader OutputHashes. Never empty when the hook is invoked. */
	TConstArrayView<FShaderHash> Hashes;
};

/** Aggregated callback used by per-shader views (raw SHK list, shader detail panel) to let
 *  extensions append entries to a shader's right-click context menu. */
DECLARE_DELEGATE_TwoParams(FOnBuildShaderContextMenu, FMenuBuilder& /*MenuBuilder*/, const FShaderAuditMenuShaderContext& /*ShaderContext*/);

/**
 * A single contribution an extension makes to the session view UI.
 * An extension may return multiple contributions (e.g. a toolbar button AND a view tab).
 */
struct FShaderAuditExtensionContribution
{
	/** If non-empty, a view tab button with this label is added to the toolbar and
	 *  a corresponding slot is created in the view switcher. */
	FText ViewTabLabel;

	/** Factory for the view tab widget. Required when ViewTabLabel is set. */
	TFunction<TSharedRef<SWidget>(TSharedPtr<FShaderAuditSession>)> CreateViewWidget;

	/** Factory for a widget appended to the toolbar. May be null. */
	TFunction<TSharedRef<SWidget>(TSharedPtr<FShaderAuditSession>)> CreateToolbarWidget;
};

/**
 * Extension point for the ShaderAudit session view.
 *
 * Modules implement this interface and register via IModularFeatures to contribute
 * toolbar widgets, view tabs, and session lifecycle behavior to ShaderAudit -- without
 * any compile-time dependency from ShaderAudit to the extension module.
 *
 * Registration:
 *   IModularFeatures::Get().RegisterModularFeature(IShaderAuditExtension::FeatureName, this);
 *
 * The session view discovers all registered extensions and integrates their contributions.
 * Late registration (after the view is already constructed) is supported.
 */
class IShaderAuditExtension : public IModularFeature
{
public:
	static inline const FName FeatureName = TEXT("ShaderAuditExtension");

	virtual ~IShaderAuditExtension() = default;

	/** Unique identifier for this extension (used as key in ExtensionData maps). */
	virtual FName GetExtensionId() const = 0;

	/** Human-readable name shown in UI (e.g. tooltips). */
	virtual FText GetDisplayName() const = 0;

	/** Return the UI contributions this extension makes to each session view. */
	virtual TArray<FShaderAuditExtensionContribution> GetContributions() const = 0;

	/** Called when a session finishes loading. Use to auto-attach data, kick off background work, etc. */
	virtual void OnSessionLoaded(TSharedPtr<FShaderAuditSession> Session) {}

	/** Called when a session is about to be closed. Clean up any external state. */
	virtual void OnSessionClosed(int32 SessionId) {}

	/**
	 * Append entries to the right-click context menu of a single shader in views
	 * that show per-shader rows (raw SHK list, treemap shader-detail panel).
	 * Default implementation adds nothing.
	 */
	virtual void ExtendShaderContextMenu(FMenuBuilder& MenuBuilder, const FShaderAuditMenuShaderContext& ShaderContext) const {}
};
