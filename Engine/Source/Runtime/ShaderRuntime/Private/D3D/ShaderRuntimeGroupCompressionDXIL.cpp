// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "D3D/ShaderRuntimeGroupCompressionDXIL.h"
#include "DXBCShaderFormatHelper.h"
#include "ShaderRuntimeCommon.h"
#include "GPUReshape/DXILPhysicalBlockScan.h"
#include "GPUReshape/DXBC/DXBCPhysicalBlockScan.h"
#include "GPUReshape/LLVM/LLVMBlockMetadata.h"
#include <list>

/**
 * Whole Bit-Code Compression
 *
 *  The basic idea is to find a set of generalizable patterns that minimize
 *  general bit-code widths for a module's bit-code stream. Then, to re-encode
 *  the module against the findings.
 *
 *  On select compute rasterization shaders it can save up to 30% of the
 *  function blocks serialized size. Comparative histograms:
 *
 *         Without (210'628b)              With (146'465b)
 *    ---------------------------    ---------------------------        
 * 	  # Bits  %% Abv  Record Kind    # Bits  %% Abv  Record Kind        
 * 	   39778  100.00  INST_BINOP      35045   93.13  INST_BINOP         
 * 	  104486          INST_CALL       69290  100.00  INST_CALL          
 * 	   45824          INST_PHI        26198   64.29  INST_PHI           
 * 	    4374          INST_EV*         1228   88.67  INST_EV*     
 * 	    4736          INST_BR          3636   41.54  INST_BR            
 * 	    4970          INST_CMP2        4270   29.00  INST_CMP2          
 * 	    2070  100.00  INST_CAST        2321   39.78  INST_CAST          
 * 	    2133          INST_VSELECT     2133          INST_VSELECT       
 * 	     719  100.00  INST_LOAD         490  100.00  INST_LOAD          
 * 	    1111  100.00  INST_GEP         1415          INST_GEP           
 * 	     282          INST_STORE        282          INST_STORE         
 * 	       5 100.00   INST_RET           17          INST_RET           
 * 	      29          DECLAREBLOCKS      29          DECLAREBLOCKS      
 *
 * 	The idea is simple:
 * 	 1. Generalize through Equivalence Class Transformation (ECLAT)
 * 	    Create column/vertical masks for positional record data, then
 * 	    cross-reference as many relevant masks as possible to find relations.
 *	
 * 	 2. Select generalizations with Cost Effective Lazy Forward (CELF)
 * 	    Then, based on the discovered set of patterns we greedy allocate
 * 	    and progressively re-score the patterns based on the expected bit-wise
 * 	    savings.
 *	
 * 	 3. Last savings from Fixed / Variable Bit Rate Encodings (FVBR)
 * 	    Finally, with the chosen set of patterns, we re-summarize the records
 * 	    to determine the effective bit-widths of the non-literal data. Either
 * 	    we generalize with variable encoding of an appropriate chunk size, or,
 * 	    we allow a fixed bit-width if small enough.
 *
 * 	TODO: Fixed encoding gives some nice savings, VBR not as much. We could
 * 		  just default VBR to 6 and keep track of the bit-widths on each visit
 * 		  instead of keeping the values around.
 *
 *  TODO: Test non-function-block abbreviations. Let the greedy select handle
 *        the scoring.
 *
 * 	That said, ECLAT is somewhat allergic to iterative approaches as the lattice
 * 	is transformed on each visit. Consider rewriting with Apriori or something
 * 	similar?
 */

/** Enable debugging printing to stdout */
#define WBC_DEBUG_PRINT 0

/** Represents positional encoding for ECLAT generalizations */
struct ECLATKeyTriple
{
	bool operator==(const ECLATKeyTriple& RHS) const
	{
		return
			RecordID == RHS.RecordID &&
			Position == RHS.Position &&
			Value == RHS.Value;
	}

	friend uint32 GetTypeHash(const ECLATKeyTriple& Key)
	{
		uint64_t Key64 = 0;
		Key64 |= Key.Value % UINT32_MAX;
		Key64 |= static_cast<uint64_t>(Key.RecordID) << 32;
		Key64 |= static_cast<uint64_t>(Key.Position) << 40;
		return static_cast<uint32_t>(Key64 % UINT32_MAX);
	}

	uint32_t RecordID = 0;
	uint32_t Position = 0;
	uint64_t Value = 0;
};

using ECLATKeyVector = TArray<ECLATKeyTriple, TInlineAllocator<16>>;

struct ECLATVerticalMask
{
	void Set(uint32_t Index)
	{
		uint32_t Element = Index >> 6;
		uint32_t Bit = Index & 63;

		if (Element >= static_cast<uint32>(BitSet.Num()))
		{
			int32 Last = BitSet.Num();
			BitSet.SetNum(Element + 1);
			std::fill(BitSet.GetData() + Last, BitSet.GetData() + BitSet.Num(), 0x0ull);
		}

		BitSet[Element] |= (1ull << Bit);
	}

	bool Get(uint32_t Index) const
	{
		uint32_t Element = Index >> 6;
		uint32_t Bit = Index & 63;

		if (Element >= static_cast<uint32>(BitSet.Num()))
		{
			return false;
		}

		return BitSet[Element] & (1ull << Bit);
	}

	uint32_t PopCntSet() const
	{
		uint32_t Num = 0;
		for (uint64_t Set : BitSet)
		{
			Num += FMath::CountBits64(Set);
		}
		return Num;
	}

	ECLATVerticalMask And(const ECLATVerticalMask& RHS) const
	{
		ECLATVerticalMask Out;
		Out.BitSet.SetNum(FMath::Min(BitSet.Num(), RHS.BitSet.Num()));

		for (int32_t i = 0; i < Out.BitSet.Num(); ++i)
		{
			Out.BitSet[i] = BitSet[i] & RHS.BitSet[i];
		}

		return Out;
	}

	void OrInPlace(const ECLATVerticalMask& RHS)
	{
		if (RHS.BitSet.Num() > BitSet.Num())
		{
			int32 Last = BitSet.Num();
			BitSet.SetNum(RHS.BitSet.Num());
			std::fill(BitSet.GetData() + Last, BitSet.GetData() + BitSet.Num(), 0ull);
		}

		for (int32_t i = 0; i < RHS.BitSet.Num(); ++i)
		{
			BitSet[i] |= RHS.BitSet[i];
		}
	}

	uint32_t AndNotPopCnt(const ECLATVerticalMask& RHS) const
	{
		uint32_t Count = 0;

		for (int32_t i = 0; i < BitSet.Num(); ++i)
		{
			if (i < RHS.BitSet.Num())
			{
				Count += FMath::CountBits64(BitSet[i] & ~RHS.BitSet[i]);
			}
			else
			{
				Count += FMath::CountBits64(BitSet[i]);
			}
		}

		return Count;
	}

	void Resize(uint64_t BitCount)
	{
		BitSet.SetNumZeroed((BitCount + 63) / 64);
	}

	void Reserve(uint64_t BitCount)
	{
		BitSet.Reserve((BitCount + 63) / 64);
	}

	uint64_t Num() const
	{
		return BitSet.Num() * 64;
	}

	bool IsEmpty() const
	{
		return BitSet.IsEmpty();
	}

	TArray<uint64_t> BitSet;
};

struct ECLATColumnData
{
	/** Mask allocation prefix for positional data */
	uint32_t MaskOffsetPrefix = 0;

	/** Positional -> id map */
	TMap<ECLATKeyTriple, uint32_t> ValueToIndex;
};

struct ECLATPositionalColumnData
{
	/** Record mask */
	ECLATVerticalMask Mask;

	/** Positional info */
	ECLATKeyTriple Key;
};

struct ECLATCandidate
{
	/** Commonality mask of this candidate */
	ECLATVerticalMask Mask;

	/** All keys within this candidate, positionally sparse */
	ECLATKeyVector Keys;
};

struct ECLATData
{
	/** All discovered generalizations */
	TArray<ECLATCandidate> Candidates;

	/** The non-positional column data */
	TArray<ECLATColumnData> ColumnData;

	/** The positional column data, unique to RID/Pos/Value */
	TArray<ECLATPositionalColumnData> PositionalColumnData;
};

struct CELFItem
{
	/** Candidate we're scoring for */
	ECLATCandidate* Candidate = nullptr;

	/** Score assigned to this item */
	float Score = 0;
};

struct IntAbbrevOp
{
	operator const LLVMAbbreviationParameter&() const
	{
		return Op;
	}

	/** Actual abbreviation */
	LLVMAbbreviationParameter Op;

	/** FVBR collected values */
	TArray<uint64_t> Values;
};

struct IntRecordAbbrev
{
	/** Record abbreviated for */
	uint32_t RecordID = 0;

	/** Do we have an VBR array for dangling operands? */
	bool WithVBRArray = false;

	/** All abbreviated operands */
	TArray<IntAbbrevOp, TInlineAllocator<16>> Operands;

	/** All emitted ids */
	TMap<LLVMBlockMetadata*, uint32> MetadataEmitIDs;
};

struct IntRecordData
{
	/** All abbreviations discovered for this record */
	TArray<IntRecordAbbrev> Abbreviations;
};

struct IntData
{
	using TAbbrev = IntRecordAbbrev;

	/** All intermediate records */
	TMap<uint32_t, IntRecordData> Records;
};

/** Simple heap for CELF scoring */
struct CELFHeap
{
	void Add(const CELFItem& Item)
	{
		int32 Index = Algo::UpperBound(
			Items, Item,
			[](const CELFItem& LHS, const CELFItem& RHS)
				{
					return LHS.Score < RHS.Score;
				}
		);

		Items.Insert(Item, Index);
	}

	CELFItem PopTopScore()
	{
		auto Item = Items.Last();
		Items.Pop();
		return Item;
	}

	float TopScore() const
	{
		return Items.Last().Score;
	}

	bool IsEmpty() const
	{
		return Items.IsEmpty();
	}

	TArray<CELFItem> Items;
};

void CreateAbbreviation(
	const FShaderRuntimeGroupCompressionInfo& Info,
	const ECLATCandidate& Candidate,
	IntRecordAbbrev& Out
)
{
	// As per LLVM, just assume VBR-6 for value indices by default
	IntAbbrevOp DefaultValueOp{{LLVMAbbreviationEncoding::VBR, Info.DefaultVBRChunkSize}};

	// Create all literal ops and pad with default values where not
	for (const ECLATKeyTriple& Key : Candidate.Keys)
	{
		if (Key.Position >= static_cast<uint32>(Out.Operands.Num()))
		{
			int32 Last = Out.Operands.Num();
			Out.Operands.SetNum(Key.Position + 1);
			std::fill(Out.Operands.GetData() + Last, Out.Operands.GetData() + Out.Operands.Num(), DefaultValueOp);
		}

		Out.Operands[Key.Position] = {{LLVMAbbreviationEncoding::Literal, Key.Value}};
	}

	// "Ideally" we'd automate the VBR arrays for longer records, but,
	// for now it's simpler to just manually specify it.
	Out.RecordID = Candidate.Keys[0].RecordID;
	switch (static_cast<LLVMFunctionRecord>(Out.RecordID))
	{
		default:
		{
			break;
		}
		// TODO: To phi, or not to phi?
		//       They're an interesting case, typically speaking we don't
		//       have a lot of incoming edges unless we've got large switch
		//       statements, or opt has flattened a lot of mem ops.
		// case bitc::FunctionCodes::FUNC_CODE_INST_PHI:
		case LLVMFunctionRecord::InstCall:
		case LLVMFunctionRecord::InstCall2:
		case LLVMFunctionRecord::InstSwitch:
		{
			Out.WithVBRArray = true;
			break;
		}
	}
}

#if WBC_DEBUG_PRINT
[[maybe_unused]]
void DebugPrintAbbreviation(const IntRecordAbbrev& Abbr, bool Shorthand)
{
	fprintf(stdout, "R:%2u [ ", Abbr.RecordID);

	for (int32_t i = 0; i < Abbr.Operands.Num(); i++)
	{
		const IntAbbrevOp& Operand = Abbr.Operands[i];

		if (!Shorthand)
		{
			fprintf(stdout, "op%u=", i);
		}

		if (Shorthand)
		{
			if (Operand.Op.encoding == LLVMAbbreviationEncoding::Literal)
			{
				fprintf(stdout, "%lu ", Operand.Op.value);
			}
			else
			{
				fprintf(stdout, "- ");
			}
		}
		else
		{
			if (Operand.Op.encoding == LLVMAbbreviationEncoding::Literal)
			{
				fprintf(stdout, "L:%lu ", Operand.Op.value);
			}
			else
			{
				switch (Operand.Op.encoding)
				{
				case LLVMAbbreviationEncoding::Array:
				case LLVMAbbreviationEncoding::Char6:
				case LLVMAbbreviationEncoding::Blob:
					check(false && "Invalid encoding");
					break;
				case LLVMAbbreviationEncoding::Fixed:
					fprintf(stdout, "F:%lu ", Operand.Op.value);
					break;
				case LLVMAbbreviationEncoding::VBR:
					fprintf(stdout, "V:%lu ", Operand.Op.value);
					break;
				}
			}
		}
	}

	fprintf(stdout, "]");

	if (Abbr.WithVBRArray)
	{
		fprintf(stdout, " **");
	}
}
#endif

float CELFCost(const ECLATCandidate& Item)
{
	// Deweight complicated patterns implicitly and singular ones
	return 1.0f + 0.1f * static_cast<float>(Item.Keys.Num());
}

float CELFOccurrenceScore(const ECLATCandidate& Item)
{
	// This is per item, so, we're measuring the total estimated bit-savings
	// Let's operate on metrics instead of re-scanning things, for now at least
	const uint32_t EstVBRChunkSize = 6;
	const uint32_t EstVBRChunkCount = 2;

	return
		static_cast<float>(Item.Keys.Num()) *
		EstVBRChunkSize *
		EstVBRChunkCount;
}

float CELFScore(const ECLATCandidate& Item, uint32_t Occ)
{
	return static_cast<float>(Occ) * CELFOccurrenceScore(Item) - CELFCost(Item);
}

void ReduceECLATCandidatesByCELF(
	uint32 MaxAbbreviations,
	TArray<ECLATCandidate>& Items,
	TArray<ECLATCandidate>& Out
)
{
	CELFHeap Heap;

	// Build the initial heap and assign best-case scores
	for (ECLATCandidate& Item : Items)
	{
		CELFItem HeapItem;
		HeapItem.Candidate = &Item;
		HeapItem.Score = CELFScore(Item, Item.Mask.PopCntSet());
		Heap.Add(HeapItem);
	}

#if WBC_DEBUG_PRINT
	for (const CELFItem& HeapItem : Heap.Items)
	{
		IntRecordAbbrev Abbr;
		CreateAbbreviation(*HeapItem.Candidate, Abbr);

		fprintf(stdout, "HEAP S:%f ", HeapItem.Score);
		DebugPrintAbbreviation(Abbr, true);
		fprintf(stdout, "\n");
	}
#endif // WBC_DEBUG_PRINT

	// Coverage mask for general re-scoring when candidates are selected
	ECLATVerticalMask Coverage;
	Coverage.Resize(Items[0].Mask.Num());

	// Keep scoring until we're out or at limit
	while (static_cast<uint32>(Out.Num()) < MaxAbbreviations && !Heap.IsEmpty())
	{
		CELFItem Item = Heap.PopTopScore();

		// Re-score the abbreviation against the remaining rows
		float CoverageScore = CELFScore(
			*Item.Candidate,
			Item.Candidate->Mask.AndNotPopCnt(Coverage)
		);

		// Compare against top candidate
		if (Heap.IsEmpty() || CoverageScore >= Heap.TopScore())
		{
			// Beat the heap, select this abbreviation
			Out.Add(*Item.Candidate);

			// Mark rows as taken
			Coverage.OrInPlace(Item.Candidate->Mask);
		}
		else
		{
			// Worse, back to the heap
			Item.Score = CoverageScore;
			Heap.Add(Item);
		}
	}
}

void BuildECLATCandidatesRecurse(
	const FShaderRuntimeGroupCompressionInfo& Info, ECLATData& Data,
	TArray<ECLATPositionalColumnData>& LocalItems,
	const ECLATKeyVector& PrefixItems,
	const ECLATVerticalMask& PrefixColumnMask,
	uint32& CandidateCount
)
{
	/**
	 * Yes, this is allocation gallore, I am aware.
	 * I tried converting it to an iterative approach, but the item lattice
	 * is modified on each "recursion", so it's a bit of a mess.
	 */

	while (LocalItems.Num())
	{
		if (CandidateCount >= Info.MaxCandidatesPerRecordID)
		{
			return;
		}

		ECLATPositionalColumnData Item = LocalItems.Last();
		LocalItems.Pop();

		// Prune against minimum number of occurrences
		// TODO: Isn't this redundant with the later suffix support check?
		uint32_t Support = Item.Mask.PopCntSet();
		if (Support < Info.MinPatternRecordApplicability)
		{
			continue;
		}

		// Great, consider it a candidate
		ECLATCandidate Candidate;
		Candidate.Mask = Item.Mask;
		Candidate.Keys = PrefixItems;
		Candidate.Keys.Add(Item.Key);
		Data.Candidates.Add(Candidate);
		CandidateCount++;

		// Mark current position as occupied
		ECLATVerticalMask ColumnMask = PrefixColumnMask;
		ColumnMask.Set(Item.Key.Position);

		// Build suffix mask, i.e., the next lattice to compare with
		TArray<ECLATPositionalColumnData> Suffix;
		for (const ECLATPositionalColumnData& OtherItem : LocalItems)
		{
			if (ColumnMask.Get(OtherItem.Key.Position))
			{
				continue;
			}

			// Check commonality between the two masks
			ECLATVerticalMask CommonalityMask = Item.Mask.And(OtherItem.Mask);

			if (CommonalityMask.PopCntSet() >= Info.MinPatternRecordApplicability)
			{
				check(
					OtherItem.Key.RecordID == Item.Key.RecordID &&
					"Invalid positional encoding"
				);

				ECLATPositionalColumnData SuffixItem;
				SuffixItem.Mask = CommonalityMask;
				SuffixItem.Key = OtherItem.Key;
				Suffix.Add(SuffixItem);
			}
		}

		BuildECLATCandidatesRecurse(
			Info, Data,
			Suffix, Candidate.Keys, ColumnMask,
			CandidateCount
		);
	}
}

void BuildFVBROperandEncoding(const FShaderRuntimeGroupCompressionInfo& Info, IntAbbrevOp& Element)
{
	uint32_t MaxBitWidth = 0;

	// Summarize the bit-width of all values
	for (uint64_t Value : Element.Values)
	{
		MaxBitWidth = FMath::Max(
			MaxBitWidth,
			1 + static_cast<uint32_t>(FMath::CeilToInt32(FMath::Log2(static_cast<float>(Value))))
		);
	}

	// Represent as fixed encoding if possible
	if (MaxBitWidth <= Info.MaxFixedEncodingBitWidth)
	{
		Element.Op = LLVMAbbreviationParameter{
			LLVMAbbreviationEncoding::Fixed,
			MaxBitWidth
		};
		return;
	}

	/**
	 * Otherwise, let's try VBR, we "fake" a highest density like thing through
	 * a sliding window of sorted values.
	 */

	uint64_t WindowValueCount = static_cast<uint64_t>(FMath::CeilToInt64(
		static_cast<float>(Element.Values.Num()) *
		Info.VariableBitRateValueSelectionWindow
	));

	Element.Values.Sort();

	// Current candidate
	uint64_t OptimalWidth = UINT64_MAX;
	uint64_t OptimalBase = 0;

	// Find the smallest window range
	for (uint64_t Base = 0;
	     Base < FMath::Max<uint64>(1ul, Element.Values.Num() - WindowValueCount);
	     Base += WindowValueCount)
	{
		uint64_t Lower = Element.Values[Base];
		uint64_t Upper = Element.Values[FMath::Min<uint64>(
			Base + WindowValueCount - 1,
			Element.Values.Num() - 1
		)];

		if (Upper - Lower < OptimalWidth)
		{
			OptimalWidth = Upper - Lower;
			OptimalBase = Base;
		}
	}

	// Summarize 
	uint32_t WindowBitWidth = 0;
	for (uint64_t i = OptimalBase; i < OptimalBase + WindowValueCount; i++)
	{
		uint64_t Value = Element.Values[i];
		WindowBitWidth = FMath::Max(
			WindowBitWidth,
			1 + static_cast<uint32_t>(FMath::CeilToInt32(FMath::Log2(static_cast<float>(Value))))
		);
	}

	// Clamp the effective bit-width against sane values
	// * A chunk size of 1 includes the next-chunk bit, so irrelevant
	// * 8? Arbitrary, tune as needed
	Element.Op = LLVMAbbreviationParameter{
		LLVMAbbreviationEncoding::VBR,
		FMath::Max(2u, FMath::Min(Info.MaxFVBRChunkSize, WindowBitWidth))
	};
}

void BuildFVBRRecordEncodings(const FShaderRuntimeGroupCompressionInfo& Info, IntRecordAbbrev& Abbrev)
{
	for (IntAbbrevOp& Element : Abbrev.Operands)
	{
		if (Element.Op.encoding != LLVMAbbreviationEncoding::Literal)
		{
			BuildFVBROperandEncoding(Info, Element);
		}
	}
}

void AccumulateECLATColumnData(const LLVMBlock* Block, ECLATData& Data)
{
	for (int32_t i = 0; i < Block->records.Num(); i++)
	{
		const LLVMRecord& Record = Block->records[i];
		if (Data.ColumnData.Num() < static_cast<int32>(Record.opCount))
		{
			Data.ColumnData.SetNum(Record.opCount);
		}

		for (uint32_t OpIndex = 0; OpIndex < Record.opCount; OpIndex++)
		{
			ECLATColumnData& Column = Data.ColumnData[OpIndex];
			ECLATKeyTriple Key{Record.id, OpIndex, Record.ops[OpIndex]};

			if (!Column.ValueToIndex.Contains(Key))
			{
				Column.ValueToIndex.Add(Key, Column.ValueToIndex.Num());
			}
		}
	}
}

void FinalizeECLATColumns(ECLATData& Data, uint32_t TotalRecords)
{
	uint32_t Prefix = 0;
	for (ECLATColumnData& Column : Data.ColumnData)
	{
		Column.MaskOffsetPrefix = Prefix;
		Prefix += Column.ValueToIndex.Num();
	}
	
	Data.PositionalColumnData.SetNum(Prefix);
	
	// Preallocate masks
	for (ECLATPositionalColumnData& PosData : Data.PositionalColumnData)
	{
		PosData.Mask.Reserve(TotalRecords);
	}
}

void PopulateECLATMasks(const LLVMBlock* Block, ECLATData& Data, uint32_t& GlobalIndex)
{
	for (int32_t i = 0; i < Block->records.Num(); i++)
	{
		const LLVMRecord& Record = Block->records[i];
		for (uint32_t OpIndex = 0; OpIndex < Record.opCount; OpIndex++)
		{
			ECLATColumnData& Column = Data.ColumnData[OpIndex];
			ECLATKeyTriple Key{Record.id, OpIndex, Record.ops[OpIndex]};
			uint32_t MaskIndex = Column.MaskOffsetPrefix + Column.ValueToIndex[Key];
			ECLATPositionalColumnData& PosData = Data.PositionalColumnData[MaskIndex];
			if (PosData.Mask.IsEmpty())
			{
				PosData.Key = Key;
			}
			PosData.Mask.Set(GlobalIndex);
		}
		GlobalIndex++;
	}
}

bool FinalizeECLATCandidates(const FShaderRuntimeGroupCompressionInfo& Info, ECLATData& Data)
{
	TMap<uint32_t, TArray<ECLATPositionalColumnData>> ItemsByRecordID;
	for (ECLATPositionalColumnData& Item : Data.PositionalColumnData)
	{
		// Pre-filter: skip items that can never meet threshold
		if (Item.Mask.PopCntSet() < Info.MinPatternRecordApplicability)
		{
			continue;
		}

		ItemsByRecordID.FindOrAdd(Item.Key.RecordID).Add(MoveTemp(Item));
	}

	for (auto& [RecordID, Items] : ItemsByRecordID)
	{
		uint32 CandidateCount = 0;
		BuildECLATCandidatesRecurse(Info, Data, Items, {}, {}, CandidateCount);
	}

	return !Data.Candidates.IsEmpty();
}

/** Select the best performing abbreviations */
void ReduceAbbreviationsCELF(
	const FShaderRuntimeGroupCompressionInfo& Info,
	uint32 MaxAbbreviations,
	ECLATData& ECLAT,
	IntData& CELF
)
{
	TArray<ECLATCandidate> SelectedCandidates;
	ReduceECLATCandidatesByCELF(MaxAbbreviations, ECLAT.Candidates, SelectedCandidates);
	// Keep track of them
	for (const ECLATCandidate& Candidate : SelectedCandidates)
	{
		IntRecordAbbrev Abbr;
		CreateAbbreviation(Info, Candidate, Abbr);

#if WBC_DEBUG_PRINT
		fprintf(stdout, "ABBR ");
		DebugPrintAbbreviation(Abbr, true);
		fprintf(stdout, "\n");
#endif // WBC_DEBUG_PRINT

		IntRecordData& Bucket = CELF.Records.FindOrAdd(Abbr.RecordID);
		Bucket.Abbreviations.Add(Abbr);
	}
}

IntRecordAbbrev* FindRecordAbbreviation(IntData& Result, const LLVMRecord& Record)
{
	// Try to find a relevant entry
	auto Bucket = Result.Records.Find(Record.id);
	if (!Bucket)
	{
		return nullptr;
	}

	// Just naively select the first matching
	for (auto& Abbr : Bucket->Abbreviations)
	{
		bool Match = true;

		// If arrayed, we can accomodate for more
		if (Abbr.WithVBRArray)
		{
			if (Record.opCount < static_cast<uint32>(Abbr.Operands.Num()))
			{
				continue;
			}
		}
		else
		{
			if (Record.opCount != Abbr.Operands.Num())
			{
				continue;
			}
		}

		// Validate all operands
		for (uint64_t OpIndex = 0; OpIndex < Abbr.Operands.Num(); OpIndex++)
		{
			const IntAbbrevOp& AbbrOp = Abbr.Operands[OpIndex];
			if (AbbrOp.Op.encoding == LLVMAbbreviationEncoding::Literal)
			{
				if (AbbrOp.Op.value != Record.ops[OpIndex])
				{
					Match = false;
					break;
				}
			}
			else if (AbbrOp.Op.encoding == LLVMAbbreviationEncoding::Fixed)
			{
				// Fixed encoding must fit the value within bit width
				uint64_t MaxValue = (1ull << AbbrOp.Op.value) - 1;
				if (Record.ops[OpIndex] > MaxValue)
				{
					Match = false;
					break;
				}
			}
		}

		// Match?
		if (Match)
		{
			return &Abbr;
		}
	}

	return nullptr;
}

/** Build all fixed and variable bit rate encodings */
void BuildFVBREncodings(
	const FShaderRuntimeGroupCompressionInfo& Info,
	const LLVMBlock* Block,
	IntData& Int
)
{
	// Revisit the module and record all relevant values
	// TODO: As with the comments above, fixed encoding might be enough
	for (int32_t i = 0; i < Block->records.Num(); i++)
	{
		const LLVMRecord& Record = Block->records[i];

		// Best match, same logic as actual writing
		IntRecordAbbrev* Abbr = FindRecordAbbreviation(
			Int,
			Record
		);

		if (!Abbr)
			continue;

		// Keep track of non literal values
		for (int32_t OpIndex = 0; OpIndex < Abbr->Operands.Num(); OpIndex++)
		{
			IntAbbrevOp& AbbrOp = Abbr->Operands[OpIndex];
			if (AbbrOp.Op.encoding != LLVMAbbreviationEncoding::Literal)
			{
				AbbrOp.Values.Add(Record.ops[OpIndex]);
			}
		}
	}

	for (auto&& [_, Bucket] : Int.Records)
	{
		for (IntRecordAbbrev& Abbr : Bucket.Abbreviations)
		{
			BuildFVBRRecordEncodings(Info, Abbr);

#if WBC_DEBUG_PRINT
			fprintf(stdout, "FVBR ");
			DebugPrintAbbreviation(Abbr, false);
			fprintf(stdout, "\n");
#endif // WBC_DEBUG_PRINT
		}
	}
}

static void AssignAbbreviations(const FShaderRuntimeGroupCompressionInfo& Info, LLVMBlock* Block, IntData& Int)
{
	for (LLVMRecord& Record : Block->records)
	{
		// Find the best fit abbreviation	
		IntRecordAbbrev* Abbrev = FindRecordAbbreviation(Int, Record);
		if (!Abbrev)
		{
			continue;
		}

		// Set as metadata abbreviation
		Record.abbreviation.type = LLVMRecordAbbreviationType::BlockMetadata;
		Record.abbreviation.abbreviationId = Abbrev->MetadataEmitIDs.FindChecked(Block->metadata);
	}
}

struct FRuntimeGroupCompressionShaderData
{
	FRuntimeGroupCompressionShaderData()
		: DXBCScan(FMemStack::Get())
		, Scan(FMemStack::Get())
	{
	}

	/**  *All chunks of the shader code */
	FShaderFormatChunksDXBC Chunks;

	/** DXBC-container scanner */
	DXBCPhysicalBlockScan DXBCScan;

	/** DXIL-block scanner */
	DXILPhysicalBlockScan Scan;
	
	/** All relevant blocks within this shader */
	TArray<LLVMBlock*, TMemStackAllocator<>> FunctionBlocks;
};

bool FShaderRuntimeGroupCompressionDXIL::CompressInPlace(FShaderRuntimeGroup& Group, const FShaderRuntimeGroupCompressionInfo& Info)
{
	FMemMark Mark(FMemStack::Get());
	std::list<FRuntimeGroupCompressionShaderData> Shaders;

	// Parse all inbound shaders
	for (const FShaderRuntimeGroupEntry& Entry : Group.Entries)
	{
		FRuntimeGroupCompressionShaderData& Shader = Shaders.emplace_back();

		// Extract all relevant chunks
		DecomposeShaderChunksDXBC(*Entry.ByteCode, Entry.Frequency, Shader.Chunks);

		// Scan the DXBC-container
		if (!Shader.DXBCScan.Scan(Shader.Chunks.ShaderChunk.GetData(), Shader.Chunks.ShaderChunk.Num()))
		{
			UE_LOG(LogShaderRuntime, Error, TEXT("Failed to compress, malformed DXBC chunks"));
			return false;
		}

		// Must have a DXIL block
		DXBCPhysicalBlock* DXILBlock = Shader.DXBCScan.GetPhysicalBlock(DXBCPhysicalBlockType::DXIL);
		if (!DXILBlock)
		{
			UE_LOG(LogShaderRuntime, Error, TEXT("Failed to compress, no DXIL block"));
			return false;
		}

		// Scan the DXIL module from the container
		Shader.Scan.SetRecordByteAlignment(Info.bSourceByteAlignedRecords);
		if (!Shader.Scan.Scan(DXILBlock->ptr, DXILBlock->length))
		{
			UE_LOG(LogShaderRuntime, Error, TEXT("Failed to compress, malformed LLVM module"));
			return false;
		}

		LLVMBlock& Root = Shader.Scan.GetRoot();
		
		// Add all function blocks
		for (LLVMBlock* Block : Root.blocks)
		{
			if (Block->Is(LLVMReservedBlock::Function))
			{
				Shader.FunctionBlocks.Add(Block);
			}
		}
	}

	// ECLAT container, stores positional masks and related
	ECLATData ECLAT;

	// The total number of used abbreviations within the modules
	uint32 MaxUsedAbbreviations = 0;

	// Total record count
	uint32 TotalRecords = 0;

	// Accumulate columns
	for (FRuntimeGroupCompressionShaderData& Shader : Shaders)
	{
		for (LLVMBlock* Block : Shader.FunctionBlocks)
		{
			MaxUsedAbbreviations = FMath::Max<uint32>(MaxUsedAbbreviations, Block->abbreviations.Num());

			TotalRecords += Block->records.Num();

			AccumulateECLATColumnData(Block, ECLAT);
		}
	}

	// Prefix allocation
	FinalizeECLATColumns(ECLAT, TotalRecords);

	// Populate all masks
	uint32_t GlobalIndex = 0;
	for (FRuntimeGroupCompressionShaderData& Shader : Shaders)
	{
		for (LLVMBlock* Block : Shader.FunctionBlocks)
		{
			PopulateECLATMasks(Block, ECLAT, GlobalIndex);
		}
	}

	// Build all candidates
	if (!FinalizeECLATCandidates(Info, ECLAT))
	{
		UE_LOG(LogShaderRuntime, Verbose, TEXT("No ECLAT candidates found"));
		return false;
	}

	// Standard LLVM3.7 abbr-id length is 4, pad it to accomodate
	uint32 WBCFunctionRecordCodeLength = 5;

	// Max number of abbreviations we can handle
	uint32_t WBCMaxAbbreviations = (1u << WBCFunctionRecordCodeLength) - MaxUsedAbbreviations - 1;

	// TODO: HACK, REMOVE
	WBCMaxAbbreviations = 12;

	// Select the most valuable ones
	IntData Int;
	ReduceAbbreviationsCELF(Info, WBCMaxAbbreviations, ECLAT, Int);

	// Fine tune the fixed or variable bit ranges
	if (Info.FineTuneFVBR)
	{
		for (FRuntimeGroupCompressionShaderData& Shader : Shaders)
		{
			for (LLVMBlock* Block : Shader.FunctionBlocks)
			{
				BuildFVBREncodings(Info, Block, Int);
			}
		}
	}

	// We emit once per metadata
	TSet<LLVMBlockMetadata*> MetadataSet;

	for (FRuntimeGroupCompressionShaderData& Shader : Shaders)
	{
		for (LLVMBlock* Block : Shader.FunctionBlocks)
		{
			Block->abbreviationSize = WBCFunctionRecordCodeLength;

			// Populate all abbreviations from the discovered set
			if (!MetadataSet.Contains(Block->metadata))
			{
				for (auto&& [RecordID, Record] : Int.Records)
				{
					for (IntRecordAbbrev& AbbrInfo : Record.Abbreviations)
					{
						LLVMAbbreviation Abbrev;

						Abbrev.parameters.Add(LLVMAbbreviationParameter{
							LLVMAbbreviationEncoding::Literal,
							RecordID
						});

						for (const IntAbbrevOp& AbbrOp : AbbrInfo.Operands)
						{
							Abbrev.parameters.Add(AbbrOp.Op);
						}

						if (AbbrInfo.WithVBRArray)
						{
							Abbrev.parameters.Add(LLVMAbbreviationParameter{
								LLVMAbbreviationEncoding::Array,
							});

							Abbrev.parameters.Add(LLVMAbbreviationParameter{
								LLVMAbbreviationEncoding::VBR,
								Info.VBRArrayChunkSize
							});
						}

						// Add abbreviation
						int32 Index = Block->metadata->abbreviations.Add(Abbrev);
						Block->metadata->elements.Add(LLVMBlockElement(LLVMBlockElementType::Abbreviation, Index));
						AbbrInfo.MetadataEmitIDs.Add(Block->metadata, Index);
					}
				}

				MetadataSet.Add(Block->metadata);
			}

			// Assign abbreviations to functions
			AssignAbbreviations(Info, Block, Int);
		}
	}

	// Iterators
	auto GroupIt  = Group.Entries.begin();
	auto ShaderIt = Shaders.begin();

	// Write back each compressed entry
	while (GroupIt != Group.Entries.end())
	{
		FShaderRuntimeGroupEntry& Entry = *(GroupIt++);
		FRuntimeGroupCompressionShaderData& Shader = *(ShaderIt++);

		// Must have a DXIL block
		DXBCPhysicalBlock* DXILBlock = Shader.DXBCScan.GetPhysicalBlock(DXBCPhysicalBlockType::DXIL);
		if (!DXILBlock)
		{
			UE_LOG(LogShaderRuntime, Error, TEXT("Failed to compress, no DXIL block"));
			return false;
		}

		// Stitch the DXIL back into the DXIL block
		Shader.Scan.SetRecordByteAlignment(Info.bDestByteAlignedRecords);
		Shader.Scan.Stitch(DXILBlock->stream);

		// Stitch the DXBC-container
		DXStream Stream;
		if (!Shader.DXBCScan.Stitch(Stream, true))
		{
			UE_LOG(LogShaderRuntime, Error, TEXT("Failed to compress, malformed DXBC container"));
			return false;
		}

		Entry.ByteCode->Empty();

		// Re-compose the shader chunks
		// TODO: I wonder if we can somehow stitch in place?
		Shader.Chunks.ShaderChunk = TConstArrayView<uint8>(Stream.GetData(), Stream.GetByteSize());
		ComposeShaderChunksDXBC(Shader.Chunks, Entry.Frequency, *Entry.ByteCode);
	}

	return true;
}
