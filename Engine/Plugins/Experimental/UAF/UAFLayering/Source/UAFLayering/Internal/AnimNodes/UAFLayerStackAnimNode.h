// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFAssetInstance.h"
#include "AnimNodes/UAFLayerStackScope.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasParameterBindings.h"

#include "UAFLayerStackAnimNode.generated.h"

class UUAFLayerStack;

#define UE_API UAFLAYERING_API

namespace UE::UAF::Layering
{
	struct FUAFDefaultLayerNodeDesc;
}

namespace UE::UAF::Layering
{
	USTRUCT(BlueprintType)
	struct FUAFLayerConfig
	{
		GENERATED_BODY()
	
		// Base layer
		UPROPERTY(EditAnywhere, Category = Layering)
		FUAFAnimNodeDescEx BaseNodeDesc;

		// The name of the base layer
		UPROPERTY(EditAnywhere, Category = Layering)
		FName BaseLayerName = NAME_None;

		// All additional layers and their content
		UPROPERTY(EditAnywhere, Category = Layering)
		TArray<TInstancedStruct<FUAFDefaultLayerNodeDesc>> LayerNodeDescs;
		
#if WITH_EDITORONLY_DATA
		void Reset()
		{
			BaseNodeDesc = FUAFAnimNodeDescEx();
			BaseLayerName = NAME_None;
			LayerNodeDescs.Reset();
		}
#endif
		
	};
	
	USTRUCT(DisplayName = "Layer Stack")
	struct FUAFLayerStackNodeDesc : public FUAFAnimNodeDesc
#if CPP
		, public IUAFAnimNodeDescHasAsset
		, public IAnimNodeDescHasParameterBindings
#endif
	{
		GENERATED_BODY()

		// The layer stack this node should run
		// Edited via the FUAFAnimNodeDescEx asset selector, which hides this property in-place (see GetAssetPropertyName).
		UPROPERTY(EditAnywhere, Category = Properties)
		TObjectPtr<UUAFLayerStack> LayerStack = nullptr;

		/** Values for the layer stack's Parameter-scope variables, applied to each instance of the layer stack. */
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FUAFAssetParameterBindings Parameters;

		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;

		// FUAFAnimNodeDesc impl
		UE_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

		// IUAFAnimNodeDescHasAsset impl
		UE_API virtual UObject* GetAsset() const override;
		UE_API virtual FName GetAssetPropertyName() const override;

		// IAnimNodeDescHasParameterBindings impl
		[[nodiscard]] virtual const FUAFAssetParameterBindings& GetParameterBindings() const override
		{
			return Parameters;
		}

#if WITH_EDITOR
		UE_API virtual bool RefreshParameterBindings(TArray<FName>* OutDroppedBindings = nullptr) override;
#endif
	};
	
	struct FUAFLayerSlot
	{
		bool bActive = false;
		bool bPendingPrune = false;
		int32 ChildIndex = INDEX_NONE;
	};
	
	
	// Layer Stack Anim Node Hierarchy
	// The layer stack builds a flat hierarchy of child nodes that allows to control the lifecycle of each layer branch more easily
	//
	// FUAFLayerStackNode
	// ├── [Child 0] Base
	// ├── [Child 1] Layer 1
	// │               └── Layer 1 Content Node
	// ├── [Child 2] Layer 2
	// │               └── Layer 2 Content Node
	// └── [Child 3] Layer 3
	//                 └── Layer 3 Content Node
	class FUAFLayerStackNode : public FUAFAnimNode
	{
	public:
		typedef FUAFLayerStackNodeDesc DescType;

		UE_API FUAFLayerStackNode(FUAFAnimGraphUpdateContext& Context, const FUAFLayerStackNodeDesc& InLayers);

		static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		
	protected:
		UE_API void Reinitialize(FUAFAnimGraphUpdateContext& Context);
		UE_API void Initialize(FUAFAnimGraphUpdateContext& Context);
		// Pushes AssetInstance as the variables owner for our subtree; PostUpdate pops it
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if DO_CHECK
		UE_API virtual uint32 ValidateAnimOps(uint32 NumAnimOpInputs) override;
#endif
	private:
		// Shared data for all layers
		const FUAFLayerStackNodeDesc& NodeDesc;
		
		// Keeps track of the state of layers so we can prune or re-add them when needed
		TArray<FUAFLayerSlot> LayerStateTracker;
		
		// Holds the layer stack asset's own variables, so its bindings resolve against it
		// rather than against the enclosing module or graph
		FUAFAssetInstance AssetInstance;

		// Applies the desc's parameter bindings to AssetInstance.
		FAssetParameterBindingsInstance ParameterBindingsInstance;

		// Pushed while our layers update, see FUAFLayerStackScope
		FUAFLayerStackScope LayerStackScope;

#if WITH_EDITOR
		int CompileCounter = 0;
#endif
	};
}

#undef UE_API
