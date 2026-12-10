// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"

#define UE_API UAFCONTROLRIG_API

class UScriptStruct;
struct FAssetData;
struct FControlRigAssetStrongReference;

namespace UE::UAF::ControlRig
{
	/**
	 * EUAFControlRigKind
	 *
	 * What a Control Rig asset does with the pose that reaches it. This selects which anim node a rig
	 * belongs in: a Generator goes in FUAFControlRigDesc, which has no input pin, and a Modifier goes in
	 * FUAFControlRigModifierDesc, which wraps an input.
	 *
	 * A rig is classified by its Backwards Solve event, because a rig that has one is authored to sit on
	 * top of an incoming pose. Nothing in a rig states that its forward solve reads the input pose, so
	 * this is a proxy. A rig that modifies the pose without a Backwards Solve event reads as a Generator.
	 */
	enum class EUAFControlRigKind : uint8
	{
		// Produces a full pose (ignores any input pose it might have)
		Generator,

		// Modifies the pose that reaches it
		Modifier,
	};

	/**
	 * The kind of a loaded rig.
	 *
	 * The caller must have loaded the rig. An invalid reference reports Generator, which is what a node
	 * with no rig produces.
	 */
	[[nodiscard]] UE_API EUAFControlRigKind GetControlRigKind(const FControlRigAssetStrongReference& Reference);

	/**
	 * The kind of a rig that is not loaded, read from the asset registry.
	 *
	 * The event list decides. The bSupportsInversion tag is read only without it, because a rig saved before that
	 * flag was computed from the events tags it false. Unset when both tags are missing, which is the case for an
	 * old asset.
	 *
	 * The tags describe the rig's events and say nothing about its class, so this has no FK case. The overload
	 * above needs one only for a class reference to the native UFKControlRig, which no asset can be: a Control
	 * Rig Blueprint reports its own generated class, and a UControlRigRuntimeAsset reports UControlRig or
	 * UModularRig.
	 */
	[[nodiscard]] UE_API TOptional<EUAFControlRigKind> GetControlRigKind(const FAssetData& AssetData);

	/**
	 * Whether a rig that is not loaded is a rig module, read from the asset registry. A rig module runs only inside a
	 * modular rig, which resolves its connectors, so no anim node can run one. For a loaded rig, ask
	 * FControlRigAssetStrongReference::IsRigModule.
	 */
	[[nodiscard]] UE_API bool IsRigModule(const FAssetData& AssetData);

	/**
	 * Whether the kind of a rig limits where it may go, set by the console variable UAF.ControlRig.EnforceRigKind
	 * (off by default).
	 *
	 * The kind is a proxy: many rigs modify the incoming pose without a Backwards Solve event, and read as a
	 * Generator. Turning this off lets either Control Rig node take any rig, lets a slot that allows no modifier take
	 * any rig, and stops the compile from reporting a rig of the wrong kind. A rig that replaces the rig of a Control
	 * Rig node then keeps that node. The kind still picks the node that a rig dropped in an empty slot makes, and a
	 * rig module is still refused.
	 */
	[[nodiscard]] UE_API bool IsRigKindEnforced();

	/**
	 * Overrides IsRigKindEnforced for its lifetime, whatever the console variable holds, so that a test can rely on
	 * either mode. A test cannot set the console variable and put it back: a set raises the priority of the variable
	 * for the rest of the session, so a later ini or device profile value would no longer apply.
	 */
	class FScopedRigKindEnforcement
	{
	public:
		UE_API explicit FScopedRigKindEnforcement(bool bEnforce);
		UE_API ~FScopedRigKindEnforcement();

		UE_NONCOPYABLE(FScopedRigKindEnforcement);

	private:
		TOptional<bool> PreviousOverride;
	};

#if WITH_EDITOR
	/**
	 * Whether an author may place a rig of Kind in a slot.
	 *
	 * The answer does not depend on the node that the slot holds. While the kind is enforced, the rig picks its node,
	 * so like any other asset it can turn a Control Rig Modifier node into a Control Rig node, and the reverse. A slot
	 * that allows no modifier, such as a FUAFAnimNodeDescEx base, takes a Generator only, unless IsRigKindEnforced is
	 * false.
	 *
	 * An unset Kind is a rig saved before the registry tags existed. It counts as a Generator, like any rig with
	 * no known Backwards Solve event.
	 */
	[[nodiscard]] UE_API bool CanPlaceRig(TOptional<EUAFControlRigKind> Kind, bool bAllowModifiers);

	/**
	 * Whether a rig of Kind suits a descriptor of type DescStruct that keeps its type, as it does when only its
	 * rig changes. FUAFControlRigDesc takes a Generator only, and FUAFControlRigModifierDesc a Modifier only. Any
	 * other type takes either kind, and so does every type when IsRigKindEnforced is false.
	 *
	 * An unset Kind counts as a Generator, as it does for CanPlaceRig.
	 */
	[[nodiscard]] UE_API bool DoesRigSuitDesc(TOptional<EUAFControlRigKind> Kind, const UScriptStruct* DescStruct);
#endif
}

#undef UE_API
