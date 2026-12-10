// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EvaluationVM/EvaluationVM.h"

#include "Animation/Skeleton.h"
#include "BoneContainer.h"
#include "EvaluationVM/KeyframeState.h"

namespace UE::UAF
{
	const FEvaluationVMStackName KEYFRAME_STACK_NAME = FName(TEXT("KeyframeStack"));

	FEvaluationVMStack::~FEvaluationVMStack()
	{
		FEvaluationVMStackEntry* EntryPtr = Top;
		while (EntryPtr != nullptr)
		{
			if (TypeDestructor)
			{
				TypeDestructor(EntryPtr->GetValuePtr());
			}

			FEvaluationVMStackEntry* PrevEntryPtr = EntryPtr->Prev;

			FMemory::Free(EntryPtr);

			EntryPtr = PrevEntryPtr;
		}
	}

	FEvaluationVM::FEvaluationVM(EEvaluationFlags InEvaluationFlags, const UE::UAF::FReferencePose& InReferencePose, int32 InCurrentLOD)
		: ReferencePose(&InReferencePose)
		, CurrentLOD(InCurrentLOD)
		, EvaluationFlags(InEvaluationFlags)
	{
	}

	bool FEvaluationVM::IsValid() const
	{
		return ReferencePose != nullptr;
	}

	void FEvaluationVM::Shrink()
	{
		InternalStacks.Shrink();
	}

	FKeyframeState FEvaluationVM::MakeReferenceKeyframe(bool bAdditiveKeyframe) const
	{
		// TODO: It would be great if we could support immutable poses that we can push/pop like normal mutable poses
		// This would allow us to cheaply push reference/identity poses
		// Tasks that consume poses can then choose to re-use a mutable pose (to avoid allocating a new one) and only
		// allocate one if all their inputs are immutable.
		// This would reduce the number of required intermediate poses.

		FKeyframeState Keyframe;

		if (EnumHasAnyFlags(EvaluationFlags, EEvaluationFlags::Bones) && ReferencePose != nullptr)
		{
			const bool bInitWithRefPose = true;

			Keyframe.Pose.PrepareForLOD(*ReferencePose, CurrentLOD, bInitWithRefPose, bAdditiveKeyframe);
		}

		if (EnumHasAnyFlags(EvaluationFlags, EEvaluationFlags::Curves))
		{
			Keyframe.Curves.SetFilter(&CurveFilter);
		}

		return Keyframe;
	}

	FKeyframeState FEvaluationVM::MakeUninitializedKeyframe(bool bAdditiveKeyframe) const
	{
		FKeyframeState Keyframe;

		if (EnumHasAnyFlags(EvaluationFlags, EEvaluationFlags::Bones) && ReferencePose != nullptr)
		{
			const bool bInitWithRefPose = false;

			Keyframe.Pose.PrepareForLOD(*ReferencePose, CurrentLOD, bInitWithRefPose, bAdditiveKeyframe);
		}

		if (EnumHasAnyFlags(EvaluationFlags, EEvaluationFlags::Curves))
		{
			Keyframe.Curves.SetFilter(&CurveFilter);
		}

		return Keyframe;
	}

	FEvaluationVMStack& FEvaluationVM::GetOrCreateStack(const FEvaluationVMStackName& StackName, uint32 TypeID)
	{
		if (FEvaluationVMStack* Stack = InternalStacks.FindByHash(StackName.NameHash, StackName.Name))
		{
			return *Stack;
		}

		FEvaluationVMStack& Stack = InternalStacks.AddByHash(StackName.NameHash, StackName.Name, FEvaluationVMStack());
		Stack.Name = StackName.Name;
		Stack.TypeID = TypeID;

		return Stack;
	}

	FEvaluationVMStack* FEvaluationVM::FindStack(const FEvaluationVMStackName& StackName, uint32 TypeID)
	{
		FEvaluationVMStack* Stack = InternalStacks.FindByHash(StackName.NameHash, StackName.Name);
		if (Stack == nullptr)
		{
			return nullptr;
		}

		if (!ensureMsgf(Stack->TypeID == TypeID, TEXT("Type mismatch! This evaluation stack is being queried with a different type than it was created with")))
		{
			return nullptr;
		}

		return Stack;
	}

	const FEvaluationVMStack* FEvaluationVM::FindStack(const FEvaluationVMStackName& StackName, uint32 TypeID) const
	{
		const FEvaluationVMStack* Stack = InternalStacks.FindByHash(StackName.NameHash, StackName.Name);
		if (Stack == nullptr)
		{
			return nullptr;
		}

		if (!ensureMsgf(Stack->TypeID == TypeID, TEXT("Type mismatch! This evaluation stack is being queried with a different type than it was created with")))
		{
			return nullptr;
		}

		return Stack;
	}

	const void* FEvaluationVM::PeekValueImpl(const FEvaluationVMStackName& StackName, uint32 TypeID, uint32 Offset) const
	{
		const FEvaluationVMStack* Stack = FindStack(StackName, TypeID);
		if (Stack == nullptr)
		{
			// Stack not found
			return nullptr;
		}

		const FEvaluationVMStackEntry* EntryPtr = Stack->Top;
		if (EntryPtr == nullptr)
		{
			// Stack is empty
			return nullptr;
		}

		uint32 Count = 0;
		while (EntryPtr != nullptr && Count < Offset)
		{
			EntryPtr = EntryPtr->Prev;
			Count++;
		}

		if (EntryPtr == nullptr)
		{
			// Offset is too far, not enough entries
			return nullptr;
		}

		return EntryPtr->GetValuePtr();
	}
}
