// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleEraser.h"
#include "Algo/AnyOf.h"
#include "Containers/Set.h"
#include "Math/UnrealMathUtility.h"

namespace UE::Doodle
{

bool FEraserTip::IsHard() const
{
	return Opacity >= 1.f && Hardness >= 1.f;
}

float FEraserTip::GetFullEraseScale() const
{
	return Opacity >= 1.f ? Hardness : -1.f;
}

FEraserStyle FDoodleErasers::GetStyle(int32 InIndex) const
{
	return FEraserStyle
		{
			.Size = BrushSizes[InIndex],
			.Tip = FEraserTip
				{
					.Opacity = Opacities[InIndex],
					.Hardness = Hardnesses[InIndex],
				},
		};
}

void FDoodleErasers::AddEraser(const FGuid& InId, const FGuid& InPrimitiveId, TConstArrayView<FVector2f> InPoints, TConstArrayView<float> InScales, const FEraserStyle& InStyle)
{
	EnsureValidNum();

	Ids.Add(InId);
	PrimitiveIds.Add(InPrimitiveId);
	AddStroke(FStroke{ .Points = TArray<FVector2f>(InPoints), .Scales = TArray<float>(InScales) });
	BrushSizes.Add(InStyle.Size);
	Opacities.Add(FMath::Clamp(InStyle.Tip.Opacity, 0.f, 1.f));
	Hardnesses.Add(FMath::Clamp(InStyle.Tip.Hardness, 0.f, 1.f));
}

bool FDoodleErasers::RemoveErasers(const TSet<FGuid>& InPrimitiveIds)
{
	if (InPrimitiveIds.IsEmpty() || !EnsureValidNum())
	{
		return false;
	}

	const bool bContainsPrimitiveToRemove = Algo::AnyOf(PrimitiveIds,
		[&InPrimitiveIds](const FGuid& InPrimitiveId)
		{
			return InPrimitiveIds.Contains(InPrimitiveId);
		});

	if (!bContainsPrimitiveToRemove)
	{
		return false;
	}

	{
		const int32 EraserNum = Num();

		FDoodleErasers ErasersToKeep;
		ErasersToKeep.Ids.Reserve(EraserNum);
		ErasersToKeep.PrimitiveIds.Reserve(EraserNum);
		ErasersToKeep.ReserveStrokes(EraserNum, GetAllPoints().Num(), GetAllStrokeScales().Num());
		ErasersToKeep.BrushSizes.Reserve(EraserNum);
		ErasersToKeep.Opacities.Reserve(EraserNum);
		ErasersToKeep.Hardnesses.Reserve(EraserNum);

		for (int32 Index = 0; Index < EraserNum; ++Index)
		{
			if (!InPrimitiveIds.Contains(PrimitiveIds[Index]))
			{
				ErasersToKeep.AddEraser(Ids[Index], PrimitiveIds[Index], GetPoints(Index), GetStrokeScales(Index), GetStyle(Index));
			}
		}

		*this = MoveTemp(ErasersToKeep);
	}

	Ids.Shrink();
	PrimitiveIds.Shrink();
	ShrinkStrokes();
	BrushSizes.Shrink();
	Opacities.Shrink();
	Hardnesses.Shrink();
	return true;
}

void FDoodleErasers::Append(FDoodleErasers&& InOther)
{
	if (this == &InOther)
	{
		return;
	}

	EnsureValidNum();
	InOther.EnsureValidNum();

	Ids.Append(MoveTemp(InOther.Ids));
	PrimitiveIds.Append(MoveTemp(InOther.PrimitiveIds));
	AppendStrokes(MoveTemp(InOther.Strokes));
	BrushSizes.Append(MoveTemp(InOther.BrushSizes));
	Opacities.Append(MoveTemp(InOther.Opacities));
	Hardnesses.Append(MoveTemp(InOther.Hardnesses));

	InOther.Empty();
}

SIZE_T FDoodleErasers::GetAllocatedSize() const
{
	return Ids.GetAllocatedSize()
		+ PrimitiveIds.GetAllocatedSize()
		+ GetStrokesAllocatedSize()
		+ BrushSizes.GetAllocatedSize()
		+ Opacities.GetAllocatedSize()
		+ Hardnesses.GetAllocatedSize();
}

void FDoodleErasers::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return;
	}

	if (Opacities.Num() != Num())
	{
		Opacities.Init(1.f, Num());
	}
	if (Hardnesses.Num() != Num())
	{
		Hardnesses.Init(1.f, Num());
	}

	EnsureValidNum();
}

bool FDoodleErasers::EnsureValidNum() const
{
	return ensureMsgf(Num() == PrimitiveIds.Num()
		&& Num() == Strokes.Num()
		&& Num() == BrushSizes.Num()
		&& Num() == Opacities.Num()
		&& Num() == Hardnesses.Num(), TEXT("Unexpected array number mismatch!"));
}

void FDoodleErasers::Empty()
{
	Ids.Empty();
	PrimitiveIds.Empty();
	EmptyStrokes();
	BrushSizes.Empty();
	Opacities.Empty();
	Hardnesses.Empty();
}

} // UE::Doodle
