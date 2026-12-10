// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VVMSuspension.h"

namespace Verse
{

struct FTrail;

struct VPlaceholder : public VCell
{
	DECLARE_DERIVED_VCPPCLASSINFO(COREUOBJECT_API, VCell);
	COREUOBJECT_API static TGlobalTrivialEmergentTypePtr<&StaticCppClassInfo> GlobalTrivialEmergentType;

	enum class EMode : uint8
	{
		HasSuspension,
		HasValue,
		HasParent,
	};

	TWriteBarrier<VValue> Value;

	AUTORTFM_DISABLE static VPlaceholder& New(FAllocationContext Context, uint16 SplitDepth)
	{
		return *new (Context.AllocateFastCell(sizeof(VPlaceholder))) VPlaceholder(Context, SplitDepth);
	}

	uint16 SplitDepth() const { return Misc2And3; }
	bool HasSuspension() const { return Mode() == EMode::HasSuspension; }
	bool HasValue() const { return Mode() == EMode::HasValue; }
	bool HasParent() const { return Mode() == EMode::HasParent; }

	VSuspension* GetSuspension() const
	{
		checkSlow(HasSuspension());
		if (Value.Get().IsUninitialized())
		{
			return nullptr;
		}
		else
		{
			return &Value.Get().AsCell().StaticCast<VSuspension>();
		}
	}

	VValue GetValue() const
	{
		checkSlow(HasValue());
		return Value.Get();
	}

	VPlaceholder* GetParent() const
	{
		checkSlow(HasParent());
		return &Value.Get().AsPlaceholder();
	}

	AUTORTFM_DISABLE void Unify(FAllocationContext Context, FTrail& Trail, VPlaceholder& Other)
	{
		checkSlow(HasSuspension() && Other.HasSuspension());
		if (this == &Other)
		{
			return;
		}
		if (!GetSuspension())
		{
			SetParentTrailed(Context, Trail, Other);
			return;
		}
		if (!Other.GetSuspension())
		{
			Other.SetParentTrailed(Context, Trail, *this);
			return;
		}
		// No need to trail the copying of suspensions.  Any unification that
		// needs to be undone will also result in all related suspensions
		// having `bFailed` failure contexts.
		GetSuspension()->Last().Next.Set(Context, Other.GetSuspension());
		Other.SetParentTrailed(Context, Trail, *this);
	}

	VSuspension* SetValue(FAccessContext Context, VValue InValue)
	{
		checkSlow(!InValue.IsPlaceholder());
		VSuspension* Result = GetSuspension();
		Mode() = EMode::HasValue;
		Value.Set(Context, InValue);
		return Result;
	}

	AUTORTFM_DISABLE VSuspension* SetValueTrailed(FAllocationContext Context, FTrail& Trail, VValue InValue)
	{
		checkSlow(!InValue.IsPlaceholder());
		VSuspension* Result = GetSuspension();
		SetModeTrailed(Context, Trail, EMode::HasValue);
		Value.SetTrailed(Context, Trail, InValue);
		return Result;
	}

	COREUOBJECT_API VValue Follow();

	// TODO: For perf, think through if FIFO or LIFO will be faster.
	void EnqueueSuspension(FAccessContext Context, VSuspension& Suspension)
	{
		VPlaceholder& Root = Follow().GetRootPlaceholder();
		if (VSuspension* PreviousSuspension = Root.GetSuspension())
		{
			Suspension.Next.Set(Context, PreviousSuspension);
		}
		Root.Value.Set(Context, Suspension);
	}

private:
	void SetParent(FAccessContext Context, VPlaceholder& Other)
	{
		Mode() = EMode::HasParent;
		Value.Set(Context, VValue::Placeholder(Other));
	}

	AUTORTFM_DISABLE void SetParentTrailed(FAllocationContext Context, FTrail& Trail, VPlaceholder& Other)
	{
		SetModeTrailed(Context, Trail, EMode::HasParent);
		Value.SetTrailed(Context, Trail, VValue::Placeholder(Other));
	}

	EMode& Mode() const { return *BitCast<EMode*>(&Misc3); }

	AUTORTFM_DISABLE void SetModeTrailed(FAllocationContext Context, FTrail& Trail, EMode InMode);

	AUTORTFM_DISABLE VPlaceholder(FAllocationContext Context, uint16 InputSplitDepth)
		: VCell(Context, &GlobalTrivialEmergentType.Get(Context))
	{
		checkSlow(SplitDepth() == InputSplitDepth);
		Misc2And3 = InputSplitDepth;
		Mode() = EMode::HasSuspension;
		checkSlow(!GetSuspension());
	}
};
} // namespace Verse
#endif // WITH_VERSE_VM
