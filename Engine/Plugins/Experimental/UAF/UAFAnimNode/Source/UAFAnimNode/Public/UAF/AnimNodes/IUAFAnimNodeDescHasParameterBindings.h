// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescInterfaceId.h"
#include "UObject/NameTypes.h"

class UObject;
struct FUAFAssetParameterBindings;

namespace UE::UAF
{
	/**
	 * Implemented by descs that expose bindings for the Parameter-scope variables of the asset they instance (see FUAFAssetParameterBindings).
	 * Editor code uses it to keep those bindings in sync without knowing the desc type.
	 */
	struct IAnimNodeDescHasParameterBindings
	{
		static constexpr FUAFAnimNodeDescInterfaceId InterfaceId = FUAFAnimNodeDescInterfaceId::MakeFromString(TEXT("IAnimNodeDescHasParameterBindings"));

		virtual ~IAnimNodeDescHasParameterBindings() = default;

		/** Returns the desc's parameter bindings. */
		[[nodiscard]] virtual const FUAFAssetParameterBindings& GetParameterBindings() const = 0;

#if WITH_EDITOR
		/**
		 * Rebuilds the parameter bindings from the referenced asset's Parameter variables.
		 * @param	OutDroppedBindings	If set, receives the names of the entries that had a binding and lost it.
		 * @return true if the bindings changed.
		 */
		virtual bool RefreshParameterBindings(TArray<FName>* OutDroppedBindings = nullptr) = 0;
#endif
	};

#if WITH_EDITOR
	/**
	 * Refreshes the parameter bindings of InDesc, if it has any.
	 * A desc with a null asset clears its bindings.
	 * @param	InDesc				The desc to refresh.
	 * @param	OutDroppedBindings	If set, receives the names of the entries that had a binding and lost it.
	 * @return true if the bindings changed.
	 */
	inline bool RefreshParameterBindings(FUAFAnimNodeDesc& InDesc, TArray<FName>* OutDroppedBindings = nullptr)
	{
		IAnimNodeDescHasParameterBindings* ParameterBindings = Cast<IAnimNodeDescHasParameterBindings>(&InDesc);
		return ParameterBindings != nullptr && ParameterBindings->RefreshParameterBindings(OutDroppedBindings);
	}

	/**
	 * Refreshes the parameter bindings of InDesc as a compile does.
	 * A compile can't tell a cleared asset from one that failed to load, so a desc with a null asset keeps its bindings.
	 * @param	InDesc				The desc to refresh.
	 * @param	OutDroppedBindings	If set, receives the names of the entries that had a binding and lost it.
	 * @return true if the bindings changed.
	 */
	UAFANIMNODE_API bool RefreshParameterBindingsForCompile(FUAFAnimNodeDesc& InDesc, TArray<FName>* OutDroppedBindings = nullptr);

	/**
	 * Refreshes the parameter bindings of every desc that InOwner holds in an instanced struct, nested descs included, as a compile does.
	 * The walk does not follow object references.
	 * Calls InOwner.Modify once, before the first change.
	 * @param	InOwner				The object whose properties hold the descs, such as a layer or a State Tree state.
	 * @param	OutDroppedBindings	If set, receives the names of the entries that had a binding and lost it.
	 * @return true if any bindings changed.
	 */
	UAFANIMNODE_API bool RefreshParameterBindingsIn(UObject& InOwner, TArray<FName>* OutDroppedBindings = nullptr);
#endif
}
