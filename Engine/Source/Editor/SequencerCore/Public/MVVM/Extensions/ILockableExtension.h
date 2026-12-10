// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MVVM/ViewModelTypeID.h"
#include "MVVM/Extensions/HierarchicalCacheExtension.h"

#define UE_API SEQUENCERCORE_API

namespace UE
{
namespace Sequencer
{

enum class ELockableLockState
{
	None,
	Locked,
	PartiallyLocked,
};

/**
 * An extension for models that can be locked
 */
class ILockableExtension
{
public:

	UE_SEQUENCER_DECLARE_VIEW_MODEL_TYPE_ID_API(UE_API, ILockableExtension)

	virtual ~ILockableExtension()= default;

	/** Returns whether this item is locked */
	virtual ELockableLockState GetLockState() const = 0;

	/** Set whether this item is locked */
	virtual void SetIsLocked(bool bIsLocked) = 0;
};

/**
 * Lock or unlock Item and every lockable view model below it, as the outliner's lock column does. What lies below is
 * whatever the view models present as their children, such as the sections an expanded row shows on rows of their
 * own, so this needs the view models of an open Sequencer. ILockableExtension::SetIsLocked on its own locks only
 * what that one view model owns.
 */
UE_API void SetOutlinerItemLocked(const FViewModelPtr& Item, bool bIsLocked);

enum class ECachedLockState
{
	None                     = 0,

	Lockable                 = 1 << 0,
	LockableChildren         = 1 << 1,
	Locked                   = 1 << 2,
	PartiallyLockedChildren  = 1 << 3,
	ImplicitlyLockedByParent = 1 << 4,

	InheritedFromChildren = LockableChildren | PartiallyLockedChildren,
};
ENUM_CLASS_FLAGS(ECachedLockState)

class FLockStateCacheExtension
	: public TFlagStateCacheExtension<ECachedLockState>
{
public:

	UE_SEQUENCER_DECLARE_VIEW_MODEL_TYPE_ID_API(UE_API, FLockStateCacheExtension);

private:

	UE_API ECachedLockState ComputeFlagsForModel(const FViewModelPtr& ViewModel) override;
	UE_API void PostComputeChildrenFlags(const FViewModelPtr& ViewModel, ECachedLockState& OutThisModelFlags, ECachedLockState& OutPropagateToParentFlags) override;
};

} // namespace Sequencer
} // namespace UE

#undef UE_API
