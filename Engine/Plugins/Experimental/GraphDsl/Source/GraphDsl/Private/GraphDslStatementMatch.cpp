// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslStatementMatch.h"

#include "Containers/UnrealString.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Tuple.h"

namespace UE::GraphDsl
{
	namespace
	{
		// Larger alignment tables are refused instead of allocated; the caller rebuilds the entry.
		constexpr int64 MaxAlignmentCells = int64(1) << 22;

		// Statements pair as Changed only under equal keys. An empty key never pairs.
		FString IdentityKey(const FDslForm& Form)
		{
			if (Form.Kind != EDslFormKind::List || Form.Items.IsEmpty() || Form.Items[0].Kind != EDslFormKind::Symbol)
			{
				return FString();
			}
			const FDslForm& Head = Form.Items[0];
			if (IsSymbolNamed(Head, TEXT("bind")) && Form.Items.Num() >= 2 && Form.Items[1].Kind == EDslFormKind::Symbol)
			{
				return FString::Printf(TEXT("bind\x1f%s"), *Form.Items[1].StringValue);
			}
			return Head.StringValue;
		}

		int32 AtomWeight(const FDslForm& Form)
		{
			if (!IsListLike(Form))
			{
				return 1;
			}
			int32 Weight = 0;
			for (const FDslForm& Item : Form.Items)
			{
				Weight += AtomWeight(Item);
			}
			return FMath::Max(Weight, 1);
		}

		// Counts the atoms two forms share position by position, descending into differing lists.
		int32 Similarity(const FDslForm& A, const FDslForm& B)
		{
			if (A.Equals(B))
			{
				return AtomWeight(A);
			}
			if (A.Kind != B.Kind || !IsListLike(A))
			{
				return 0;
			}
			int32 Score = 0;
			const int32 Count = FMath::Min(A.Items.Num(), B.Items.Num());
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Score += Similarity(A.Items[Index], B.Items[Index]);
			}
			return Score;
		}

		struct FAlignInput
		{
			TArray<FDslForm> Base;
			TArray<FDslForm> Desired;
			TArray<FString> BaseKeys;
			TArray<FString> DesiredKeys;
		};

		/** Pairs same-identity statements inside one gap between Unchanged anchors. A gap whose identity
		 * sequences agree pairs position by position (in-place edits); otherwise each pair must be the
		 * unique closest candidate in both directions. Returns false when that is undecidable. */
		bool ClaimGap(const FAlignInput& In, int32 BaseStart, int32 BaseEnd, int32 DesiredStart, int32 DesiredEnd, TArray<TPair<int32, int32>>& OutPairs)
		{
			if (BaseStart == BaseEnd || DesiredStart == DesiredEnd)
			{
				return true;
			}

			if (BaseEnd - BaseStart == DesiredEnd - DesiredStart)
			{
				bool bSameIdentities = true;
				for (int32 Offset = 0; bSameIdentities && Offset < BaseEnd - BaseStart; ++Offset)
				{
					const FString& Key = In.BaseKeys[BaseStart + Offset];
					bSameIdentities = !Key.IsEmpty() && Key.Equals(In.DesiredKeys[DesiredStart + Offset], ESearchCase::CaseSensitive);
				}
				if (bSameIdentities)
				{
					for (int32 Offset = 0; Offset < BaseEnd - BaseStart; ++Offset)
					{
						OutPairs.Emplace(BaseStart + Offset, DesiredStart + Offset);
					}
					return true;
				}
			}

			int32 NextDesired = DesiredStart;
			for (int32 BaseIndex = BaseStart; BaseIndex < BaseEnd; ++BaseIndex)
			{
				const FString& Key = In.BaseKeys[BaseIndex];
				if (Key.IsEmpty())
				{
					continue;
				}
				int32 Best = INDEX_NONE;
				int32 BestScore = -1;
				bool bTie = false;
				for (int32 DesiredIndex = NextDesired; DesiredIndex < DesiredEnd; ++DesiredIndex)
				{
					if (!Key.Equals(In.DesiredKeys[DesiredIndex], ESearchCase::CaseSensitive))
					{
						continue;
					}
					const int32 Score = Similarity(In.Base[BaseIndex], In.Desired[DesiredIndex]);
					if (Score > BestScore)
					{
						Best = DesiredIndex;
						BestScore = Score;
						bTie = false;
					}
					else if (Score == BestScore)
					{
						bTie = true;
					}
				}
				if (Best == INDEX_NONE)
				{
					continue;
				}
				if (bTie)
				{
					return false;
				}
				// A later baseline statement at least as close to Best could equally be the edited one.
				for (int32 Rival = BaseIndex + 1; Rival < BaseEnd; ++Rival)
				{
					if (Key.Equals(In.BaseKeys[Rival], ESearchCase::CaseSensitive)
						&& Similarity(In.Base[Rival], In.Desired[Best]) >= BestScore)
					{
						return false;
					}
				}
				OutPairs.Emplace(BaseIndex, Best);
				NextDesired = Best + 1;
			}
			return true;
		}

		void EmitGap(const TArray<TPair<int32, int32>>& Pairs, int32 BaseStart, int32 BaseEnd, int32 DesiredStart, int32 DesiredEnd, TArray<FStatementMatch>& Out)
		{
			int32 BaseIndex = BaseStart;
			int32 DesiredIndex = DesiredStart;
			auto EmitUntil = [&Out, &BaseIndex, &DesiredIndex](int32 BaseStop, int32 DesiredStop)
			{
				for (; BaseIndex < BaseStop; ++BaseIndex)
				{
					Out.Add({ EStatementMatchKind::Removed, BaseIndex, INDEX_NONE });
				}
				for (; DesiredIndex < DesiredStop; ++DesiredIndex)
				{
					Out.Add({ EStatementMatchKind::Added, INDEX_NONE, DesiredIndex });
				}
			};
			for (const TPair<int32, int32>& Pair : Pairs)
			{
				EmitUntil(Pair.Key, Pair.Value);
				Out.Add({ EStatementMatchKind::Changed, Pair.Key, Pair.Value });
				++BaseIndex;
				++DesiredIndex;
			}
			EmitUntil(BaseEnd, DesiredEnd);
		}
	}

	TArray<FStatementMatch> AlignStatements(TConstArrayView<FDslForm> Baseline, TConstArrayView<FDslForm> Desired)
	{
		TArray<FStatementMatch> Out;
		if (Baseline.IsEmpty() && Desired.IsEmpty())
		{
			return Out;
		}

		// Comments, source positions and node IDs are already outside FDslForm::Equals.
		FAlignInput In;
		In.Base = TArray<FDslForm>(Baseline.GetData(), Baseline.Num());
		In.Desired = TArray<FDslForm>(Desired.GetData(), Desired.Num());
		RemoveMetaKeywordPairs(In.Base, Meta::PosToken);
		RemoveMetaKeywordPairs(In.Desired, Meta::PosToken);
		for (const FDslForm& Form : In.Base)
		{
			In.BaseKeys.Add(IdentityKey(Form));
		}
		for (const FDslForm& Form : In.Desired)
		{
			In.DesiredKeys.Add(IdentityKey(Form));
		}

		const int32 NumBase = In.Base.Num();
		const int32 NumDesired = In.Desired.Num();
		const int32 Shorter = FMath::Min(NumBase, NumDesired);
		int32 Prefix = 0;
		while (Prefix < Shorter && In.Base[Prefix].Equals(In.Desired[Prefix]))
		{
			++Prefix;
		}
		int32 Suffix = 0;
		while (Suffix < Shorter - Prefix && In.Base[NumBase - 1 - Suffix].Equals(In.Desired[NumDesired - 1 - Suffix]))
		{
			++Suffix;
		}

		// Table[Row * Stride + Col] is the LCS length of the middle sections' suffixes from (Row, Col).
		const int32 Rows = NumBase - Prefix - Suffix;
		const int32 Cols = NumDesired - Prefix - Suffix;
		const int32 Stride = Cols + 1;
		if ((int64(Rows) + 1) * int64(Stride) > MaxAlignmentCells)
		{
			return Out;
		}
		TArray<bool> Equal;
		Equal.SetNumZeroed(Rows * Cols);
		TArray<int32> Table;
		Table.SetNumZeroed((Rows + 1) * Stride);
		for (int32 Row = Rows - 1; Row >= 0; --Row)
		{
			for (int32 Col = Cols - 1; Col >= 0; --Col)
			{
				const bool bEqual = In.Base[Prefix + Row].Equals(In.Desired[Prefix + Col]);
				Equal[Row * Cols + Col] = bEqual;
				Table[Row * Stride + Col] = bEqual
					? Table[(Row + 1) * Stride + Col + 1] + 1
					: FMath::Max(Table[(Row + 1) * Stride + Col], Table[Row * Stride + Col + 1]);
			}
		}

		TArray<TPair<int32, int32>> Anchors;
		for (int32 Index = 0; Index < Prefix; ++Index)
		{
			Anchors.Emplace(Index, Index);
		}
		for (int32 Row = 0, Col = 0; Row < Rows && Col < Cols;)
		{
			if (Equal[Row * Cols + Col])
			{
				Anchors.Emplace(Prefix + Row, Prefix + Col);
				++Row;
				++Col;
			}
			else if (Table[(Row + 1) * Stride + Col] >= Table[Row * Stride + Col + 1])
			{
				++Row;
			}
			else
			{
				++Col;
			}
		}
		for (int32 Index = Suffix; Index > 0; --Index)
		{
			Anchors.Emplace(NumBase - Index, NumDesired - Index);
		}
		Anchors.Emplace(NumBase, NumDesired); // sentinel closing the last gap

		int32 BaseStart = 0;
		int32 DesiredStart = 0;
		for (const TPair<int32, int32>& Anchor : Anchors)
		{
			TArray<TPair<int32, int32>> Pairs;
			if (!ClaimGap(In, BaseStart, Anchor.Key, DesiredStart, Anchor.Value, Pairs))
			{
				Out.Reset();
				return Out;
			}
			EmitGap(Pairs, BaseStart, Anchor.Key, DesiredStart, Anchor.Value, Out);
			if (Anchor.Key < NumBase)
			{
				Out.Add({ EStatementMatchKind::Unchanged, Anchor.Key, Anchor.Value });
			}
			BaseStart = Anchor.Key + 1;
			DesiredStart = Anchor.Value + 1;
		}
		return Out;
	}
}
