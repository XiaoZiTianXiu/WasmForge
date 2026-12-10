// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/Tuple.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class ISequencer;
class UControlRig;
class USceneComponent;

namespace UE::ControlRig
{

/**
 * RAII helper that saves the current editor object selection and Control Rig control selection,
 * then restores both when it goes out of scope. This is used around Sequencer operations such
 * as anim layer add/merge that may rebuild sections or tracks and temporarily clear selection.
 */
struct FSaveScopedControlRigSelection : FNoncopyable
{
	explicit FSaveScopedControlRigSelection(const TWeakPtr<ISequencer>& InWeakSequencer);
	~FSaveScopedControlRigSelection();

private:
	TWeakPtr<ISequencer> WeakSequencer;

	TArray<TWeakObjectPtr<AActor>> SavedActorSelections;
	TArray<TWeakObjectPtr<USceneComponent>> SavedComponentSelections;
	TArray<TPair<TWeakObjectPtr<UControlRig>, TArray<FName>>> SavedControlSelections;
};

} // namespace UE::ControlRig
