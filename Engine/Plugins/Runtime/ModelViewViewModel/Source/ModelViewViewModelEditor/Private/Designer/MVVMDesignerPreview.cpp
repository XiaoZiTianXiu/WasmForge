// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Designer/MVVMDesignerPreview.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Editor.h"
#include "INotifyFieldValueChanged.h"
#include "MVVMBlueprintView.h"
#include "MVVMBlueprintViewBinding.h"
#include "MVVMBlueprintViewModelContext.h"
#include "MVVMEditorSubsystem.h"
#include "MVVMPropertyPath.h"
#include "MVVMSubsystem.h"
#include "MVVMWidgetBlueprintExtension_View.h"
#include "Math/Color.h"
#include "Styling/SlateColor.h"
#include "Types/MVVMFieldVariant.h"
#include "UObject/Class.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include "View/MVVMView.h"
#include "WidgetBlueprint.h"

namespace UE::MVVM
{
namespace Private
{
	static UMVVMBlueprintView* GetBlueprintView(const UWidgetBlueprint* WidgetBlueprint)
	{
		if (!WidgetBlueprint)
		{
			return nullptr;
		}
		UMVVMWidgetBlueprintExtension_View* Extension = const_cast<UMVVMWidgetBlueprintExtension_View*>(UMVVMWidgetBlueprintExtension_View::GetExtension<UMVVMWidgetBlueprintExtension_View>(WidgetBlueprint));
		return Extension ? Extension->GetBlueprintView() : nullptr;
	}

	/** Stringify a leaf property's value off Container into a designer-friendly token (used for the hover tooltip). */
	static FString StringifyPropertyValue(const FProperty* Property, const UObject* Container)
	{
		if (!Property || !Container)
		{
			return FString();
		}

		// ExportText is not tooltip friendly for these two: FText exports as its NSLOCTEXT wrapper
		// and object refs export as full path names.
		if (const FTextProperty* TextProperty = CastField<FTextProperty>(Property))
		{
			return TextProperty->GetPropertyValue_InContainer(Container).ToString();
		}
		if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			UObject* Object = ObjectProperty->GetObjectPropertyValue_InContainer(Container);
			return Object ? Object->GetName() : FString(TEXT("None"));
		}

		// Delta must be null: a value compared against itself deltas out to empty, so structs
		// would stringify to "()" instead of their contents.
		FString Out;
		Property->ExportText_InContainer(0, Out, Container, nullptr, nullptr, PPF_None);
		return Out;
	}

	/** Extract an FLinearColor from a color-typed leaf value so the per-row indicator can draw a swatch. */
	static TOptional<FLinearColor> ExtractColor(const FProperty* Property, const UObject* Container)
	{
		const FStructProperty* StructProperty = CastField<const FStructProperty>(Property);
		if (!StructProperty || !Container)
		{
			return TOptional<FLinearColor>();
		}
		const void* ValuePtr = StructProperty->ContainerPtrToValuePtr<void>(Container);
		if (StructProperty->Struct == TBaseStructure<FLinearColor>::Get())
		{
			return *static_cast<const FLinearColor*>(ValuePtr);
		}
		if (StructProperty->Struct == TBaseStructure<FColor>::Get())
		{
			return FLinearColor::FromSRGBColor(*static_cast<const FColor*>(ValuePtr));
		}
		if (StructProperty->Struct == TBaseStructure<FSlateColor>::Get())
		{
			// Foreground modes resolve against the owning widget's style, which isn't available here.
			const FSlateColor* SlateColor = static_cast<const FSlateColor*>(ValuePtr);
			if (SlateColor->IsColorSpecified())
			{
				return SlateColor->GetSpecifiedColor();
			}
		}
		return TOptional<FLinearColor>();
	}

	/** Returns the cached design-time VM instance for (WidgetBlueprint, ViewModelGuid), allocating one if missing. */
	static UObject* GetOrCreatePreviewVMInstance(const UWidgetBlueprint* WidgetBlueprint, FGuid ViewModelGuid, UClass* ViewModelClass, UUserWidget* DesignTimeWidget)
	{
		UMVVMEditorSubsystem* EditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>() : nullptr;
		return EditorSubsystem ? EditorSubsystem->GetOrCreatePreviewViewModel(WidgetBlueprint, ViewModelGuid, ViewModelClass, DesignTimeWidget) : nullptr;
	}

	/**
	 * Resolve one non-leaf object hop as a pure read. The property is re-resolved by name on the
	 * container's actual class, matching the leaf reads: authored references can carry a stale
	 * owner (e.g. a pre-reinstancing class) whose offsets don't match this instance. Function hops
	 * return nullptr - nothing is ever invoked from the per-frame display path.
	 */
	static UObject* EvaluateObjectHop(UObject* Container, const FMVVMConstFieldVariant& Variant)
	{
		if (!Variant.IsProperty())
		{
			return nullptr;
		}
		const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Container->GetClass()->FindPropertyByName(Variant.GetName()));
		return ObjectProperty ? ObjectProperty->GetObjectPropertyValue_InContainer(Container) : nullptr;
	}

	static bool IsStructHop(const UObject* Container, const FMVVMConstFieldVariant& Variant)
	{
		return Variant.IsProperty() && CastField<FStructProperty>(Container->GetClass()->FindPropertyByName(Variant.GetName())) != nullptr;
	}

	/** The compiled view wrote the value, but the display read can't follow the path to show it. */
	static FMVVMBindingPreviewResult MakeAppliedToCanvasResult()
	{
		FMVVMBindingPreviewResult Result;
		Result.bResolved = true;
		Result.bHasValue = true;
		Result.DisplayText = FString(TEXT("(applied to canvas)"));
		return Result;
	}

	/**
	 * Display read off the binding's destination leaf. Used when the source is not a plain property
	 * path (conversion-function bindings, function-getter sources): the compiled view already wrote
	 * the resolved value to the canvas, so read it back instead of re-invoking functions every frame.
	 * Function-setter destinations have no property to read; those report the value as applied
	 * without a readable display value.
	 */
	static FMVVMBindingPreviewResult EvaluateDestinationValue(
		const UWidgetBlueprint* WidgetBlueprint,
		const FMVVMBlueprintViewBinding& Binding,
		UUserWidget* DesignTimeWidget)
	{
		FMVVMBindingPreviewResult Result;

		UObject* Container = DesignTimeWidget;
		const FName WidgetName = Binding.DestinationPath.GetWidgetName();
		if (!WidgetName.IsNone())
		{
			Container = DesignTimeWidget->GetWidgetFromName(WidgetName);
			if (!Container)
			{
				Result.Error = EMVVMBindingPreviewError::UnknownDestination;
				return Result;
			}
		}

		const UClass* SelfContext = WidgetBlueprint ? Cast<UClass>(WidgetBlueprint->GeneratedClass) : nullptr;
		TArray<FMVVMConstFieldVariant> Fields = Binding.DestinationPath.GetFields(SelfContext);
		if (Fields.Num() == 0)
		{
			Result.Error = EMVVMBindingPreviewError::UnknownDestination;
			return Result;
		}

		for (int32 Index = 0; Index < Fields.Num() - 1; ++Index)
		{
			if (Fields[Index].IsFunction())
			{
				// A function hop can't be read without invoking it from the per-frame path.
				Result.Error = EMVVMBindingPreviewError::UnsupportedDestinationType;
				return Result;
			}
			if (IsStructHop(Container, Fields[Index]))
			{
				return MakeAppliedToCanvasResult();
			}
			Container = EvaluateObjectHop(Container, Fields[Index]);
			if (!Container)
			{
				Result.Error = EMVVMBindingPreviewError::UnknownDestination;
				return Result;
			}
		}

		const FMVVMConstFieldVariant& LeafVariant = Fields.Last();
		if (LeafVariant.IsProperty())
		{
			// By-name lookup on the instance's actual class, matching the source read path.
			const FProperty* LeafProperty = Container->GetClass()->FindPropertyByName(LeafVariant.GetName());
			if (!LeafProperty)
			{
				Result.Error = EMVVMBindingPreviewError::UnknownDestination;
				return Result;
			}
			Result.bResolved = true;
			Result.bHasValue = true;
			Result.DisplayText = StringifyPropertyValue(LeafProperty, Container);
			Result.ResolvedColor = ExtractColor(LeafProperty, Container);
		}
		else if (LeafVariant.IsFunction())
		{
			return MakeAppliedToCanvasResult();
		}
		else
		{
			Result.Error = EMVVMBindingPreviewError::UnsupportedDestinationType;
		}
		return Result;
	}

	/**
	 * Drive one design-time widget's compiled view: inject the transient preview view-models by
	 * context name, then initialize sources and bindings so the compiled runtime pipeline writes
	 * the canvas. Returns false when the widget carries no view (its WBP was never compiled with
	 * bindings) or the blueprint has no authored view.
	 */
	static bool DriveCompiledView(const UWidgetBlueprint* WidgetBlueprint, UUserWidget* DesignTimeWidget)
	{
		UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(DesignTimeWidget);
		if (!View)
		{
			// The WBP was never compiled with a view - the preview shows "compile to preview".
			return false;
		}

		UMVVMBlueprintView* BlueprintView = GetBlueprintView(WidgetBlueprint);
		if (!BlueprintView)
		{
			return false;
		}

		// The toggle can flip off->on against the same preview widget; re-drive from a clean slate.
		View->UninitializeBindings();
		View->UninitializeSources();

		// Inject before InitializeSources so bSetManually protects the transient instances from
		// design-time-skipped auto-creation. Inherited contexts are included: the compiled child class
		// flattens parent-declared sources, so a WBP whose view-models live on a base class (e.g. a
		// themed template) previews correctly. Own contexts are injected first and win name collisions.
		TArray<FMVVMBlueprintViewModelContext> ViewModelContexts(BlueprintView->GetViewModels().GetData(), BlueprintView->GetViewModels().Num());
		ViewModelContexts.Append(BlueprintView->GetInheritedViewModels());
		TSet<FName> InjectedNames;
		for (const FMVVMBlueprintViewModelContext& Context : ViewModelContexts)
		{
			UClass* ViewModelClass = Context.GetViewModelClass();
			if (!ViewModelClass)
			{
				continue;
			}
			bool bAlreadyInjected = false;
			InjectedNames.Add(Context.GetViewModelName(), &bAlreadyInjected);
			if (bAlreadyInjected)
			{
				continue;
			}
			UObject* TransientViewModel = GetOrCreatePreviewVMInstance(WidgetBlueprint, Context.GetViewModelId(), ViewModelClass, DesignTimeWidget);
			if (TransientViewModel && TransientViewModel->Implements<UNotifyFieldValueChanged>())
			{
				View->SetViewModel(Context.GetViewModelName(), TScriptInterface<INotifyFieldValueChanged>(TransientViewModel));
			}
		}

		// Initialization executes the bindings - this is what writes the canvas. Later view-model
		// field changes propagate through the view's registered field-notify listeners.
		View->InitializeSources();
		View->InitializeBindings();
		return true;
	}

	/** Uninitialize one design-time widget's compiled view, if any. */
	static void ReleaseCompiledView(UUserWidget* DesignTimeWidget)
	{
		if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(DesignTimeWidget))
		{
			View->UninitializeBindings();
			View->UninitializeSources();
		}
	}

	/**
	 * Visit every child UUserWidget under a design-time widget, descendants before their
	 * enclosing widget (post-order). The recursion crosses WBP boundaries: a child instance's
	 * own WidgetTree is walked for grandchildren. UMG forbids circular WBP nesting, so the
	 * recursion terminates.
	 */
	static void VisitChildUserWidgetsDepthFirst(UUserWidget* UserWidget, TFunctionRef<void(UUserWidget*)> Visitor)
	{
		if (!UserWidget->WidgetTree)
		{
			return;
		}
		TArray<UUserWidget*> ChildUserWidgets;
		UserWidget->WidgetTree->ForEachWidget([&ChildUserWidgets](UWidget* Widget)
		{
			if (UUserWidget* ChildUserWidget = Cast<UUserWidget>(Widget))
			{
				ChildUserWidgets.Add(ChildUserWidget);
			}
		});
		for (UUserWidget* ChildUserWidget : ChildUserWidgets)
		{
			VisitChildUserWidgetsDepthFirst(ChildUserWidget, Visitor);
			Visitor(ChildUserWidget);
		}
	}
} // namespace Private

FMVVMBindingPreviewResult FMVVMDesignerPreview::Evaluate(
	const UWidgetBlueprint* WidgetBlueprint,
	const FMVVMBlueprintViewBinding& Binding,
	UUserWidget* DesignTimeWidget)
{
	FMVVMBindingPreviewResult Result;

	UMVVMBlueprintView* BlueprintView = Private::GetBlueprintView(WidgetBlueprint);
	if (!BlueprintView || !DesignTimeWidget)
	{
		Result.Error = EMVVMBindingPreviewError::UnknownBinding;
		return Result;
	}

	// Conversion-function bindings carry their sources in the conversion's pins, not in SourcePath;
	// their resolved value is whatever the compiled view wrote to the destination.
	if (Binding.Conversion.GetConversionFunction(/*bSourceToDestination*/ true))
	{
		return Private::EvaluateDestinationValue(WidgetBlueprint, Binding, DesignTimeWidget);
	}

	const FGuid SourceViewModelGuid = Binding.SourcePath.GetViewModelId();
	if (!SourceViewModelGuid.IsValid())
	{
		Result.Error = EMVVMBindingPreviewError::UnknownSourceClass;
		return Result;
	}

	// Hierarchy-aware lookup so inherited view-models resolve correctly.
	const FMVVMBlueprintViewModelContext* ViewModelContext = BlueprintView->FindViewModelInHierarchy(SourceViewModelGuid);
	if (!ViewModelContext)
	{
		Result.Error = EMVVMBindingPreviewError::UnknownSourceClass;
		return Result;
	}

	UClass* ViewModelClass = ViewModelContext->GetViewModelClass();
	if (!ViewModelClass)
	{
		Result.Error = EMVVMBindingPreviewError::UnknownSourceClass;
		return Result;
	}

	UObject* ResolvedSource = Private::GetOrCreatePreviewVMInstance(WidgetBlueprint, SourceViewModelGuid, ViewModelClass, DesignTimeWidget);
	if (!ResolvedSource)
	{
		Result.Error = EMVVMBindingPreviewError::SourceCreationFailed;
		return Result;
	}

	Result.bResolved = true;

	// Resolve against the generated class: the transient view-models and the preview widget are
	// generated-class instances, so authored fields land on correctly-offset properties directly.
	const UClass* SelfContext = WidgetBlueprint ? Cast<UClass>(WidgetBlueprint->GeneratedClass) : nullptr;
	TArray<FMVVMConstFieldVariant> Fields = Binding.SourcePath.GetFields(SelfContext);
	if (Fields.Num() == 0)
	{
		return Result;
	}

	UObject* Container = ResolvedSource;
	for (int32 Index = 0; Index < Fields.Num() - 1; ++Index)
	{
		if (Fields[Index].IsFunction())
		{
			// Function getters are never invoked from the per-frame display path, leaf or not;
			// the compiled view already wrote the resolved value, so read the destination back.
			return Private::EvaluateDestinationValue(WidgetBlueprint, Binding, DesignTimeWidget);
		}
		if (Private::IsStructHop(Container, Fields[Index]))
		{
			return Private::MakeAppliedToCanvasResult();
		}
		Container = Private::EvaluateObjectHop(Container, Fields[Index]);
		if (!Container)
		{
			Result.Error = EMVVMBindingPreviewError::SourcePathEvaluationFailed;
			return Result;
		}
	}

	const FMVVMConstFieldVariant& LeafVariant = Fields.Last();
	if (LeafVariant.IsProperty())
	{
		// Look the leaf up by name on the instance's actual class: authored references can carry
		// a stale owner (e.g. a pre-reinstancing class) whose property offsets don't match this
		// instance, and a display read must never trip the container-offset assert.
		const FProperty* LeafProperty = Container->GetClass()->FindPropertyByName(LeafVariant.GetName());
		if (LeafProperty)
		{
			Result.DisplayText = Private::StringifyPropertyValue(LeafProperty, Container);
			Result.bHasValue = true;

			// Typed color extraction so the per-row indicator can draw a swatch instead of the
			// "(R=...,G=...,B=...)" text. DisplayText is preserved for the hover tooltip.
			Result.ResolvedColor = Private::ExtractColor(LeafProperty, Container);
		}
		else
		{
			Result.Error = EMVVMBindingPreviewError::SourcePathEvaluationFailed;
		}
	}
	else if (LeafVariant.IsFunction())
	{
		// Function-getter source: the compiled view already invoked it and wrote the result to the
		// canvas; read the destination back rather than re-invoking the getter per frame.
		return Private::EvaluateDestinationValue(WidgetBlueprint, Binding, DesignTimeWidget);
	}

	return Result;
}

bool FMVVMDesignerPreview::EditorDriveCompiledView(
	const UWidgetBlueprint* WidgetBlueprint,
	UUserWidget* DesignTimeWidget)
{
	if (!WidgetBlueprint || !DesignTimeWidget)
	{
		return false;
	}

	// Child WBP instances in the hierarchy carry their own dormant design-time views
	// (UUserWidget::Initialize runs InitializeInEditor on sub-widgets too); drive each against
	// its own blueprint's contexts. Children are driven before their parent so a parent binding
	// that writes into a child widget's properties applies last and wins.
	Private::VisitChildUserWidgetsDepthFirst(DesignTimeWidget, [](UUserWidget* ChildUserWidget)
	{
		if (const UWidgetBlueprint* ChildWidgetBlueprint = Cast<UWidgetBlueprint>(ChildUserWidget->GetClass()->ClassGeneratedBy))
		{
			Private::DriveCompiledView(ChildWidgetBlueprint, ChildUserWidget);
		}
	});

	// The root drives last; its result is the panel's "compile to preview" signal and must not
	// reflect whether some nested child happened to have a compiled view.
	return Private::DriveCompiledView(WidgetBlueprint, DesignTimeWidget);
}

void FMVVMDesignerPreview::EditorReleaseCompiledView(UUserWidget* DesignTimeWidget)
{
	if (!DesignTimeWidget)
	{
		return;
	}
	Private::VisitChildUserWidgetsDepthFirst(DesignTimeWidget, [](UUserWidget* ChildUserWidget)
	{
		Private::ReleaseCompiledView(ChildUserWidget);
	});
	Private::ReleaseCompiledView(DesignTimeWidget);
}

bool FMVVMDesignerPreview::HasCompiledView(UUserWidget* DesignTimeWidget)
{
	return DesignTimeWidget && UMVVMSubsystem::GetViewFromUserWidget(DesignTimeWidget) != nullptr;
}

} // namespace UE::MVVM
