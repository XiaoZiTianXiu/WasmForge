// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VVMBytecode.h"
#include "VVMCell.h"
#include "VVMGlobalTrivialEmergentTypePtr.h"
#include "VVMProcedure.h"
#include <array>
#include <type_traits>

namespace Verse
{
struct FOp;
struct VFailureContext;
struct VProcedure;
struct VTask;

struct VSuspension : VCell
{
	DECLARE_DERIVED_VCPPCLASSINFO(COREUOBJECT_API, VCell);

	TWriteBarrier<VFailureContext> FailureContext;
	TWriteBarrier<VTask> Task;
	TWriteBarrier<VSuspension> Next;

	// This field is only needed during cooking.
#if WITH_EDITORONLY_DATA
	TWriteBarrier<VPackage> CurrentPackage;
#endif
	// TODO: These fields are needed for CVarForceCompileFramework, but should otherwise be WITH_EDITORONLY_DATA.
	TWriteBarrier<VValue> CurrentOuter;
	EObjectFlags CurrentFlags;

	VSuspension& Last()
	{
		VSuspension* Current = this;
		while (Current->Next)
		{
			Current = Current->Next.Get();
		}
		return *Current;
	}

protected:
	VSuspension(FAllocationContext Context, VEmergentType* EmergentType, VFailureContext* FailureContext, VTask* Task);
};

// Base struct for all bytecode suspension capture structs.
struct FBytecodeSuspensionCaptures
{
	FBytecodeSuspensionCaptures() = default;

	// Copy constructor / assignment operator deleted as attempting to copy a
	// FBytecodeSuspensionCaptures is dangerous and likely a bug. This is
	// because FBytecodeSuspensionCaptures are allocated at the tail end of a
	// VBytecodeSuspension, and are obtained by calling
	// VBytecodeSuspension::FromCaptures(). It is not expected to have these
	// constructed in any other way.
	FBytecodeSuspensionCaptures(const FBytecodeSuspensionCaptures&) = delete;
	FBytecodeSuspensionCaptures& operator=(const FBytecodeSuspensionCaptures&) = delete;
};

struct VBytecodeSuspension : public VSuspension
{
	DECLARE_DERIVED_VCPPCLASSINFO(COREUOBJECT_API, VSuspension);
	COREUOBJECT_API static TGlobalTrivialEmergentTypePtr<&StaticCppClassInfo> GlobalTrivialEmergentType;

	template <typename Captures>
	static VBytecodeSuspension& New(FAllocationContext Context, VFailureContext& FailureContext, VTask& Task, VProcedure& Procedure, FOp* PC, const Captures& TheCaptures)
	{
		static_assert(std::is_same_v<Captures, std::decay_t<Captures>>);
		std::byte* Allocation = std::is_trivially_destructible_v<Captures>
								  ? Context.AllocateFastCell(CapturesOffset<Captures>() + sizeof(Captures))
								  : Context.Allocate(FHeap::DestructorSpace, CapturesOffset<Captures>() + sizeof(Captures));
		return *new (Allocation) VBytecodeSuspension(Context, FailureContext, Task, Procedure, PC, TheCaptures);
	}

	TWriteBarrier<VProcedure> Procedure;
	const EOpcode Opcode;
	const uint32 BytecodeOffset;

	template <typename Captures UE_REQUIRES(std::is_base_of_v<FBytecodeSuspensionCaptures, Captures>)>
	Captures& GetCaptures()
	{
		static_assert(std::is_same_v<Captures, std::decay_t<Captures>>);
		return *std::launder(reinterpret_cast<Captures*>(reinterpret_cast<char*>(this) + CapturesOffset<Captures>()));
	}

	template <typename Captures UE_REQUIRES(std::is_base_of_v<FBytecodeSuspensionCaptures, Captures>)>
	static VBytecodeSuspension& FromCaptures(Captures& TheCaptures)
	{
		return *std::launder(reinterpret_cast<VBytecodeSuspension*>(reinterpret_cast<char*>(&TheCaptures) - CapturesOffset<Captures>()));
	}

	template <typename TFunc>
	void CaptureSwitch(const TFunc& Func);

private:
	template <typename Captures UE_REQUIRES(std::is_base_of_v<FBytecodeSuspensionCaptures, Captures>)>
	static size_t CapturesOffset()
	{
		return Align(sizeof(VBytecodeSuspension), alignof(Captures));
	}

	template <typename Captures>
	VBytecodeSuspension(FAllocationContext Context, VFailureContext& FailureContext, VTask& Task, VProcedure& Procedure, FOp* PC, const Captures& TheCaptures)
		: VSuspension(Context, &GlobalTrivialEmergentType.Get(Context), &FailureContext, &Task)
		, Procedure(Context, &Procedure)
		, Opcode(PC->Opcode)
		, BytecodeOffset(Procedure.BytecodeOffset(*PC))
	{
		static_assert(std::is_same_v<Captures, std::decay_t<Captures>>);
		new (&GetCaptures<Captures>()) Captures(Context, TheCaptures);
	}

	~VBytecodeSuspension();
};

// This is used when you want to run a callback when a placeholder resolves its value.
// The Args array is there to capture and mark the VValue arguments that the lambda
// wants to use.
struct VLambdaSuspension : public VSuspension
{
	DECLARE_DERIVED_VCPPCLASSINFO(COREUOBJECT_API, VSuspension);
	COREUOBJECT_API static TGlobalTrivialEmergentTypePtr<&StaticCppClassInfo> GlobalTrivialEmergentType;

	typedef void (*CallbackType)(FRunningContext, VLambdaSuspension& This, VSuspension*& ToFire);

	TWriteBarrier<VValue>* Args()
	{
		return BitCast<TWriteBarrier<VValue>*>(BitCast<char*>(this) + ArgsOffset());
	}

	uint32 NumValues;
	CallbackType Callback;

	template <typename... Args>
	static VLambdaSuspension& New(FAllocationContext Context, VFailureContext& FailureContext, VTask& Task, CallbackType Callback, Args&&... TheArgs)
	{
		return *new (Context.AllocateFastCell(AllocationSize(sizeof...(Args)))) VLambdaSuspension(Context, FailureContext, Task, Callback, std::forward<Args>(TheArgs)...);
	}

private:
	static size_t ArgsOffset()
	{
		return Align(sizeof(VLambdaSuspension), alignof(TWriteBarrier<VValue>));
	}

	static size_t AllocationSize(uint32 NumValues)
	{
		return ArgsOffset() + NumValues * sizeof(TWriteBarrier<VValue>);
	}

	template <typename... ArgsType>
	VLambdaSuspension(FAllocationContext Context, VFailureContext& FailureContext, VTask& Task, CallbackType Callback, ArgsType&&... TheArgs)
		: VSuspension(Context, &GlobalTrivialEmergentType.Get(Context), &FailureContext, &Task)
		, NumValues(sizeof...(ArgsType))
		, Callback(Callback)
	{
		new (Args()) TWriteBarrier<VValue>[] {
			TWriteBarrier<VValue>(Context, std::forward<ArgsType>(TheArgs))...
		};
	}
};

} // namespace Verse
#endif // WITH_VERSE_VM
