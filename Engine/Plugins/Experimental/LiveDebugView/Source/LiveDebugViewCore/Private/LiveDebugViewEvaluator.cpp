// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewEvaluator.h"

#include "Components/ActorComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "UObject/UObjectHash.h"

namespace UE::LiveDebugView
{

namespace Private
{

constexpr int32 MaxShapesPerView = 2000;

/** Values of lets already evaluated for one row; shared by every column, shape param and template of that row. */
using FLetValues = FNamedValueCache;

/** The exact decimal text FValue holds for an integer too large for a double, or nullptr for any other value. */
const FString* TryGetLargeIntegerText(const FValue& Value)
{
	// 2^53 has 16 digits, so shorter digit strings are ordinary text; a leading zero is never FValue's own output.
	constexpr int32 MinLargeIntegerDigits = 16;
	const FString* Text = Value.TryGetString();
	if (Text == nullptr)
	{
		return nullptr;
	}
	const int32 FirstDigit = Text->StartsWith(TEXT("-")) ? 1 : 0;
	if (Text->Len() - FirstDigit < MinLargeIntegerDigits || (*Text)[FirstDigit] == TEXT('0'))
	{
		return nullptr;
	}
	for (int32 Index = FirstDigit; Index < Text->Len(); ++Index)
	{
		if (!FChar::IsDigit((*Text)[Index]))
		{
			return nullptr;
		}
	}
	return Text;
}

/** Orders two large integer texts exactly: by sign, then digit count, then digits. */
int32 CompareLargeIntegerText(const FString& Left, const FString& Right)
{
	const bool bLeftNegative = Left.StartsWith(TEXT("-"));
	const bool bRightNegative = Right.StartsWith(TEXT("-"));
	if (bLeftNegative != bRightNegative)
	{
		return bLeftNegative ? -1 : 1;
	}
	const int32 Magnitude = Left.Len() != Right.Len() ? (Left.Len() < Right.Len() ? -1 : 1) : FMath::Sign(FCString::Strcmp(*Left, *Right));
	return bLeftNegative ? -Magnitude : Magnitude;
}

/** Nulls and NaNs sort last regardless of direction. */
bool RowLess(const FValue& Left, const FValue& Right, bool bDescending)
{
	// A strict total order for mixed columns: numbers, then text, then nulls. Direction only applies within a group.
	// Large integer texts are numbers, ordered by their nearest double and then exactly.
	const FString* LeftInteger = TryGetLargeIntegerText(Left);
	const FString* RightInteger = TryGetLargeIntegerText(Right);
	double LeftNumber = LeftInteger != nullptr ? FCString::Atod(**LeftInteger) : 0.0;
	double RightNumber = RightInteger != nullptr ? FCString::Atod(**RightInteger) : 0.0;
	const bool bLeftNumber = LeftInteger != nullptr || Left.TryGetNumber(LeftNumber);
	const bool bRightNumber = RightInteger != nullptr || Right.TryGetNumber(RightNumber);
	const int32 LeftGroup = (Left.IsNull() || (bLeftNumber && FMath::IsNaN(LeftNumber))) ? 2 : (bLeftNumber ? 0 : 1);
	const int32 RightGroup = (Right.IsNull() || (bRightNumber && FMath::IsNaN(RightNumber))) ? 2 : (bRightNumber ? 0 : 1);
	if (LeftGroup != RightGroup)
	{
		return LeftGroup < RightGroup;
	}

	int32 Comparison = 0;
	if (LeftGroup == 0)
	{
		Comparison = LeftNumber < RightNumber ? -1 : (LeftNumber > RightNumber ? 1 : 0);
		if (Comparison == 0 && (LeftInteger != nullptr || RightInteger != nullptr))
		{
			Comparison = LeftInteger == nullptr ? -1 : (RightInteger == nullptr ? 1 : CompareLargeIntegerText(*LeftInteger, *RightInteger));
		}
	}
	else if (LeftGroup == 1)
	{
		Comparison = Left.ToDisplayString().Compare(Right.ToDisplayString(), ESearchCase::IgnoreCase);
	}
	return bDescending ? Comparison > 0 : Comparison < 0;
}

struct FCandidateRow
{
	UObject* Object = nullptr;
	TArray<FValue> Values;
	FLetValues LetValues;
};

void EvaluateColumn(const FColumnSpec& Column, FCandidateRow& Row, const FEvalContext& Context, FValue& OutValue, FViewResult& OutResult)
{
	FEvalContext RowContext = Context;
	RowContext.Self = Row.Object;
	RowContext.NamedValues = &Row.LetValues;
	FString Error;
	OutValue = Column.Expression.Evaluate(RowContext, Error).Detach();
	if (!Error.IsEmpty())
	{
		OutResult.AddUniqueError(FString::Printf(TEXT("column '%s'"), *Column.Name), Error);
	}
}

/** EvaluateDataset, also returning each row's let values for the view stage to reuse. */
void EvaluateDatasetRows(const FDatasetSpec& Dataset, UWorld& World, UObject* Viewer, FViewResult& OutResult, TArray<FLetValues>& OutLetValues)
{
	FEvalContext Context;
	Context.World = &World;
	Context.Viewer = Viewer;
	Context.Time = World.GetTimeSeconds();

	for (const FColumnSpec& Column : Dataset.Columns)
	{
		OutResult.Columns.Add(Column.Name);
	}

	FSelection Selection = SelectObjects(Dataset.Select, Context, OutResult);
	OutResult.CandidateCount = Selection.CandidateCount;
	OutResult.bTruncated = Selection.bTruncated;

	TArray<FCandidateRow> Rows;
	Rows.SetNum(Selection.Objects.Num());
	for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
	{
		Rows[RowIndex].Object = Selection.Objects[RowIndex];
		Rows[RowIndex].LetValues = MoveTemp(Selection.LetValues[RowIndex]);
		Rows[RowIndex].Values.SetNum(Dataset.Columns.Num());
	}

	const int32 SortIndex = Dataset.SortColumn.IsEmpty() ? INDEX_NONE
		: Dataset.Columns.IndexOfByPredicate([&Dataset](const FColumnSpec& Column) { return Column.Name == Dataset.SortColumn; });
	if (SortIndex != INDEX_NONE)
	{
		// select.max keeps the first candidates found, not the best by the sort, unless near ordered them first.
		if (Selection.bTruncated && !Dataset.Select.Near.Location.IsValid())
		{
			OutResult.AddUniqueError(TEXT("sort"), FString::Printf(TEXT("sorted over %d of %d candidates; raise select.max or add near/where"),
				Selection.Objects.Num(), Selection.CandidateCount));
		}

		// Only the sort column is needed to pick the rows that survive the limit.
		for (FCandidateRow& Row : Rows)
		{
			EvaluateColumn(Dataset.Columns[SortIndex], Row, Context, Row.Values[SortIndex], OutResult);
		}
		const bool bDescending = Dataset.bSortDescending;
		Rows.StableSort([SortIndex, bDescending](const FCandidateRow& Left, const FCandidateRow& Right)
		{
			return RowLess(Left.Values[SortIndex], Right.Values[SortIndex], bDescending);
		});
	}

	if (Rows.Num() > Dataset.Limit)
	{
		Rows.SetNum(Dataset.Limit);
		OutResult.bTruncated = true;
	}

	OutResult.Rows.Reserve(Rows.Num());
	OutLetValues.Reserve(Rows.Num());
	for (FCandidateRow& Row : Rows)
	{
		for (int32 ColumnIndex = 0; ColumnIndex < Dataset.Columns.Num(); ++ColumnIndex)
		{
			if (ColumnIndex != SortIndex)
			{
				EvaluateColumn(Dataset.Columns[ColumnIndex], Row, Context, Row.Values[ColumnIndex], OutResult);
			}
		}
		FRow& OutRow = OutResult.Rows.AddDefaulted_GetRef();
		OutRow.Object = Row.Object;
		OutRow.Values = MoveTemp(Row.Values);
		OutLetValues.Add(MoveTemp(Row.LetValues));
	}
}

} // namespace Private

FSelection SelectObjects(const FSelectSpec& Select, const FEvalContext& Context, FViewResult& OutErrors)
{
	FSelection Selection;

	struct FCandidate
	{
		UObject* Object = nullptr;
		double DistanceSquared = 0.0;
		FNamedValueCache LetValues;
	};
	TArray<FCandidate> Candidates;

	if (Select.bViewerOnly)
	{
		if (Context.Viewer != nullptr)
		{
			Candidates.Add({ Context.Viewer });
		}
	}
	else
	{
		UClass* Class = Select.CachedClass.Get();
		FString ClassError;
		if (Class == nullptr)
		{
			Class = FindClassByName(Select.ClassName, &ClassError);
			Select.CachedClass = Class;
		}
		if (Class == nullptr)
		{
			OutErrors.AddUniqueError(TEXT("select.class"), !ClassError.IsEmpty() ? ClassError : FString::Printf(TEXT("no loaded class named '%s'"), *Select.ClassName));
			return Selection;
		}

		if (Class->IsChildOf<AActor>())
		{
			for (TActorIterator<AActor> It(Context.World, Class); It; ++It)
			{
				Candidates.Add({ *It });
			}
		}
		else if (Class->IsChildOf<UActorComponent>())
		{
			// From the object hash, so cost scales with this class's components, not every actor's.
			TArray<UObject*> Components;
			GetObjectsOfClass(Class, Components, /*bIncludeDerivedClasses*/ true, RF_ClassDefaultObject | RF_ArchetypeObject, EInternalObjectFlags::Garbage);
			for (UObject* Component : Components)
			{
				if (Component->GetWorld() == Context.World)
				{
					Candidates.Add({ Component });
				}
			}
		}
		else
		{
			OutErrors.AddUniqueError(TEXT("select.class"), FString::Printf(TEXT("%s is not an actor or component class"), *Class->GetName()));
			return Selection;
		}
	}

	if (!Select.NameContains.IsEmpty())
	{
		Candidates.RemoveAll([&Select](const FCandidate& Candidate) { return !Candidate.Object->GetName().Contains(Select.NameContains, ESearchCase::CaseSensitive); });
	}

	if (Select.Near.Location.IsValid())
	{
		FEvalContext NearContext = Context;
		NearContext.Self = Context.Viewer;
		FString Error;
		FVector NearLocation;
		const bool bHasLocation = Select.Near.Location.Evaluate(NearContext, Error).TryGetLocation(NearLocation);
		if (!Error.IsEmpty() || !bHasLocation)
		{
			OutErrors.AddUniqueError(TEXT("select.near.location"), Error.IsEmpty() ? TEXT("did not produce a location (is there a viewer?)") : Error);
		}
		if (!bHasLocation)
		{
			return Selection;
		}

		const double RadiusSquared = FMath::Square(Select.Near.RadiusMeters * 100.0);
		Candidates.RemoveAll([&NearLocation, RadiusSquared](FCandidate& Candidate)
		{
			FVector Location;
			if (!FValue::MakeObject(Candidate.Object).TryGetLocation(Location))
			{
				return true;
			}
			Candidate.DistanceSquared = FVector::DistSquared(Location, NearLocation);
			return RadiusSquared > 0.0 && Candidate.DistanceSquared > RadiusSquared;
		});
		Candidates.Sort([](const FCandidate& Left, const FCandidate& Right) { return Left.DistanceSquared < Right.DistanceSquared; });
	}

	if (Select.Where.IsValid())
	{
		Candidates.RemoveAll([&Select, &Context, &OutErrors](FCandidate& Candidate)
		{
			FEvalContext RowContext = Context;
			RowContext.Self = Candidate.Object;
			RowContext.NamedValues = &Candidate.LetValues;
			FString Error;
			const bool bKeep = Select.Where.Evaluate(RowContext, Error).IsTruthy();
			if (!Error.IsEmpty())
			{
				// A failed predicate drops the row, even when its null result would negate to true.
				OutErrors.AddUniqueError(TEXT("select.where"), Error);
				return true;
			}
			return !bKeep;
		});
	}

	Selection.CandidateCount = Candidates.Num();
	if (Candidates.Num() > Select.Max)
	{
		Candidates.SetNum(Select.Max);
		Selection.bTruncated = true;
	}

	Selection.Objects.Reserve(Candidates.Num());
	Selection.LetValues.Reserve(Candidates.Num());
	for (FCandidate& Candidate : Candidates)
	{
		Selection.Objects.Add(Candidate.Object);
		Selection.LetValues.Add(MoveTemp(Candidate.LetValues));
	}
	return Selection;
}

void EvaluateDataset(const FDatasetSpec& Dataset, UWorld& World, UObject* Viewer, FViewResult& OutResult)
{
	TArray<Private::FLetValues> LetValues;
	Private::EvaluateDatasetRows(Dataset, World, Viewer, OutResult, LetValues);
}

void EvaluateView(const FDebugViewSpec& Spec, UWorld& World, UObject* Viewer, FViewResult& Result)
{
	const double StartSeconds = FPlatformTime::Seconds();

	TArray<Private::FLetValues> RowLetValues;
	Private::EvaluateDatasetRows(Spec.Dataset, World, Viewer, Result, RowLetValues);

	FEvalContext Context;
	Context.World = &World;
	Context.Viewer = Viewer;
	Context.Time = World.GetTimeSeconds();

	for (int32 ViewIndex = 0; ViewIndex < Spec.Views.Num(); ++ViewIndex)
	{
		const FViewSpec& ViewSpec = Spec.Views[ViewIndex];

		if (ViewSpec.Type == EViewType::Table)
		{
			FTableResult& Table = Result.Tables.AddDefaulted_GetRef();
			Table.Title = ViewSpec.Title.IsEmpty() ? Spec.Id : ViewSpec.Title;
			Table.Anchor = ViewSpec.Anchor;
			Table.Headers = Result.Columns;
			for (const FRow& Row : Result.Rows)
			{
				TArray<FTableCell>& Cells = Table.Cells.AddDefaulted_GetRef();
				for (int32 ColumnIndex = 0; ColumnIndex < Row.Values.Num(); ++ColumnIndex)
				{
					const FColumnSpec& Column = Spec.Dataset.Columns[ColumnIndex];
					FTableCell& Cell = Cells.AddDefaulted_GetRef();
					// Clipped here as clients draw it, so many tables of long values don't hold full copies.
					Cell.Text = ClipTableText(Row.Values[ColumnIndex].ToDisplayString(Column.Format));
					for (const FTableRuleSpec& Rule : ViewSpec.Rules)
					{
						if (Rule.Column == Column.Name && DoesRuleMatch(Rule, Row.Values[ColumnIndex]))
						{
							Cell.Color = Rule.Color;
						}
					}
				}
			}
			continue;
		}

		auto ErrorContext = [&ViewIndex, &ViewSpec]()
		{
			return FString::Printf(TEXT("views[%d] (%s)"), ViewIndex, GetViewTypeName(ViewSpec.Type));
		};

		for (int32 RowIndex = 0; RowIndex < Result.Rows.Num(); ++RowIndex)
		{
			const FRow& Row = Result.Rows[RowIndex];
			Context.Self = Row.Object.Get();
			if (Context.Self == nullptr)
			{
				continue;
			}
			// Shape params and templates reuse the row's lets and read its columns instead of evaluating them again.
			Context.NamedValues = &RowLetValues[RowIndex];
			Context.ColumnValues = &Row.Values;
			// A measure adds its line and its label together.
			const int32 ShapesThisRow = ViewSpec.Type == EViewType::Measure ? 2 : 1;
			if (Result.Shapes.Num() + ShapesThisRow > Private::MaxShapesPerView)
			{
				Result.bTruncated = true;
				Result.AddUniqueError(ErrorContext(), FString::Printf(TEXT("stopped at %d shapes"), Private::MaxShapesPerView));
				break;
			}

			FString Error;
			auto Param = [&ViewSpec, &Context, &Error](const TCHAR* Name)
			{
				const FExpression* Expression = ViewSpec.Params.Find(Name);
				return Expression != nullptr ? Expression->Evaluate(Context, Error) : FValue::MakeNull();
			};
			auto Location = [&Param, &Error](const TCHAR* Name, FVector& OutLocation)
			{
				const FValue Value = Param(Name);
				if (Value.TryGetLocation(OutLocation))
				{
					return true;
				}
				// Null (e.g. no current target) quietly skips the shape; any other value is a spec mistake.
				if (!Value.IsNull() && Error.IsEmpty())
				{
					Error = FString::Printf(TEXT("'%s' isn't a location (a vector, actor or scene component)"), Name);
				}
				return false;
			};
			auto Number = [&Param](const TCHAR* Name, double Default)
			{
				double Value = Default;
				Param(Name).TryGetNumber(Value);
				return Value;
			};

			FShape Shape;
			Shape.Thickness = ViewSpec.Thickness;
			Shape.Color = ViewSpec.Type == EViewType::Label ? FColor::White : ViewSpec.DefaultColor;
			if (ViewSpec.Params.Contains(TEXT("color")))
			{
				const FValue ColorValue = Param(TEXT("color"));
				if (!ColorValue.IsNull() && !ParseColor(ColorValue.ToDisplayString(), Shape.Color))
				{
					Result.AddUniqueError(ErrorContext(), FString::Printf(TEXT("unknown color '%s'"), *ColorValue.ToDisplayString()));
				}
			}

			switch (ViewSpec.Type)
			{
			case EViewType::Label:
				if (Location(TEXT("center"), Shape.A))
				{
					Shape.Type = EShapeType::Text;
					Shape.A.Z += Number(TEXT("offset_z"), 120.0);
					Shape.Text = ViewSpec.Text.Evaluate(Context, Error);
					Result.Shapes.Add(Shape);
				}
				break;

			case EViewType::Line:
			case EViewType::Arrow:
			case EViewType::Measure:
				if (Location(TEXT("from"), Shape.A) && Location(TEXT("to"), Shape.B))
				{
					Shape.Type = ViewSpec.Type == EViewType::Arrow ? EShapeType::Arrow : EShapeType::Line;
					Result.Shapes.Add(Shape);
					if (ViewSpec.Type == EViewType::Measure)
					{
						FShape Label = Shape;
						Label.Type = EShapeType::Text;
						Label.A = (Shape.A + Shape.B) * 0.5;
						const FString Distance = FString::Printf(TEXT("%.1f m"), FVector::Dist(Shape.A, Shape.B) / 100.0);
						Label.Text = ViewSpec.Text.IsEmpty() ? Distance : ViewSpec.Text.Evaluate(Context, Error) + TEXT(" ") + Distance;
						Result.Shapes.Add(Label);
					}
				}
				break;

			case EViewType::Sphere:
				if (Location(TEXT("center"), Shape.A))
				{
					Shape.Type = EShapeType::Sphere;
					Shape.Radius = static_cast<float>(Number(TEXT("radius"), 50.0));
					Result.Shapes.Add(Shape);
				}
				break;

			case EViewType::Cone:
				if (Location(TEXT("origin"), Shape.A) && Param(TEXT("direction")).TryGetDirection(Shape.B))
				{
					Shape.Type = EShapeType::Cone;
					Shape.Length = static_cast<float>(Number(TEXT("length"), 1000.0));
					Shape.HalfAngleDegrees = static_cast<float>(Number(TEXT("half_angle"), 45.0));
					Result.Shapes.Add(Shape);
				}
				break;

			case EViewType::Rings:
				if (Location(TEXT("center"), Shape.A))
				{
					for (const double RadiusMeters : ViewSpec.RadiiMeters)
					{
						if (Result.Shapes.Num() + 2 > Private::MaxShapesPerView)
						{
							Result.bTruncated = true;
							Result.AddUniqueError(ErrorContext(), FString::Printf(TEXT("stopped at %d shapes"), Private::MaxShapesPerView));
							break;
						}

						FShape Ring = Shape;
						Ring.Type = EShapeType::Circle;
						Ring.Radius = static_cast<float>(RadiusMeters * 100.0);
						Result.Shapes.Add(Ring);

						FShape RingLabel = Shape;
						RingLabel.Type = EShapeType::Text;
						RingLabel.A = Shape.A + FVector(Ring.Radius, 0.0, 0.0);
						RingLabel.Text = FString::Printf(TEXT("%g m"), RadiusMeters);
						Result.Shapes.Add(RingLabel);
					}
				}
				break;

			case EViewType::Capsule:
				if (Location(TEXT("center"), Shape.A))
				{
					const FValue Rotation = Param(TEXT("rotation"));
					Shape.Type = EShapeType::Capsule;
					Shape.Radius = static_cast<float>(Number(TEXT("radius"), 40.0));
					Shape.Length = static_cast<float>(Number(TEXT("half_height"), 90.0));
					const FRotator* Rotator = Rotation.TryGetRotator();
					Shape.B = Rotator != nullptr ? FVector(Rotator->Pitch, Rotator->Yaw, Rotator->Roll) : FVector::ZeroVector;
					Result.Shapes.Add(Shape);
				}
				break;

			case EViewType::Box:
				if (Location(TEXT("center"), Shape.A) && Param(TEXT("extent")).TryGetLocation(Shape.Extent))
				{
					const FValue Rotation = Param(TEXT("rotation"));
					Shape.Type = EShapeType::Box;
					const FRotator* Rotator = Rotation.TryGetRotator();
					Shape.B = Rotator != nullptr ? FVector(Rotator->Pitch, Rotator->Yaw, Rotator->Roll) : FVector::ZeroVector;
					Result.Shapes.Add(Shape);
				}
				break;

			case EViewType::Point:
				if (Location(TEXT("center"), Shape.A))
				{
					Shape.Type = EShapeType::Point;
					Shape.Radius = static_cast<float>(Number(TEXT("size"), 12.0));
					Result.Shapes.Add(Shape);
				}
				break;

			default:
				break;
			}

			if (!Error.IsEmpty())
			{
				Result.AddUniqueError(ErrorContext(), Error);
			}
		}
	}

	Result.EvaluationMs = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;
}

} // namespace UE::LiveDebugView
