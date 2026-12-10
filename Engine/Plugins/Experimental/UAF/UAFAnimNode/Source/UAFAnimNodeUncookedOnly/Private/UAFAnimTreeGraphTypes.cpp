// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeGraphTypes.h"

#include "Containers/Array.h"
#include "Modules/ModuleManager.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/UAFModifierInputNode.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

namespace UE::UAF::UncookedOnly::AnimTreeGraph
{
	namespace Private
	{
		// Meta data that keeps a desc out of the desc pickers, for example a base desc that cannot be created directly.
		static const FName NAME_Hidden("Hidden");

		// Hidden descs that only this graph may place.
		// A Modifier Input node reads the input pose of the Modifier Tree node that plays its tree.
		// So it is Hidden, which keeps it out of every other desc picker.
		static bool IsPlaceableInGraphOnly(const UScriptStruct* Struct)
		{
			return Struct == FUAFModifierInputNodeDesc::StaticStruct();
		}

		/**
		 * Memoises the placeable descriptor list, since building it walks every UScriptStruct in memory. Dropped when
		 * any module loads or unloads - a plugin can bring descriptor types with it - and on a reload, which
		 * reinstances the structs themselves.
		 */
		class FInstantiableDescStructCache
		{
		public:
			FInstantiableDescStructCache()
			{
				FCoreUObjectDelegates::ReloadCompleteDelegate.AddRaw(this, &FInstantiableDescStructCache::HandleReloadComplete);
				FModuleManager::Get().OnModulesChanged().AddRaw(this, &FInstantiableDescStructCache::HandleModulesChanged);
			}

			const TArray<const UScriptStruct*>& Get()
			{
				if (!bCached)
				{
					for (TObjectIterator<UScriptStruct> StructIt; StructIt; ++StructIt)
					{
						const UScriptStruct* Struct = *StructIt;
						if (Struct->IsChildOf(FUAFAnimNodeDesc::StaticStruct()) && (!Struct->HasMetaData(NAME_Hidden) || IsPlaceableInGraphOnly(Struct)))
						{
							Structs.Add(Struct);
						}
					}

					bCached = true;
				}

				return Structs;
			}

		private:
			void HandleReloadComplete(EReloadCompleteReason Reason)
			{
				Invalidate();
			}

			void HandleModulesChanged(FName ModuleName, EModuleChangeReason Reason)
			{
				Invalidate();
			}

			void Invalidate()
			{
				Structs.Reset();
				bCached = false;
			}

			TArray<const UScriptStruct*> Structs;
			bool bCached = false;
		};
	}

	TArray<const UScriptStruct*> GetInstantiableDescStructs()
	{
		static Private::FInstantiableDescStructCache Cache;

		// Returned by value: a module load can drop the cache at any time, so no caller gets to hold a view into it.
		return Cache.Get();
	}

	FText GetDescStructCategory(const UScriptStruct* DescStruct)
	{
		// Keyed under the schema, which listed these before the controller needed them too
		return DescStruct != nullptr && DescStruct->IsChildOf(FUAFModifierAnimNodeDesc::StaticStruct())
			? NSLOCTEXT("UAFAnimTreeEdGraphSchema", "ModifierCategory", "Modifiers")
			: NSLOCTEXT("UAFAnimTreeEdGraphSchema", "AnimNodeCategory", "Anim Nodes");
	}
}
