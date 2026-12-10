// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "MVVMBlueprintPin.h"
#include "MVVMBlueprintViewModelContext.h"
#include "Types/MVVMConversionFunctionValue.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "MVVMEditorSubsystem.generated.h"

#define UE_API MODELVIEWVIEWMODELEDITOR_API

class UEdGraphPin;
class UMVVMBlueprintView;
enum class EMVVMBindingMode : uint8;
enum class EMVVMExecutionMode : uint8;
enum class EMVVMConditionOperation : uint8;
namespace UE::MVVM { struct FBindingSource; }
namespace UE::MVVM::ConversionFunctionLibrary { class FCollection; }
struct FMVVMAvailableBinding;
struct FMVVMBlueprintFunctionReference;
struct FMVVMBlueprintPropertyPath;
struct FMVVMBlueprintViewBinding;
template <typename T> class TSubclassOf;

class FWidgetBlueprintEditor;
class UBlueprint;
class UEdGraph;
class UK2Node_CallFunction;
class UMVVMBlueprintViewEvent;
class UMVVMBlueprintViewCondition;
class UUserWidget;
class UWidgetBlueprint;

/** */
UCLASS(MinimalAPI, DisplayName="Viewmodel Editor Subsystem")
class UMVVMEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API UMVVMBlueprintView* RequestView(UWidgetBlueprint* WidgetBlueprint) const;

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API UMVVMBlueprintView* GetView(const UWidgetBlueprint* WidgetBlueprint) const;

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API FGuid AddViewModel(UWidgetBlueprint* WidgetBlueprint, const UClass* ViewModel);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API FGuid AddInstancedViewModel(UWidgetBlueprint* WidgetBlueprint);
	
	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API void RemoveViewModel(UWidgetBlueprint* WidgetBlueprint, FName ViewModel);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API bool VerifyViewModelRename(UWidgetBlueprint* WidgetBlueprint, FName ViewModel, FName NewViewModel, FText& OutError);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API bool RenameViewModel(UWidgetBlueprint* WidgetBlueprint, FName ViewModel, FName NewViewModel, FText& OutError);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API bool ReparentViewModel(UWidgetBlueprint* WidgetBlueprint, FName ViewModel, const UClass* NewViewModel, FText& OutError);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API FMVVMBlueprintViewBinding& AddBinding(UWidgetBlueprint* WidgetBlueprint);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API void RemoveBinding(UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API UMVVMBlueprintViewEvent* AddEvent(UWidgetBlueprint* WidgetBlueprint);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API void RemoveEvent(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API UMVVMBlueprintViewCondition* AddCondition(UWidgetBlueprint* WidgetBlueprint);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API void RemoveCondition(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewCondition* Condition);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API TArray<FMVVMAvailableBinding> GetChildViewModels(TSubclassOf<UObject> Class, TSubclassOf<UObject> Accessor);

	UE_DEPRECATED(5.4, "SetSourceToDestinationConversionFunction with a UFunction is deprecated.")
	UE_API void SetSourceToDestinationConversionFunction(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const UFunction* ConversionFunction);
	UE_API void SetSourceToDestinationConversionFunction(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FMVVMBlueprintFunctionReference ConversionFunction);
	UE_DEPRECATED(5.4, "SetDestinationToSourceConversionFunction  with a UFunction is deprecated.")
	UE_API void SetDestinationToSourceConversionFunction(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const UFunction* ConversionFunction);
	UE_API void SetDestinationToSourceConversionFunction(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FMVVMBlueprintFunctionReference ConversionFunction);
	/**
	 * Resolves a dot-separated property path against a binding context into a FMVVMBlueprintPropertyPath.
	 * Context can be a UWidget (resolves against the widget's class), a UClass matching a ViewModel already
	 * registered on WidgetBlueprint (resolves against that ViewModel), or null (resolves against
	 * WidgetBlueprint itself, i.e. SelfContext).
	 * @return a valid path, or an invalid one with OutError set on failure.
	 */
	UE_API FMVVMBlueprintPropertyPath ResolvePropertyPath(UWidgetBlueprint* WidgetBlueprint, UObject* Context, const FString& PropertyPath, FString& OutError) const;

	/**
	 * Assigns a source-to-destination conversion function to Binding.
	 * If ConversionName is given, that conversion function is used if it is valid for the binding's types, even if
	 * the source and destination types are already compatible (e.g. a FText -> FText formatting function).
	 * Otherwise, if the types are incompatible, a conversion function whose one input without a default takes the
	 * source (an enum input counts as defaulted), or a node with one input that takes it, is picked, preferring a
	 * function to a node, then Conv_ functions, then an input of the source's own type, then a result of the
	 * destination's own type, then the lowest name.
	 * No-op if the types are compatible and no ConversionName is given, or if no matching conversion function exists.
	 * @return true if a conversion function was assigned.
	 */
	UE_API bool TryAutoConvertBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FName ConversionName);

	UE_API void SetDestinationPathForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FMVVMBlueprintPropertyPath Field, bool bAllowEventConversion);
	UE_API void SetSourcePathForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, FMVVMBlueprintPropertyPath Field);
	UE_API void OverrideExecutionModeForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, EMVVMExecutionMode Mode);
	UE_API void ResetExecutionModeForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding);
	UE_API void SetBindingTypeForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, EMVVMBindingMode Type);
	UE_API void SetEnabledForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, bool bEnabled);
	UE_API void SetCompileForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, bool bCompile);
	UE_API void GenerateBindToDestinationPathsForBinding(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding);

	UE_API void SetEventPath(UMVVMBlueprintViewEvent* Event, FMVVMBlueprintPropertyPath PropertyPath, bool bRequestBindingConversion);
	UE_API void SetEventDestinationPath(UMVVMBlueprintViewEvent* Event, FMVVMBlueprintPropertyPath PropertyPath);
	UE_API void SetEventArgumentPath(UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& PinId, const FMVVMBlueprintPropertyPath& PropertyPath) const;

	/**
	 * Sets the literal value of a bool, int, int64, float, name or string input pin of an event, as one undoable edit.
	 * The value is validated by the K2 schema; an empty value resets the pin to its default. Does not recompile the blueprint.
	 * @return true if the pin has the value, false with OutError set otherwise.
	 */
	UE_API bool SetEventArgumentLiteral(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FString& PinName, const FString& Value, FText& OutError) const;

	UE_API void SetEnabledForEvent(UMVVMBlueprintViewEvent* Event, bool bEnabled);
	UE_API void SetCompileForEvent(UMVVMBlueprintViewEvent* Event, bool bCompile);

	UE_API void SetConditionPath(UMVVMBlueprintViewCondition* Condition, FMVVMBlueprintPropertyPath PropertyPath, bool bRequestBindingConversion);
	UE_API void SetConditionDestinationPath(UMVVMBlueprintViewCondition* Condition, FMVVMBlueprintPropertyPath PropertyPath);
	UE_API void SetConditionArgumentPath(UMVVMBlueprintViewCondition* Condition, const FMVVMBlueprintPinId& PinId, const FMVVMBlueprintPropertyPath& PropertyPath) const;
	UE_API void SetEnabledForCondition(UMVVMBlueprintViewCondition* Condition, bool bEnabled);
	UE_API void SetCompileForCondition(UMVVMBlueprintViewCondition* Condition, bool bCompile);
	UE_API void SetConditionOperation(UMVVMBlueprintViewCondition* Condition, EMVVMConditionOperation Operation);
	UE_API void SetConditionOperationValue(UMVVMBlueprintViewCondition* Condition, float Value);
	UE_API void SetConditionOperationMaxValue(UMVVMBlueprintViewCondition* Condition, float MaxValue);

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API bool IsValidConversionFunction(const UWidgetBlueprint* WidgetBlueprint, const UFunction* Function, const FMVVMBlueprintPropertyPath& Source, const FMVVMBlueprintPropertyPath& Destination) const;
	UE_API bool IsValidConversionFunction(const UWidgetBlueprint* WidgetBlueprint, const UFunction* Function, const FProperty* ExpectedArgumentType, const FProperty* ExptectedReturnType) const;
	UE_API bool IsValidConversionFunction(const UWidgetBlueprint* WidgetBlueprint, UE::MVVM::FConversionFunctionValue Function, const FProperty* ExpectedArgumentType, const FProperty* ExptectedReturnType) const;

	UE_API bool IsValidConversionNode(const UWidgetBlueprint* WidgetBlueprint, const TSubclassOf<UK2Node> Function, const FMVVMBlueprintPropertyPath& Source, const FMVVMBlueprintPropertyPath& Destination) const;
	UE_API bool IsValidConversionNode(const UWidgetBlueprint* WidgetBlueprint, const TSubclassOf<UK2Node> Function, const FProperty* ExpectedArgumentType, const FProperty* ExptectedReturnType) const;

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API bool IsSimpleConversionFunction(const UFunction* Function) const;

	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API UEdGraph* GetConversionFunctionGraph(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, bool bSourceToDestination) const;

	UE_DEPRECATED(5.4, "GetConversionFunction was moved to MVVMBlueprintViewConversionFunction.")
	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API UFunction* GetConversionFunction(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, bool bSourceToDestination) const;

	UE_DEPRECATED(5.3, "GetConversionFunctionNode was moved to MVVMBlueprintViewConversionFunction.")
	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API UK2Node_CallFunction* GetConversionFunctionNode(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, bool bSourceToDestination) const;

	UE_DEPRECATED(5.5, "GetAvailableConversionFunctions return value changes.")
	UFUNCTION(BlueprintCallable, Category = "Viewmodel")
	UE_API TArray<UFunction*> GetAvailableConversionFunctions(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintPropertyPath& Source, const FMVVMBlueprintPropertyPath& Destination) const;

	UE_API TArray<UE::MVVM::FConversionFunctionValue> GetConversionFunctions(const UWidgetBlueprint* WidgetBlueprint, const FProperty* ExpectedArgumentType, const FProperty* ExptectedReturnType) const;
	UE_API TArray<FMVVMBlueprintPinId> GetConversionFunctionPins(const UWidgetBlueprint* WidgetBlueprint, const UE::MVVM::FConversionFunctionValue& Function, const FProperty* ExpectedArgumentType) const;

	UE_API FMVVMBlueprintPropertyPath GetPathForConversionFunctionArgument(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API void SetPathForConversionFunctionArgument(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, const FMVVMBlueprintPropertyPath& Path, bool bSourceToDestination) const;
	/**
	 * Sets an input pin of a binding's conversion function to a nested conversion function, as one undoable edit.
	 * ArgumentPath names the pin from the root conversion function, e.g. ["Value"] or ["Value", "A"] for an argument of a nested function.
	 * Raises if the binding, its conversion or the pin can't be found, or if the function can't be a conversion or connect to the pin.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Viewmodel")
	UE_API void SetConversionFunctionForConversionFunctionArgument(UWidgetBlueprint* WidgetBlueprint, FGuid BindingId, const TArray<FName>& ArgumentPath, const UFunction* Function, bool bSourceToDestination) const;
	UE_API UEdGraphPin* GetConversionFunctionArgumentPin(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;

	/**
	 * Sets the literal value of a bool, int, int64, float, name or string input pin of a binding's conversion function, as one
	 * undoable edit. The value is validated by the K2 schema; an empty value resets the pin to its default. Does not recompile the blueprint.
	 * @return true if the pin has the value, false with OutError set otherwise.
	 */
	UE_API bool SetConversionFunctionArgumentLiteral(UWidgetBlueprint* WidgetBlueprint, FGuid BindingId, const FString& PinName, const FString& Value, bool bSourceToDestination, FText& OutError) const;

	UE_API void SplitPin(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API bool CanSplitPin(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API void SplitPin(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& PinId) const;
	UE_API bool CanSplitPin(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& PinId) const;
	UE_API void RecombinePin(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API bool CanRecombinePin(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API void RecombinePin(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& PinId) const;
	UE_API bool CanRecombinePin(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& PinId) const;
	UE_API void ResetPinToDefaultValue(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding,const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API bool CanResetPinToDefaultValue(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API void ResetPinToDefaultValue(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& PinId) const;
	UE_API bool CanResetPinToDefaultValue(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& PinId) const;
	UE_API void ResetOrphanedPin(UWidgetBlueprint* WidgetBlueprint, FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API bool CanResetOrphanedPin(const UWidgetBlueprint* WidgetBlueprint, const FMVVMBlueprintViewBinding& Binding, const FMVVMBlueprintPinId& PinId, bool bSourceToDestination) const;
	UE_API void ResetOrphanedPin(UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event,const FMVVMBlueprintPinId& PinId) const;
	UE_API bool CanResetOrphanedPin(const UWidgetBlueprint* WidgetBlueprint, UMVVMBlueprintViewEvent* Event, const FMVVMBlueprintPinId& PinId) const;

	UE_API TArray<UE::MVVM::FBindingSource> GetBindableWidgets(const UWidgetBlueprint* WidgetBlueprint) const;
	UE_API TArray<UE::MVVM::FBindingSource> GetAllViewModels(const UWidgetBlueprint* WidgetBlueprint) const;

	UE_API UMVVMBlueprintView* GetViewInHierarchy(const UWidgetBlueprint* WidgetBlueprint, FGuid ViewModelId) const;
	UE_API TArray<FMVVMBlueprintViewModelContext> GetInheritedViewModels(const UWidgetBlueprint* WidgetBlueprint) const;

	UE_API FGuid GetFirstBindingThatUsesViewModel(const UWidgetBlueprint* WidgetBlueprint, FGuid ViewModelId) const;
	static UE_API FString GetDefaultViewModelName(const UClass* ViewModelClass);

	// ----- Designer-time binding preview (panel-level eye toggle in View Bindings) -----

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnBlueprintPreviewActiveChanged, const UWidgetBlueprint* /*WidgetBlueprint*/);

	/** Fires when SetBlueprintPreviewActive changes the active state for any WBP. */
	FOnBlueprintPreviewActiveChanged OnBlueprintPreviewActiveChanged;

	/**
	 * True when design-time preview is active for this WBP. Always false while the per-user
	 * Enable Design-Time View Model Preview setting is off; otherwise falls back to the project-setting
	 * default for WBPs the user hasn't toggled.
	 */
	UE_API bool IsBlueprintPreviewActive(const UWidgetBlueprint* WidgetBlueprint) const;

	/**
	 * Toggle design-time preview for this WBP. Drives the compiled design-time view (on) or
	 * uninitializes it and rebuilds the preview (off), and broadcasts OnBlueprintPreviewActiveChanged.
	 * No-ops while the per-user Enable Design-Time View Model Preview setting is off.
	 */
	UE_API void SetBlueprintPreviewActive(const UWidgetBlueprint* WidgetBlueprint, bool bActive);

	/**
	 * Re-sync open WBP editors after the per-user Enable Design-Time View Model Preview setting changes: applies
	 * or clears the preview for every WBP whose local toggle is on and broadcasts
	 * OnBlueprintPreviewActiveChanged for each.
	 */
	UE_API void NotifyDesignerPreviewUserSettingChanged();

	/** Get or allocate the transient design-time view-model instance for (WidgetBlueprint, ViewModelGuid). Cached for the editor session. */
	UE_API UObject* GetOrCreatePreviewViewModel(
		const UWidgetBlueprint* WidgetBlueprint,
		FGuid ViewModelGuid,
		UClass* ViewModelClass,
		UUserWidget* DesignTimeWidget);

	/** Drop the cached preview view-model instances for the given WBP (or all, when WidgetBlueprint is null). Used on Blueprint recompile and on WBP editor close. */
	UE_API void InvalidatePreviewViewModels(const UWidgetBlueprint* WidgetBlueprint);

	/** Set the design-time UUserWidget the canvas hooks supply us with. Cleared on tab close. */
	UE_API void SetDesignTimePreviewWidget(const UWidgetBlueprint* WidgetBlueprint, UUserWidget* DesignTimeWidget);

	/** Get the registered design-time UUserWidget (or nullptr if none is bound). */
	UE_API UUserWidget* GetDesignTimePreviewWidget(const UWidgetBlueprint* WidgetBlueprint) const;

	/** Register the FWidgetBlueprintEditor that owns this WBP so the preview can request preview rebuilds. */
	UE_API void SetWidgetBlueprintEditor(const UWidgetBlueprint* WidgetBlueprint, TSharedPtr<FWidgetBlueprintEditor> BlueprintEditor);

	/** Resolve the FWidgetBlueprintEditor previously registered for this WBP, or null if none. */
	UE_API TSharedPtr<FWidgetBlueprintEditor> GetWidgetBlueprintEditor(const UWidgetBlueprint* WidgetBlueprint) const;

	/**
	 * True when the authored view (bindings, viewmodels, events, conditions) changed since the
	 * WBP's last successful compile. The preview shows "compile to preview" instead of presenting
	 * last-compiled results as fresh. Value-only edits never trip this.
	 */
	UE_API bool IsPreviewStale(const UWidgetBlueprint* WidgetBlueprint) const;

	/**
	 * Re-drive the compiled-view preview of every WBP whose preview is active, on the next editor
	 * tick. Called after Blueprint reinstancing so live previews never keep executing against
	 * replaced classes (e.g. a viewmodel blueprint recompile while the designer is open).
	 */
	UE_API void RefreshActivePreviews();

	/** Drop cached preview view-models that reinstancing replaced, and re-drive previews only if it touched them. */
	UE_API void HandleObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementMap);

private:
	void HandleBlueprintViewAuthoringChanged(TWeakObjectPtr<const UWidgetBlueprint> WeakWidgetBlueprint);
	void HandleWidgetBlueprintCompiled(UBlueprint* Blueprint);
	void BindPreviewStaleTracking(const UWidgetBlueprint* WidgetBlueprint);
	void UnbindPreviewStaleTracking(const UWidgetBlueprint* WidgetBlueprint);

private:
	struct FPreviewViewModelKey
	{
		TWeakObjectPtr<const UWidgetBlueprint> WidgetBlueprint;
		FGuid ViewModelGuid;

		bool operator==(const FPreviewViewModelKey& Other) const
		{
			return WidgetBlueprint == Other.WidgetBlueprint && ViewModelGuid == Other.ViewModelGuid;
		}
		friend uint32 GetTypeHash(const FPreviewViewModelKey& Key)
		{
			return HashCombine(GetTypeHash(Key.WidgetBlueprint), GetTypeHash(Key.ViewModelGuid));
		}
	};

	TMap<TWeakObjectPtr<const UWidgetBlueprint>, bool> PreviewActiveByBlueprint;
	// Strong handles: the transient preview view-models are owned by this cache (outered to the
	// subsystem) so GC can never silently reset the preview; released by explicit invalidation.
	TMap<FPreviewViewModelKey, TStrongObjectPtr<UObject>> PreviewViewModelCache;
	TMap<TWeakObjectPtr<const UWidgetBlueprint>, TWeakObjectPtr<UUserWidget>> DesignTimePreviewWidgets;
	TMap<TWeakObjectPtr<const UWidgetBlueprint>, TWeakPtr<FWidgetBlueprintEditor>> RegisteredBlueprintEditors;
	TSet<TWeakObjectPtr<const UWidgetBlueprint>> StalePreviewBlueprints;
	bool bRefreshActivePreviewsPending = false;

private:
	mutable TUniquePtr<UE::MVVM::ConversionFunctionLibrary::FCollection> ConversionFunctionCollection;
};

#undef UE_API
