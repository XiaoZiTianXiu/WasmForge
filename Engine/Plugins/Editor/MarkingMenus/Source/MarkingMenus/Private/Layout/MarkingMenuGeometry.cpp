// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layout/MarkingMenuGeometry.h"

#include "Math/UnrealMathUtility.h"

namespace UE::MarkingMenus
{

TOptional<EMarkingMenuSlot> GetSlotForOffset(const FVector2f& InOffset, float InSelectionRadius)
{
	if (InOffset.Size() < InSelectionRadius)
	{
		return TOptional<EMarkingMenuSlot>();
	}

	// Slate is y-down, so flip Y to get a conventional counter-clockwise angle from east.
	float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(-InOffset.Y, InOffset.X));
	if (AngleDeg < 0.0f)
	{
		AngleDeg += 360.0f;
	}

	// Sectors are 45 degrees wide and centered on their direction, hence the half-sector shift.
	static constexpr EMarkingMenuSlot SectorToSlot[MarkingMenuRadialSlotCount] =
	{
		EMarkingMenuSlot::E, EMarkingMenuSlot::NE, EMarkingMenuSlot::N, EMarkingMenuSlot::NW,
		EMarkingMenuSlot::W, EMarkingMenuSlot::SW, EMarkingMenuSlot::S, EMarkingMenuSlot::SE
	};
	const int32 Sector = FMath::FloorToInt32((AngleDeg + 22.5f) / 45.0f) % MarkingMenuRadialSlotCount;
	return SectorToSlot[Sector];
}

FVector2f GetSlotDirection(EMarkingMenuSlot InSlot)
{
	// Literal table so the cardinal directions are exact rather than trig results.
	switch (InSlot)
	{
	case EMarkingMenuSlot::N:
		return FVector2f(0.0f, -1.0f);
	case EMarkingMenuSlot::NE:
		return FVector2f(UE_HALF_SQRT_2, -UE_HALF_SQRT_2);
	case EMarkingMenuSlot::E:
		return FVector2f(1.0f, 0.0f);
	case EMarkingMenuSlot::SE:
		return FVector2f(UE_HALF_SQRT_2, UE_HALF_SQRT_2);
	case EMarkingMenuSlot::S:
		return FVector2f(0.0f, 1.0f);
	case EMarkingMenuSlot::SW:
		return FVector2f(-UE_HALF_SQRT_2, UE_HALF_SQRT_2);
	case EMarkingMenuSlot::W:
		return FVector2f(-1.0f, 0.0f);
	case EMarkingMenuSlot::NW:
		return FVector2f(-UE_HALF_SQRT_2, -UE_HALF_SQRT_2);
	default:
		return FVector2f::ZeroVector;
	}
}

FVector2f GetSlotBoxTopLeft(EMarkingMenuSlot InSlot, const FVector2f& InBoxSize)
{
	if (InSlot == EMarkingMenuSlot::Overflow)
	{
		return FVector2f::ZeroVector;
	}

	const float DirectionX = GetSlotDirection(InSlot).X;
	const float InnerX = (InSlot == EMarkingMenuSlot::E || InSlot == EMarkingMenuSlot::W) ? MarkingMenuSideInnerX : MarkingMenuDiagonalInnerX;
	float Left = -InBoxSize.X * 0.5f;
	if (DirectionX > 0.0f)
	{
		Left = InnerX;
	}
	else if (DirectionX < 0.0f)
	{
		Left = -InnerX - InBoxSize.X;
	}

	int32 RowOffset = 0;
	switch (InSlot)
	{
	case EMarkingMenuSlot::N:
		RowOffset = -2;
		break;
	case EMarkingMenuSlot::NE:
	case EMarkingMenuSlot::NW:
		RowOffset = -1;
		break;
	case EMarkingMenuSlot::SE:
	case EMarkingMenuSlot::SW:
		RowOffset = 1;
		break;
	case EMarkingMenuSlot::S:
		RowOffset = 2;
		break;
	default:
		break;
	}

	return FVector2f(Left, RowOffset * MarkingMenuRowPitch - InBoxSize.Y * 0.5f);
}

TOptional<EMarkingMenuSlot> GetSlotBoxForOffset(const FVector2f& InOffset, TConstArrayView<FVector2f> InBoxSizes)
{
	const int32 SlotCount = FMath::Min(InBoxSizes.Num(), static_cast<int32>(MarkingMenuRadialSlotCount));
	for (int32 SlotIndex = 0; SlotIndex < SlotCount; ++SlotIndex)
	{
		const FVector2f& Size = InBoxSizes[SlotIndex];
		if (Size.X <= 0.0f || Size.Y <= 0.0f)
		{
			continue;
		}

		const EMarkingMenuSlot Slot = static_cast<EMarkingMenuSlot>(SlotIndex);
		const FVector2f TopLeft = GetSlotBoxTopLeft(Slot, Size);

		// Half-open, [left, left + width), so two boxes never both claim an edge.
		if (InOffset.X >= TopLeft.X && InOffset.X < TopLeft.X + Size.X && InOffset.Y >= TopLeft.Y && InOffset.Y < TopLeft.Y + Size.Y)
		{
			return Slot;
		}
	}
	return TOptional<EMarkingMenuSlot>();
}

TConstArrayView<EMarkingMenuSlot> GetAutoLayoutOrder()
{
	static constexpr EMarkingMenuSlot Order[] =
	{
		EMarkingMenuSlot::N, EMarkingMenuSlot::E, EMarkingMenuSlot::S, EMarkingMenuSlot::W,
		EMarkingMenuSlot::NE, EMarkingMenuSlot::SE, EMarkingMenuSlot::SW, EMarkingMenuSlot::NW
	};
	return TConstArrayView<EMarkingMenuSlot>(Order);
}

FVector2f GetOverflowRowCenter(int32 InRow)
{
	return FVector2f(0.0f, MarkingMenuOverflowFirstRowY + InRow * MarkingMenuOverflowRowHeight);
}

TOptional<int32> GetOverflowRowForOffset(const FVector2f& InOffset, int32 InRowCount)
{
	if (FMath::Abs(InOffset.X) > MarkingMenuOverflowHalfWidth)
	{
		return TOptional<int32>();
	}

	// Bands are half-open, [top, bottom), so a boundary belongs to the row below it.
	const float FirstBandTop = MarkingMenuOverflowFirstRowY - MarkingMenuOverflowRowHeight * 0.5f;
	const int32 Row = FMath::FloorToInt32((InOffset.Y - FirstBandTop) / MarkingMenuOverflowRowHeight);
	if (Row < 0 || Row >= InRowCount)
	{
		return TOptional<int32>();
	}
	return Row;
}

} // namespace UE::MarkingMenus

