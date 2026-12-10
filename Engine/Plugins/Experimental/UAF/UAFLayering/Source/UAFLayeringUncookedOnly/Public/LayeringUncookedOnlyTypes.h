// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "RigVMCompiler/RigVMCompiler.h"
#include "Styling/SlateColor.h"
#include "LayeringUncookedOnlyTypes.generated.h"

class UAnimNextController;
class UUAFLayer;
class UUAFLayerStack;

#define LOCTEXT_NAMESPACE "FUAFLayerTypes"

UENUM(BlueprintType)
enum class EUAFLayerState : uint8
{
	Enabled			UMETA(DisplayName="Enabled", ToolTip = "This layer is enabled during preview and runtime."),
	PreviewDisabled	UMETA(DisplayName="Preview Disabled", ToolTip = "This layer is disabled during preview but will execute during runtime."),
	Disabled		UMETA(DisplayName="Disabled", ToolTip = "This layer is disabled during preview and runtime.")
};

// Where the input anim node comes from for layer content nodes that contain their own input within
UENUM(BlueprintType)
enum class EUAFLayerContentInputSource : uint8
{
	NestedInput			UMETA(DisplayName = "Nested Input", ToolTip = "The pose this layer is nested on, cached before this layer's content evaluates: the pose handed to the layer stack on the base layer, the previous layer output on any other layer."),
	CachedPose			UMETA(DisplayName = "Cached Pose", ToolTip = "A pose cached earlier in the same evaluation pass."),
	Custom				UMETA(DisplayName = "Custom", ToolTip = "A subtree authored on this provider, for example an asset player or a nested layer stack."),
	None				UMETA(DisplayName = "None", ToolTip = "Provide no input pose and let the content node fall back to whatever it does without one.")
};

namespace UE::UAF::Layering
{
	// The color indicator shown on a layer along with the tooltip explaining it.
	struct FLayerIndicatorConfig
	{
		FSlateColor Color = FSlateColor(FLinearColor::White);
		FText ToolTip = LOCTEXT("ColorIndicatorTooltip", "The color indicator for this layer, signifying what operations this layer performs");
	};

	// Which layers of a stack a provider may be placed on.
	enum class ESupportedLayers : uint8
	{
		// The provider is allowed on any layer.
		AllLayers,
		// The provider is only allowed on the base layer.
		BaseLayerOnly,
		// The provider is allowed on any layer but the base layer.
		AllLayersExceptBase
	};
	
	struct FLayerTraitCreationContext
	{
		FLayerTraitCreationContext(const FRigVMCompileSettings& InCompileSettings)
			: CompileSettings(InCompileSettings)
		{
			LayerInputs.SetNum(2);
		}
	
		// The compile setting, can be used to report errors 
		const FRigVMCompileSettings& CompileSettings;
	
		// The stack this layer creation takes place in 
		TObjectPtr<UUAFLayerStack> LayerStack = nullptr;
	
		// The layer currently being generated 
		TObjectPtr<UUAFLayer> Layer = nullptr;
	
		// The UAF Controller controlling the underlying graph of this layer stack
		TObjectPtr<UAnimNextController> GraphController = nullptr;
	
		// Input Pins 
		// 0 == Last layers output 
		// 1 == This layers content output 
		TArray<URigVMPin*> LayerInputs;

		// The location of the last created node
		// Used to build a readable graph under the hood with correct node placement 
		FVector2D LastNodeLocation = FVector2D::ZeroVector;
	};
	
	struct FLayerAnimNodeCreationContext
	{
		FLayerAnimNodeCreationContext(const FRigVMCompileSettings& InCompileSettings)
			: CompileSettings(InCompileSettings)
		{
		}
		// The compile setting, can be used to report errors 
		const FRigVMCompileSettings& CompileSettings;
	
		// The stack this layer creation takes place in 
		TObjectPtr<UUAFLayerStack> LayerStack = nullptr;
	
		// The layer currently being generated
		TObjectPtr<UUAFLayer> Layer = nullptr;

		// Index of the layer in the layer stack at runtime: 0 for the base layer, N + 1 for FUAFLayerConfig::LayerNodeDescs[N].
		// Not the index in the editor's layer list, disabled layers are not generated and take no index.
		int32 LayerIndex = INDEX_NONE;
	};
}

#undef LOCTEXT_NAMESPACE

