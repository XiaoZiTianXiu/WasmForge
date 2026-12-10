// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Designer/MVVMDesignerPreviewResult.h"

class UUserWidget;
class UWidgetBlueprint;
struct FMVVMBlueprintViewBinding;

namespace UE::MVVM
{
	/**
	 * Editor-only utility for the design-time MVVM binding preview.
	 * Value transfer runs through the compiled UMVVMView attached to the design-time widget
	 * (see UMVVMViewClass::InitializeInEditor) so binding direction, bEnabled/bCompile, and
	 * conversion functions follow the compiled runtime semantics; this class only drives that
	 * view and provides the display-only read path for the per-row indicator.
	 */
	class FMVVMDesignerPreview
	{
	public:
		/**
		 * Resolve the binding's source path on the transient preview view-model and read the leaf
		 * value for display (per-row indicator + tooltip). Conversion-function bindings and
		 * function-getter sources read the destination leaf instead - the compiled view already
		 * wrote the resolved value there. Pure read; doesn't touch the canvas. Fields resolve
		 * against the generated class - the transient view-models and the preview widget are
		 * generated-class instances, so no SKEL remapping is involved.
		 */
		static FMVVMBindingPreviewResult Evaluate(
			const UWidgetBlueprint* WidgetBlueprint,
			const FMVVMBlueprintViewBinding& Binding,
			UUserWidget* DesignTimeWidget);

		/**
		 * Drive the compiled UMVVMView attached to the design-time widget: inject the transient
		 * preview view-models by context name, then initialize sources and bindings so the compiled
		 * runtime pipeline writes the canvas.
		 * Nested child WBP instances in the widget's hierarchy (recursively) are driven the same
		 * way against their own blueprint's contexts, children before parents.
		 * Returns false when the root widget carries no view (WBP never compiled with bindings) -
		 * the preview then shows its "compile to preview" state; nested children are driven
		 * regardless of the root's result.
		 */
		static bool EditorDriveCompiledView(
			const UWidgetBlueprint* WidgetBlueprint,
			UUserWidget* DesignTimeWidget);

		/**
		 * Toggle-off hygiene: uninitialize the design-time view's bindings and sources, if any,
		 * including the views of nested child WBP instances.
		 */
		static void EditorReleaseCompiledView(UUserWidget* DesignTimeWidget);

		/** True when the design-time widget carries a compiled UMVVMView the preview can drive. */
		static bool HasCompiledView(UUserWidget* DesignTimeWidget);
	};
} // namespace UE::MVVM
