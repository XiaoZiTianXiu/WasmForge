// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"

#include "UAF/AnimNodeCore/UAFAnimNodeDescUpgrade.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimNodeDescEx)

namespace UE::UAF
{
#if WITH_EDITORONLY_DATA
	namespace Private
	{
		static bool GShowBakedAnimNodeDesc = false;

		// Text import accepts any struct path in an instanced struct, whatever the slot's declared base
		template<typename SlotStructType>
		static bool IsSlotCompatible(const TInstancedStruct<SlotStructType>& InSlot)
		{
			return !InSlot.IsValid() || InSlot.GetScriptStruct()->IsChildOf(SlotStructType::StaticStruct());
		}
		FAutoConsoleVariableRef CVar_ShowBakedAnimNodeData(TEXT("UAF.ShowBakedAnimNodeDesc"), GShowBakedAnimNodeDesc, TEXT("Whether or not to show the baked anim node data within FUAFAnimNodeDescEx"));
	}
#endif

	void FUAFAnimNodeDescEx::Build(const TInstancedStruct<FUAFAnimNodeDesc>& Base, const TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& Modifiers)
	{
		BakedNode = Base;

		for (const TInstancedStruct<FUAFModifierAnimNodeDesc>& Modifier : Modifiers)
		{
			if (!Modifier.IsValid())
			{
				// Ignore empty modifiers
				continue;
			}

			// Copy our modifier, it will form our new base
			TInstancedStruct<FUAFModifierAnimNodeDesc> NewBase = Modifier;

#if WITH_EDITORONLY_DATA
			// Show modifier children in the 'BakedData' member for debugging purposes
			NewBase->bShowChildren = true;
#endif

			// Assign our current sub-tree to our new base
			const FProperty* ChildProperty = Modifier.GetScriptStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFModifierAnimNodeDesc, Input));
			check(ChildProperty != nullptr);

			FInstancedStruct* NestedStruct = ChildProperty->ContainerPtrToValuePtr<FInstancedStruct>(NewBase.GetMutableMemory(), 0);
			*NestedStruct = (const FInstancedStruct&)BakedNode;

			// Update our new base
			BakedNode = MoveTemp(NewBase);
		}

#if WITH_EDITORONLY_DATA
		BaseNode = Base;
		ModifierNodes = Modifiers;
		bShowBakedNode = Private::GShowBakedAnimNodeDesc;

		for (TInstancedStruct<FUAFModifierAnimNodeDesc>& Modifier : ModifierNodes)
		{
			if (!Modifier.IsValid())
			{
				// Ignore empty modifiers
				continue;
			}

			// Hide modifier children in the modifier list
			Modifier->bShowChildren = false;
		}
#endif
	}

#if WITH_EDITORONLY_DATA
	void FUAFAnimNodeDescEx::Refresh()
	{
		Build(BaseNode, ModifierNodes);
	}

	void FUAFAnimNodeDescEx::PostSerialize(const FArchive& Ar)
	{
		if (Ar.IsLoading())
		{
			// Convert old content before the baked node is regenerated from these halves. A conversion rebuilds it
			// already, so only rebuild here when nothing converted.
			// This is where every container that stores a FUAFAnimNodeDescEx gets covered: an anim tree, a chooser
			// result, a State Tree task, a layer, a system factory asset. A container that keeps a list of modifiers
			// outside one calls UpgradeModifierList from its own serialization. No loaded container keeps a bare
			// descriptor tree outside one, and none can convert it yet: UpgradeDescTree is for trees that did not
			// come through serialization. Nothing records that an asset has been converted, so the walk runs on
			// every load and is cheap when there is nothing to convert
			if (!UpgradeDescEx(*this))
			{
				Refresh();
			}
		}
	}

	bool FUAFAnimNodeDescEx::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
	{
		// We provide a custom import text in order to be able to refresh our cached data.
		// We disable custom native overrides and call into the default impl.
		const bool bAllowNativeOverride = false;
		const TCHAR* Result = StaticStruct()->ImportText(Buffer, this, Parent, PortFlags, ErrorText, StaticStruct()->GetName(), bAllowNativeOverride);
		bool bRebuilt = false;
		if (Result != nullptr)
		{
			// The caller continues to parse from Buffer, so it must point past the text that this struct used
			Buffer = Result;

			bool bSlotsCompatible = Private::IsSlotCompatible(BaseNode) && Private::IsSlotCompatible(BakedNode);
			for (const TInstancedStruct<FUAFModifierAnimNodeDesc>& Modifier : ModifierNodes)
			{
				bSlotsCompatible &= Private::IsSlotCompatible(Modifier);
			}

			if (!bSlotsCompatible)
			{
				if (ErrorText)
				{
					ErrorText->Logf(ELogVerbosity::Error, TEXT("FUAFAnimNodeDescEx: a node descriptor names a struct that does not derive from its slot's base type."));
				}

				// Wrongly typed memory must not reach the upgrade walk or a rebuild
				BaseNode.Reset();
				BakedNode.Reset();
				ModifierNodes.Reset();
				// A handled native import returns true; the null cursor reports failure without reflection fallback.
				Buffer = nullptr;
				return true;
			}

			// A RigVM graph keeps a pin default as text, so this is the load path for a Run Anim Node pin. Paste reaches
			// here too, which is what converts a node copied out of an asset nobody has resaved.
			// A conversion rebuilds the baked node itself
			bRebuilt = UpgradeDescEx(*this);
		}

		if (!bRebuilt)
		{
			Refresh();
		}

		return Result != nullptr;
	}
#endif
}
