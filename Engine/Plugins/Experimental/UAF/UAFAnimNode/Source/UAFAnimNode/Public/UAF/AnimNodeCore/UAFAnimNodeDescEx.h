// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"

#include "UAFAnimNodeDescEx.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF::AnimNodeEditor
{
	class FUAFAnimNodeDescExDetails;
}

namespace UE::UAF
{
	/**
	 * FUAFAnimNodeDescEx
	 *
	 * Encapsulates a base anim node and a list of modifiers to apply to it.
	 * This struct has custom details panel tooling to generate an anim node from these.
	 */
	USTRUCT(BlueprintType)
	struct FUAFAnimNodeDescEx
	{
		GENERATED_BODY()

		// Creates an anim node from a base and a list of modifiers
		// The base node is wrapped by each modifier (index 0 is the first modifier to wrap the base, index 1 wraps the first modifier, etc)
		static FUAFAnimNodeDescEx Make(const TInstancedStruct<FUAFAnimNodeDesc>& Base, const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& Modifiers);

		// Builds an anim node from a base and a list of modifiers
		// The base node is wrapped by each modifier (index 0 is the first modifier to wrap the base, index 1 wraps the first modifier, etc)
		UE_API void Build(const TInstancedStruct<FUAFAnimNodeDesc>& Base, const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& Modifiers);

		// Returns whether or not this anim node is valid
		bool IsValid() const;

		// Returns the generated anim node
		const TInstancedStruct<FUAFAnimNodeDesc>& Get() const;

		// Returns a pointer to the specified interface from the generated anim node or from a descriptor it
		// wraps, or nullptr when none of them implements it
		template<typename InterfaceType> [[nodiscard]] InterfaceType* FindInterface();
		template<typename InterfaceType> [[nodiscard]] const InterfaceType* FindInterface() const;

		// Adds the generated anim node to VisitorStack. Adds nothing when there is no generated anim node.
		// A descriptor that holds one of these calls this from its own GetInterface, rather than answering
		// with the interface of the node it wraps
		void AddToVisitorStack(FUAFAnimNodeDescVisitorStack& VisitorStack);

#if WITH_EDITORONLY_DATA
		// Sets the base anim node
		// The base will be wrapped by the list of modifiers
		void SetBase(const TInstancedStruct<FUAFAnimNodeDesc>& Base);
		
		// Clears the base anim node
		void ResetBase();

		// Returns the base anim node
		TInstancedStruct<FUAFAnimNodeDesc>& GetBase();
		const TInstancedStruct<FUAFAnimNodeDesc>& GetBase() const;

		// Sets the list of modifiers
		// The base node is wrapped by each modifier (index 0 is the first modifier to wrap the base, index 1 wraps the first modifier, etc)
		void SetModifiers(const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& Modifiers);
		
		// Adds a new modifier to the end of the existing list of modifiers
		void AddModifier(const TInstancedStruct<FUAFModifierAnimNodeDesc>& Modifier);

		// Returns the list of modifiers
		TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& GetModifiers();
		const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& GetModifiers() const;
	
		// StructOps API
		UE_API void PostSerialize(const FArchive& Ar);
		UE_API bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);
#endif

	private:
		// Baked anim node generated from the base and modifiers
		UPROPERTY(VisibleAnywhere, Category = Properties, meta = (ExcludeBaseStruct, EditCondition = "bShowBakedNode", EditConditionHides, HideEditConditionToggle, SkipBindingTraversal))
		TInstancedStruct<FUAFAnimNodeDesc> BakedNode;

#if WITH_EDITORONLY_DATA
		// Rebuilds the anim node from the editor data
		UE_API void Refresh();

		// Base anim node that we'll wrap
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ExcludeBaseStruct))
		TInstancedStruct<FUAFAnimNodeDesc> BaseNode;

		// List of modifier anim nodes to apply
		// Modifiers are applied in the order they are added (first wraps the base)
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ExcludeBaseStruct))
		TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>> ModifierNodes;

		// This flag is used to hide the baked node, can be enabled with a cvar
		UPROPERTY()
		bool bShowBakedNode = false;

		friend AnimNodeEditor::FUAFAnimNodeDescExDetails;
#endif
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FUAFAnimNodeDescEx FUAFAnimNodeDescEx::Make(const TInstancedStruct<FUAFAnimNodeDesc>& Base, const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& Modifiers)
	{
		FUAFAnimNodeDescEx Result;
		Result.Build(Base, Modifiers);
		return Result;
	}

	inline bool FUAFAnimNodeDescEx::IsValid() const
	{
		return BakedNode.IsValid();
	}

	inline const TInstancedStruct<FUAFAnimNodeDesc>& FUAFAnimNodeDescEx::Get() const
	{
		return BakedNode;
	}

	template<typename InterfaceType>
	inline InterfaceType* FUAFAnimNodeDescEx::FindInterface()
	{
		return BakedNode.IsValid() ? BakedNode.GetMutable().FindInterface<InterfaceType>() : nullptr;
	}

	template<typename InterfaceType>
	inline const InterfaceType* FUAFAnimNodeDescEx::FindInterface() const
	{
		return const_cast<FUAFAnimNodeDescEx*>(this)->FindInterface<InterfaceType>();
	}

	inline void FUAFAnimNodeDescEx::AddToVisitorStack(FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		if (BakedNode.IsValid())
		{
			VisitorStack.Add(&BakedNode.GetMutable());
		}
	}

#if WITH_EDITORONLY_DATA
	inline void FUAFAnimNodeDescEx::ResetBase()
	{
		BaseNode.Reset();
		Refresh();
	}
	
	inline void FUAFAnimNodeDescEx::SetBase(const TInstancedStruct<FUAFAnimNodeDesc>& Base)
	{
		BaseNode = Base;
		Refresh();
	}

	inline TInstancedStruct<FUAFAnimNodeDesc>& FUAFAnimNodeDescEx::GetBase()
	{
		return BaseNode;
	}

	inline const TInstancedStruct<FUAFAnimNodeDesc>& FUAFAnimNodeDescEx::GetBase() const
	{
		return BaseNode;
	}

	inline void FUAFAnimNodeDescEx::SetModifiers(const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& Modifiers)
	{
		ModifierNodes = Modifiers;
		Refresh();
	}
	
	inline void FUAFAnimNodeDescEx::AddModifier(const TInstancedStruct<FUAFModifierAnimNodeDesc>& Modifier)
	{
		ModifierNodes.Add(Modifier);
		Refresh();
	}

	inline TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& FUAFAnimNodeDescEx::GetModifiers()
	{
		return ModifierNodes;
	}

	inline const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& FUAFAnimNodeDescEx::GetModifiers() const
	{
		return ModifierNodes;
	}
#endif
}

#if WITH_EDITORONLY_DATA
template<>
struct TStructOpsTypeTraits<UE::UAF::FUAFAnimNodeDescEx> : TStructOpsTypeTraitsBase2<UE::UAF::FUAFAnimNodeDescEx>
{
	enum
	{
		WithPostSerialize = true,
		WithImportTextItem = true,
	};
};
#endif

#undef UE_API
