// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimNextFunctionReference.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescValidationSink.h"
#include "UAF/AnimNodes/UAFCallFunctionNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFTwoWayBlendNode.h"

#include "UAFAnimTreeValidationTestTypes.generated.h"

namespace UE::UAF
{
	/**
	 * FUAFValidationTestNodeDesc
	 *
	 * A descriptor that reports whatever a test asks it to, so the compiler's validation path can be
	 * exercised without an asset of any kind.
	 *
	 * Hidden, so it stays out of the node placement menu that this module's editor target also loads.
	 *
	 * Reflected types need a header: UHT does not read a .cpp.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFValidationTestNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		bool bReportError = false;

		UPROPERTY()
		bool bReportWarning = false;

		// Counts across every instance, because the copy the compiler validates never reaches the test.
		// A test resets this before it compiles
		static inline int32 NumValidateCalls = 0;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual void Validate(IUAFAnimNodeDescValidationSink& Sink) const override
		{
			NumValidateCalls++;

			if (bReportError)
			{
				Sink.AddError(NSLOCTEXT("UAFAnimTreeValidationTests", "TestError", "@@ reports a test error."));
			}

			if (bReportWarning)
			{
				Sink.AddWarning(NSLOCTEXT("UAFAnimTreeValidationTests", "TestWarning", "@@ reports a test warning."));
			}
		}
#endif
	};

	/**
	 * FUAFUpgradedTestNodeDesc
	 *
	 * What FUAFUpgradeTestNodeDesc becomes. A modifier, so it declares the pose input the old descriptor
	 * used to declare, which is what lets a graph node keep the link it already has.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFUpgradedTestNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()
	};

	/**
	 * FUAFUpgradeTestNodeDesc
	 *
	 * Stands in for a descriptor that lost a pose input, so the upgrade path can be exercised without a
	 * Control Rig. It reports the same two signals a real one does: a deprecated member for a baked tree,
	 * and the old pin name for an authored graph node.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFUpgradeTestNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		// The pin the old descriptor declared, which a graph node still holds a link on
		static inline const FName OldInputPinName = FName(TEXT("Input"));

		// Stands in for a non-empty deprecated input member on a baked descriptor
		UPROPERTY()
		bool bHasDeprecatedInput = false;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override
		{
			if (!bHasDeprecatedInput && !ConnectedInputNames.Contains(OldInputPinName))
			{
				return TInstancedStruct<FUAFAnimNodeDesc>();
			}

			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradedTestNodeDesc>(FUAFUpgradedTestNodeDesc());
		}
#endif
	};

	/**
	 * FUAFChainedUpgradeTestNodeDesc
	 *
	 * Upgrades to a FUAFUpgradeTestNodeDesc that upgrades again, so a test can tell a descriptor asked once from
	 * one asked twice: asked once it becomes a FUAFUpgradeTestNodeDesc, asked twice a FUAFUpgradedTestNodeDesc.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFChainedUpgradeTestNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override
		{
			FUAFUpgradeTestNodeDesc Next;
			Next.bHasDeprecatedInput = true;
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradeTestNodeDesc>(Next);
		}
#endif
	};

	/**
	 * FUAFMoveOutOfDescExTestNodeDesc
	 *
	 * Upgrades to a modifier and moves its FUAFAnimNodeDescEx child into the modifier's TInstancedStruct input, the
	 * shape of a Control Rig node that becomes a modifier. The child has already upgraded itself during its own
	 * serialization, so the walk must not ask it again.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFMoveOutOfDescExTestNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		FUAFAnimNodeDescEx Input;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override
		{
			// The baked node, because the base alone would drop the modifiers
			FUAFUpgradedTestNodeDesc Next;
			Next.Input = Input.Get();
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradedTestNodeDesc>(Next);
		}
#endif
	};

	/**
	 * FUAFMoveIntoDescExTestNodeDesc
	 *
	 * Upgrades to a Two Way Blend and moves its TInstancedStruct child into the blend's first FUAFAnimNodeDescEx input.
	 * Nothing serialized that FUAFAnimNodeDescEx, so the walk must ask the child before the move.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFMoveIntoDescExTestNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		TInstancedStruct<FUAFAnimNodeDesc> Child;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override
		{
			FUAFTwoWayBlendDesc Next;
			Next.InputA = FUAFAnimNodeDescEx::Make(Child, {});
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(Next);
		}
#endif
	};

	/**
	 * FUAFDeprecatedChildTestNodeDesc
	 *
	 * Like FUAFMoveIntoDescExTestNodeDesc, but the child sits in a deprecated member, where old content keeps an input
	 * that the current type no longer declares. A deprecated member is not a pin, but the walk must still reach it.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFDeprecatedChildTestNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		TInstancedStruct<FUAFAnimNodeDesc> Child_DEPRECATED;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override
		{
			FUAFTwoWayBlendDesc Next;
			Next.InputA = FUAFAnimNodeDescEx::Make(Child_DEPRECATED, {});
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFTwoWayBlendDesc>(Next);
		}
#endif
	};

	/**
	 * FUAFUpgradeTestModifierDesc
	 *
	 * A modifier that upgrades to another modifier, for containers that keep a list of modifiers outside any
	 * FUAFAnimNodeDescEx.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFUpgradeTestModifierDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override
		{
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradedTestNodeDesc>(FUAFUpgradedTestNodeDesc());
		}
#endif
	};

	/**
	 * FUAFModifierToLeafUpgradeTestDesc
	 *
	 * A modifier that upgrades to a Sequence Player, which is not a modifier. A slot that holds any descriptor
	 * accepts the replacement, and a modifier slot refuses it.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFModifierToLeafUpgradeTestDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override
		{
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc());
		}
#endif
	};

	/**
	 * FUAFLegacyCallFunctionTestNodeDesc
	 *
	 * The layout FUAFCallFunctionNodeDesc had before its function reference became an FUAFFunctionCall, so a test can
	 * write data the way an older asset stored it.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFLegacyCallFunctionTestNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		FAnimNextFunctionReference FunctionReference;

		UPROPERTY()
		EUAFCallFunctionSite CallSite = EUAFCallFunctionSite::OnCreate;
	};

	/**
	 * FUAFModifierSlotTestNodeDesc
	 *
	 * Declares a child slot narrower than TInstancedStruct<FUAFAnimNodeDesc>, so a test can check that the upgrade walk
	 * reads the declared base of a child entry instead of assuming the widest one.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFModifierSlotTestNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY()
		TInstancedStruct<FUAFModifierAnimNodeDesc> Modifier;
	};

	/**
	 * FUAFCopyCountTestModifierDesc
	 *
	 * A modifier that counts the times it is copied, so a test can prove that a walk with nothing to convert copies
	 * nothing. The walk runs on every editor load, so a copy there costs time on every asset.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFCopyCountTestModifierDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		// Counts across every instance. A test resets this before the walk
		static inline int32 NumCopies = 0;

		FUAFCopyCountTestModifierDesc() = default;

		FUAFCopyCountTestModifierDesc(const FUAFCopyCountTestModifierDesc& Other)
			: FUAFModifierAnimNodeDesc(Other)
		{
			NumCopies++;
		}

		// TInstancedStruct copies a struct that is not POD with its copy assignment
		FUAFCopyCountTestModifierDesc& operator=(const FUAFCopyCountTestModifierDesc& Other)
		{
			FUAFModifierAnimNodeDesc::operator=(Other);
			NumCopies++;
			return *this;
		}

		// A user-declared copy suppresses the implicit moves, and a move would then count as a copy
		FUAFCopyCountTestModifierDesc(FUAFCopyCountTestModifierDesc&&) = default;
		FUAFCopyCountTestModifierDesc& operator=(FUAFCopyCountTestModifierDesc&&) = default;
	};

	/**
	 * FUAFValidationTestModifierDesc
	 *
	 * A modifier that counts the times it is validated, so a test can check that the compiler validates a
	 * modifier and the descriptor it wraps once each, as separate nodes.
	 */
	USTRUCT(meta = (Hidden))
	struct FUAFValidationTestModifierDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		// Counts across every instance, for the same reason as FUAFValidationTestNodeDesc
		static inline int32 NumValidateCalls = 0;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		virtual void Validate(IUAFAnimNodeDescValidationSink& Sink) const override
		{
			NumValidateCalls++;
		}
#endif
	};
}
