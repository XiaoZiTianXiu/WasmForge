// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "KeyBlendingAbstraction.h"
#include "Misc/Attribute.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"

#define UE_API TWEENINGUTILSEDITOR_API

class FCurveEditor;

namespace UE::TweeningUtilsEditor
{
class FTweenModel;
struct FTweenModelUIEntry;

/**
 * Builds a tween model for the toolbar currently being created.
 * @param InHostIdentifier Identifies the editor the toolbar belongs to, so a model that only makes sense in some of them can bow out.
 * @param InCurveEditorAttr The curve editor the toolbar drives. Bound, but may resolve to null while no curve editor is open.
 * @return The model, or null to contribute nothing to this toolbar.
 */
DECLARE_DELEGATE_RetVal_TwoParams(TUniquePtr<FTweenModel>, FCreateTweenModelDelegate, FName, const TAttribute<TWeakPtr<FCurveEditor>>&);

/**
 * Lets a module contribute a tween function to every tween toolbar without the toolbars having to know about it.
 *
 * Most tween functions are pure key math, so they live in TweeningUtils and every toolbar lists them directly. A few
 * need domain knowledge a toolbar's own module cannot depend on - Blend To Mirror needs Control Rig, and CurveEditorTools
 * cannot depend on the ControlRig plugin. Those register here instead, and each toolbar appends whatever is registered.
 *
 * A registration is handed the host identifier of the toolbar being built and may return no model at all, which is how
 * Blend To Mirror stays out of the curve editors that have nothing to do with animation.
 *
 * Register during module startup: toolbars snapshot the registry when they are built, so anything registered after a
 * toolbar exists only shows up in toolbars created later.
 */
class FTweenModelRegistry
{
public:

	static UE_API FTweenModelRegistry& Get();

	/** Registers a model under InId, replacing any previous registration with the same id. */
	UE_API void RegisterModel(FName InId, EBlendFunction InBlendFunction, FCreateTweenModelDelegate InFactory);
	/** Removes the registration made under InId. Safe to call when nothing is registered under it. */
	UE_API void UnregisterModel(FName InId);

	/**
	 * Appends an entry for every registration whose factory produced a model.
	 * @param InHostIdentifier Identifies the editor the toolbar being built belongs to. Curve editor toolbars pass
	 * FCurveEditor::GetHostIdentifier(); an editor that owns its toolbar outright passes a name of its own.
	 */
	UE_API void AppendRegisteredModels(
		FName InHostIdentifier, const TAttribute<TWeakPtr<FCurveEditor>>& InCurveEditorAttr, TArray<FTweenModelUIEntry>& OutEntries
		) const;

private:

	struct FRegistration
	{
		FName Id;
		EBlendFunction BlendFunction;
		FCreateTweenModelDelegate Factory;
	};
	TArray<FRegistration> Registrations;
};
}

#undef UE_API
