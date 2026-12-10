// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EngineDefines.h"
#include "UAF/UAFStack.h"

#define UE_API UAFANIMNODE_API

#if UE_ENABLE_DEBUG_DRAWING
struct FRigVMDrawInterface;
#endif

namespace UE::UAF
{
	/*
	 * FUAFAnimOpEvaluator
	 *
	 * Base class for AnimOp evaluators that provides basic functionality.
	 */
	class FUAFAnimOpEvaluator
	{
	public:
		UE_NONCOPYABLE(FUAFAnimOpEvaluator);	// We disallow copy/move semantics

		// Returns the object that hosts the current anim graph
		[[nodiscard]] UObject* GetHostObject() const;

		// Returns a user defined stack and creates it if it doesn't exist yet
		template<typename ValueType>
		[[nodiscard]] TUAFStack<ValueType>& GetOrCreateStack(const FUAFStackName& StackName);

		// Returns a pointer to a user defined stack, can be nullptr if it doesn't exist yet
		template<typename ValueType>
		[[nodiscard]] TUAFStack<ValueType>* FindStack(const FUAFStackName& StackName);

		// Returns a pointer to a user defined stack, can be nullptr if it doesn't exist yet
		template<typename ValueType>
		[[nodiscard]] const TUAFStack<ValueType>* FindStack(const FUAFStackName& StackName) const;

#if UE_ENABLE_DEBUG_DRAWING
		// Returns the RigVM debug draw interface
		[[nodiscard]] FRigVMDrawInterface* GetDebugDrawInterface() const;

		// Sets the RigVM debug draw interface
		void SetDebugDrawInterface(FRigVMDrawInterface* InDebugDrawInterface);
#endif

	protected:
		UE_API explicit FUAFAnimOpEvaluator(UObject* HostObject);
		UE_API ~FUAFAnimOpEvaluator();

	private:
		// The anim graph host object
		UObject* HostObject = nullptr;

		// User defined stacks that AnimOps can use
		TMap<FName, TUniquePtr<FUAFStack>> UserDefinedStacks;

#if UE_ENABLE_DEBUG_DRAWING
		FRigVMDrawInterface* DebugDrawInterface = nullptr;
#endif
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline UObject* FUAFAnimOpEvaluator::GetHostObject() const
	{
		return HostObject;
	}

	template<typename ValueType>
	inline TUAFStack<ValueType>& FUAFAnimOpEvaluator::GetOrCreateStack(const FUAFStackName& StackName)
	{
		if (TUniquePtr<FUAFStack>* Stack = UserDefinedStacks.FindByHash(StackName.GetNameHash(), StackName.GetName()))
		{
			checkf(Stack->Get()->GetTypeID() == GetStackTypeID<ValueType>(), TEXT("Type mismatch! This stack is being queried with a different type than it was created with."));
			return *static_cast<TUAFStack<ValueType>*>(Stack->Get());
		}

		TUniquePtr<FUAFStack> Stack = MakeUnique<TUAFStack<ValueType>>(StackName);
		return *static_cast<TUAFStack<ValueType>*>(UserDefinedStacks.AddByHash(StackName.GetNameHash(), StackName.GetName(), MoveTemp(Stack)).Get());
	}

	template<typename ValueType>
	inline TUAFStack<ValueType>* FUAFAnimOpEvaluator::FindStack(const FUAFStackName& StackName)
	{
		TUniquePtr<FUAFStack>* Stack = UserDefinedStacks.FindByHash(StackName.GetNameHash(), StackName.GetName());
		checkf(Stack == nullptr || Stack->Get()->GetTypeID() == GetStackTypeID<ValueType>(), TEXT("Type mismatch! This stack is being queried with a different type than it was created with."));
		return Stack != nullptr ? static_cast<TUAFStack<ValueType>*>(Stack->Get()) : nullptr;
	}

	template<typename ValueType>
	inline const TUAFStack<ValueType>* FUAFAnimOpEvaluator::FindStack(const FUAFStackName& StackName) const
	{
		const TUniquePtr<FUAFStack>* Stack = UserDefinedStacks.FindByHash(StackName.GetNameHash(), StackName.GetName());
		checkf(Stack == nullptr || Stack->Get()->GetTypeID() == GetStackTypeID<ValueType>(), TEXT("Type mismatch! This stack is being queried with a different type than it was created with."));
		return Stack != nullptr ? static_cast<const TUAFStack<ValueType>*>(Stack->Get()) : nullptr;
	}

#if UE_ENABLE_DEBUG_DRAWING
	inline FRigVMDrawInterface* FUAFAnimOpEvaluator::GetDebugDrawInterface() const
	{
		return DebugDrawInterface;
	}

	inline void FUAFAnimOpEvaluator::SetDebugDrawInterface(FRigVMDrawInterface* InDebugDrawInterface)
	{
		DebugDrawInterface = InDebugDrawInterface;
	}
#endif
}

#undef UE_API
