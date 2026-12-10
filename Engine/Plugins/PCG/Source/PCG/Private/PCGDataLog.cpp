// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGDataLog.h"

#if !NO_LOGGING

#include "PCGCommon.h"
#include "PCGContext.h"
#include "PCGData.h"
#include "PCGElement.h"
#include "PCGGraph.h"
#include "PCGModule.h"
#include "PCGNode.h"
#include "PCGSettings.h"
#include "Compute/Elements/PCGCustomHLSL.h"
#include "Data/PCGBasePointData.h"
#include "Graph/PCGStackContext.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttribute.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Metadata/PCGMetadataAttributeTraits.h"
#include "Metadata/PCGMetadataDomain.h"

#include "Containers/Ticker.h"
#include "Misc/StringBuilder.h"
#include "UObject/StrongObjectPtr.h"

namespace PCGDataLog
{

static int32 GLogOutputData = 0;
static FAutoConsoleVariableRef CVarPCGLogOutputData(
	TEXT("pcg.GraphExecution.LogOutputData"),
	GLogOutputData,
	TEXT("Dumps PCG element output data to the log for every executed element. Useful in cooked/standalone builds where editor inspection is unavailable.\n"
		 "0: off\n"
		 "1: meta stats (data type, metadata domains, attributes, tags, pin) per output data\n"
		 "2: meta stats plus a table of element values per metadata domain (deep description)"));

static int32 GLogOutputDataMaxElements = 32;
static FAutoConsoleVariableRef CVarPCGLogOutputDataMaxElements(
	TEXT("pcg.GraphExecution.LogOutputDataMaxElements"),
	GLogOutputDataMaxElements,
	TEXT("Maximum number of element rows dumped per metadata domain when pcg.GraphExecution.LogOutputData is 2."));

static constexpr int32 MaxStringColumnWidth = 48;

// Maximum time we keep polling before giving up and logging whatever we have (e.g. an async GPU readback that never lands).
static constexpr float PollTimeoutSeconds = 30.0f;

// Pure-ASCII luminance ramp from darkest to brightest.
static const FString LuminanceRamp = TEXT(" .,:;i1tfLCG08@");

bool IsStringLike(EPCGMetadataTypes Type)
{
	return Type == EPCGMetadataTypes::String || Type == EPCGMetadataTypes::Name || Type == EPCGMetadataTypes::SoftObjectPath || Type == EPCGMetadataTypes::SoftClassPath;
}

bool IsRightAligned(EPCGMetadataTypes Type)
{
	return Type == EPCGMetadataTypes::Float || Type == EPCGMetadataTypes::Double || Type == EPCGMetadataTypes::Integer32 || Type == EPCGMetadataTypes::Integer64;
}

FString GetEntryValueAsString(const FPCGMetadataAttributeBase* Attr, PCGMetadataEntryKey EntryKey)
{
	const FPCGMetadataAttributeDesc& Desc = Attr->GetAttributeDesc();

	if (!Desc.IsSingleValue())
	{
		return TEXT("[Container]");
	}

	const uint16 TypeId = static_cast<uint16>(Desc.ValueType);
	return PCGMetadataAttribute::CallbackWithRightType(TypeId, [Attr, EntryKey](auto Dummy) -> FString
	{
		using T = std::decay_t<decltype(Dummy)>;
		if constexpr (PCG::Private::TIsBasicType<T>::Value)
		{
			return PCG::Private::MetadataTraits<T>::ToString(Attr->GetValueFromItemKey<T>(EntryKey));
		}
		else
		{
			return TEXT("[Unknown]");
		}
	});
}

FString PadRight(const FString& Str, int32 Width)
{
	return (Str.Len() >= Width) ? Str : Str + FString::ChrN(Width - Str.Len(), TEXT(' '));
}

FString PadLeft(const FString& Str, int32 Width)
{
	return (Str.Len() >= Width) ? Str : FString::ChrN(Width - Str.Len(), TEXT(' ')) + Str;
}

FString TruncateToEnd(const FString& Str, int32 MaxWidth)
{
	return (Str.Len() <= MaxWidth) ? Str : TEXT("...") + Str.Right(MaxWidth - 3);
}

FString MakeSeparatorRow(const TArray<int32>& Widths)
{
	FString Row = TEXT("+");
	for (int32 Width : Widths)
	{
		Row += FString::ChrN(Width + 2, TEXT('-'));
		Row += TEXT("+");
	}
	return Row;
}

FString MakeDataRow(const TArray<FString>& Cells, const TArray<int32>& Widths, const TArray<bool>& RightAlign)
{
	FString Row = TEXT("|");
	for (int32 Col = 0; Col < Cells.Num(); ++Col)
	{
		Row += TEXT(" ");
		Row += RightAlign[Col] ? PadLeft(Cells[Col], Widths[Col]) : PadRight(Cells[Col], Widths[Col]);
		Row += TEXT(" |");
	}
	return Row;
}

FString GetDomainDisplayName(const FPCGMetadataDomainID& DomainID)
{
	if (DomainID.DebugName != NAME_None)
	{
		return DomainID.DebugName.ToString();
	}

	switch (DomainID.Flag)
	{
	case EPCGMetadataDomainFlag::Default:  return TEXT("Default");
	case EPCGMetadataDomainFlag::Data:     return TEXT("Data");
	case EPCGMetadataDomainFlag::Elements: return TEXT("Elements");
	case EPCGMetadataDomainFlag::Custom:   return FString::Printf(TEXT("Custom(%d)"), DomainID.CustomFlag);
	case EPCGMetadataDomainFlag::Invalid:  return TEXT("Invalid");
	default:                               return TEXT("Unknown");
	}
}

FString BuildDomainTable(const FPCGMetadataDomain* Domain, const TArray<FName>& AttrNames, const TArray<EPCGMetadataTypes>& AttrTypes, int64 TotalEntries, uint32 MaxElementCount, const TCHAR* IndentString)
{
	const int32 NumAttrs = AttrNames.Num();
	const int32 NumRows = static_cast<int32>(FMath::Min<int64>(TotalEntries, static_cast<int64>(MaxElementCount)));
	const int32 NumCols = NumAttrs + 1; // Column 0 is the row index.

	// Collect attribute base pointers once.
	TArray<const FPCGMetadataAttributeBase*> Attrs;
	Attrs.SetNum(NumAttrs);
	for (int32 AttrIndex = 0; AttrIndex < NumAttrs; ++AttrIndex)
	{
		Attrs[AttrIndex] = Domain->GetConstAttribute(AttrNames[AttrIndex]);
	}

	// Cells[row][col], row 0 = header.
	TArray<TArray<FString>> Cells;
	Cells.SetNum(NumRows + 1);
	for (TArray<FString>& Row : Cells)
	{
		Row.SetNum(NumCols);
	}

	Cells[0][0] = TEXT("#");
	for (int32 AttrIndex = 0; AttrIndex < NumAttrs; ++AttrIndex)
	{
		Cells[0][AttrIndex + 1] = AttrNames[AttrIndex].ToString();
	}

	for (int32 RowIndex = 0; RowIndex < NumRows; ++RowIndex)
	{
		const PCGMetadataEntryKey EntryKey = static_cast<PCGMetadataEntryKey>(RowIndex);
		Cells[RowIndex + 1][0] = FString::FromInt(RowIndex);
		for (int32 AttrIndex = 0; AttrIndex < NumAttrs; ++AttrIndex)
		{
			Cells[RowIndex + 1][AttrIndex + 1] = Attrs[AttrIndex] ? GetEntryValueAsString(Attrs[AttrIndex], EntryKey) : TEXT("-");
		}
	}

	// Compute column widths and alignment.
	TArray<int32> Widths;
	TArray<bool> RightAlign;
	Widths.SetNum(NumCols);
	RightAlign.SetNum(NumCols);

	RightAlign[0] = true;
	Widths[0] = FMath::Max3(1, FString::FromInt(FMath::Max(0, NumRows - 1)).Len(), Cells[0][0].Len());

	for (int32 AttrIndex = 0; AttrIndex < NumAttrs; ++AttrIndex)
	{
		const int32 Col = AttrIndex + 1;
		RightAlign[Col] = IsRightAligned(AttrTypes[AttrIndex]);

		int32 MaxWidth = Cells[0][Col].Len();
		for (int32 RowIndex = 1; RowIndex <= NumRows; ++RowIndex)
		{
			MaxWidth = FMath::Max(MaxWidth, Cells[RowIndex][Col].Len());
		}

		Widths[Col] = IsStringLike(AttrTypes[AttrIndex]) ? FMath::Min(MaxWidth, MaxStringColumnWidth) : MaxWidth;
	}

	// Truncate string-like cell values that exceed their column width.
	for (int32 RowIndex = 1; RowIndex <= NumRows; ++RowIndex)
	{
		for (int32 AttrIndex = 0; AttrIndex < NumAttrs; ++AttrIndex)
		{
			const int32 Col = AttrIndex + 1;
			if (IsStringLike(AttrTypes[AttrIndex]))
			{
				Cells[RowIndex][Col] = TruncateToEnd(Cells[RowIndex][Col], Widths[Col]);
			}
		}
	}

	// Emit the table.
	const FString Sep = MakeSeparatorRow(Widths);

	FString Result;
	Result += IndentString; Result += Sep; Result += TEXT("\n");
	Result += IndentString; Result += MakeDataRow(Cells[0], Widths, RightAlign); Result += TEXT("\n");
	Result += IndentString; Result += Sep; Result += TEXT("\n");

	for (int32 RowIndex = 1; RowIndex <= NumRows; ++RowIndex)
	{
		Result += IndentString; Result += MakeDataRow(Cells[RowIndex], Widths, RightAlign); Result += TEXT("\n");
	}

	Result += IndentString; Result += Sep;

	if (TotalEntries > NumRows)
	{
		Result += FString::Printf(TEXT("\n%s... %lld more row(s) not shown (pcg.GraphExecution.LogOutputDataMaxElements=%u)"), IndentString, TotalEntries - NumRows, MaxElementCount);
	}

	return Result;
}

// Generic ASCII box-table renderer. Cells[0] is the header row, Cells[1..] are data rows. RightAlign/StringLike are per-column; string-like columns
// are capped to MaxStringColumnWidth and their data cells truncated. Each line is prefixed with IndentString.
FString BuildAsciiTable(const TArray<TArray<FString>>& InCells, const TArray<bool>& RightAlign, const TArray<bool>& StringLike, const TCHAR* IndentString)
{
	if (InCells.IsEmpty() || InCells[0].IsEmpty())
	{
		return FString();
	}

	const int32 NumCols = InCells[0].Num();
	const int32 NumTableRows = InCells.Num(); // Includes the header row.

	TArray<int32> Widths;
	Widths.Init(0, NumCols);
	for (int32 Col = 0; Col < NumCols; ++Col)
	{
		int32 MaxWidth = 1;
		for (int32 Row = 0; Row < NumTableRows; ++Row)
		{
			MaxWidth = FMath::Max(MaxWidth, InCells[Row][Col].Len());
		}
		Widths[Col] = StringLike[Col] ? FMath::Min(MaxWidth, MaxStringColumnWidth) : MaxWidth;
	}

	// Truncate over-long string-like data cells (header is left intact).
	TArray<TArray<FString>> Cells = InCells;
	for (int32 Row = 1; Row < NumTableRows; ++Row)
	{
		for (int32 Col = 0; Col < NumCols; ++Col)
		{
			if (StringLike[Col])
			{
				Cells[Row][Col] = TruncateToEnd(Cells[Row][Col], Widths[Col]);
			}
		}
	}

	const FString Sep = MakeSeparatorRow(Widths);

	FString Result;
	Result += IndentString; Result += Sep;
	Result += TEXT("\n"); Result += IndentString; Result += MakeDataRow(Cells[0], Widths, RightAlign);
	Result += TEXT("\n"); Result += IndentString; Result += Sep;

	for (int32 Row = 1; Row < NumTableRows; ++Row)
	{
		Result += TEXT("\n"); Result += IndentString; Result += MakeDataRow(Cells[Row], Widths, RightAlign);
	}

	Result += TEXT("\n"); Result += IndentString; Result += Sep;

	return Result;
}

FString BuildPointTable(const UPCGBasePointData* InPointData, uint32 InMaxElementCount, const TCHAR* IndentString)
{
	const int32 NumPoints = InPointData->GetNumPoints();
	const int32 NumRows = FMath::Min<int32>(NumPoints, static_cast<int32>(InMaxElementCount));

	// Per-point (Elements domain) attributes.
	TArray<FName> AttrNames;
	TArray<EPCGMetadataTypes> AttrTypes;
	TArray<const FPCGMetadataAttributeBase*> Attrs;

	if (const UPCGMetadata* Metadata = InPointData->ConstMetadata())
	{
		if (const FPCGMetadataDomain* Domain = Metadata->GetConstMetadataDomain(InPointData->GetDefaultMetadataDomainID()))
		{
			Domain->GetAttributes(AttrNames, AttrTypes);
			Attrs.Reserve(AttrNames.Num());
			for (const FName& Name : AttrNames)
			{
				Attrs.Add(Domain->GetConstAttribute(Name));
			}
		}
	}

	// Fixed native-property columns (index first), then attribute columns.
	static const TCHAR* PropertyHeaders[] = { TEXT("#"), TEXT("Position"), TEXT("Rotation"), TEXT("Scale"), TEXT("Density"), TEXT("BoundsMin"), TEXT("BoundsMax"), TEXT("Color"), TEXT("Steepness"), TEXT("Seed"), TEXT("MetaEntry") };
	const int32 NumPropCols = UE_ARRAY_COUNT(PropertyHeaders);
	const int32 NumCols = NumPropCols + AttrNames.Num();

	TArray<bool> RightAlign; RightAlign.Init(false, NumCols);
	TArray<bool> StringLike; StringLike.Init(false, NumCols);

	// Right-align the scalar numeric property columns: # (0), Density (4), Steepness (8), Seed (9), MetaEntry (10).
	RightAlign[0] = RightAlign[4] = RightAlign[8] = RightAlign[9] = RightAlign[10] = true;

	for (int32 AttrIndex = 0; AttrIndex < AttrNames.Num(); ++AttrIndex)
	{
		RightAlign[NumPropCols + AttrIndex] = IsRightAligned(AttrTypes[AttrIndex]);
		StringLike[NumPropCols + AttrIndex] = IsStringLike(AttrTypes[AttrIndex]);
	}

	TArray<TArray<FString>> Cells;
	Cells.SetNum(NumRows + 1);
	for (TArray<FString>& Row : Cells)
	{
		Row.SetNum(NumCols);
	}

	for (int32 Col = 0; Col < NumPropCols; ++Col)
	{
		Cells[0][Col] = PropertyHeaders[Col];
	}

	for (int32 AttrIndex = 0; AttrIndex < AttrNames.Num(); ++AttrIndex)
	{
		Cells[0][NumPropCols + AttrIndex] = AttrNames[AttrIndex].ToString();
	}

	const FConstPCGPointValueRanges Ranges(InPointData);
	for (int32 RowIndex = 0; RowIndex < NumRows; ++RowIndex)
	{
		const FTransform Transform = Ranges.TransformRange[RowIndex];
		const PCGMetadataEntryKey EntryKey = Ranges.MetadataEntryRange[RowIndex];

		TArray<FString>& Row = Cells[RowIndex + 1];
		Row[0] = FString::FromInt(RowIndex);
		Row[1] = Transform.GetLocation().ToString();
		Row[2] = Transform.Rotator().ToString();
		Row[3] = Transform.GetScale3D().ToString();
		Row[4] = FString::SanitizeFloat(Ranges.DensityRange[RowIndex]);
		Row[5] = Ranges.BoundsMinRange[RowIndex].ToString();
		Row[6] = Ranges.BoundsMaxRange[RowIndex].ToString();
		Row[7] = Ranges.ColorRange[RowIndex].ToString();
		Row[8] = FString::SanitizeFloat(Ranges.SteepnessRange[RowIndex]);
		Row[9] = FString::FromInt(Ranges.SeedRange[RowIndex]);
		Row[10] = LexToString(EntryKey);

		for (int32 AttrIndex = 0; AttrIndex < Attrs.Num(); ++AttrIndex)
		{
			Row[NumPropCols + AttrIndex] = Attrs[AttrIndex] ? GetEntryValueAsString(Attrs[AttrIndex], EntryKey) : TEXT("-");
		}
	}

	FString Result = BuildAsciiTable(Cells, RightAlign, StringLike, IndentString);

	if (NumPoints > NumRows)
	{
		Result += FString::Printf(TEXT("\n%s... %d more point(s) not shown (pcg.GraphExecution.LogOutputDataMaxElements=%u)"), IndentString, NumPoints - NumRows, InMaxElementCount);
	}

	return Result;
}

// Builds a frame border of total inner width InnerWidth: "+" [ "- LeftLabel " ] dashes [ " RightText -" ] "+".
FString MakeBorder(int32 InnerWidth, const FString& LeftLabel, const FString& RightText)
{
	const FString LeftPart = LeftLabel.IsEmpty() ? FString() : FString::Printf(TEXT("- %s "), *LeftLabel);
	const FString RightPart = RightText.IsEmpty() ? FString() : FString::Printf(TEXT(" %s -"), *RightText);
	const int32 Dashes = FMath::Max(0, InnerWidth - LeftPart.Len() - RightPart.Len());
	return TEXT("+") + LeftPart + FString::ChrN(Dashes, TEXT('-')) + RightPart + TEXT("+");
}

FString RenderTextureThumbnail(const TArray<float>& Luminances, int32 Cols, int32 Rows, bool bShowNormalized, const FString& TopLabel, const TCHAR* IndentString)
{
	const int32 RampLastIndex = LuminanceRamp.Len() - 1;
	const int32 InnerWidth = Cols * 2; // Each sampled cell is emitted twice horizontally (terminal chars are ~2:1 tall:wide).
	const FString RampLegend = LuminanceRamp.TrimStartAndEnd();

	// Min/max for the optional normalized view.
	float MinLum = TNumericLimits<float>::Max();
	float MaxLum = TNumericLimits<float>::Lowest();

	for (float Value : Luminances)
	{
		MinLum = FMath::Min(MinLum, Value);
		MaxLum = FMath::Max(MaxLum, Value);
	}

	const float Range = MaxLum - MinLum;
	// Only normalize when the values span a meaningful range; below this floor avoids amplifying noise and div-by-zero.
	const bool bDual = bShowNormalized && Range > UE_KINDA_SMALL_NUMBER;

	auto Glyph = [&](float Value01) -> TCHAR
	{
		const int32 Index = FMath::Clamp(FMath::RoundToInt(FMath::Clamp(Value01, 0.0f, 1.0f) * RampLastIndex), 0, RampLastIndex);
		return LuminanceRamp[Index];
	};

	// Builds a framed block of lines. Raw clamps luminance to [0,1]; normalized remaps [min,max] -> [0,1]. The frame name
	// (Raw/Normalized) is the primary info so it goes top-left, prefixed with the caller's TopLabel (e.g. "Slice 0") on the
	// first frame only; the ramp legend is a secondary reference key so it goes bottom-right.
	auto BuildBlock = [&](bool bNormalized, const FString& FrameName) -> TArray<FString>
	{
		const FString TopLeft = (!bNormalized && !TopLabel.IsEmpty()) ? FString::Printf(TEXT("%s - %s"), *TopLabel, *FrameName) : FrameName;

		TArray<FString> Lines;
		Lines.Add(MakeBorder(InnerWidth, TopLeft, FString()));

		for (int32 Row = 0; Row < Rows; ++Row)
		{
			FString Line = TEXT("|");
			for (int32 Col = 0; Col < Cols; ++Col)
			{
				float Value = Luminances[Row * Cols + Col];
				if (bNormalized)
				{
					Value = (Value - MinLum) / Range;
				}
				const TCHAR Char = Glyph(Value);
				Line.AppendChar(Char);
				Line.AppendChar(Char);
			}

			Line.AppendChar(TEXT('|'));
			Lines.Add(Line);
		}

		Lines.Add(MakeBorder(InnerWidth, FString(), RampLegend));

		return Lines;
	};

	const TArray<FString> RawLines = BuildBlock(/*bNormalized=*/false, TEXT("Raw"));

	// Assemble each output row: the raw frame, plus (in dual mode) the min/max-normalized frame beside it.
	TArray<FString> OutLines;
	if (bDual)
	{
		const TArray<FString> NormalizedLines = BuildBlock(/*bNormalized=*/true, TEXT("Normalized"));
		OutLines.Reserve(RawLines.Num());

		for (int32 Index = 0; Index < RawLines.Num(); ++Index)
		{
			OutLines.Add(RawLines[Index] + TEXT("  ") + NormalizedLines[Index]);
		}
	}
	else
	{
		OutLines = RawLines;
	}

	// Annotate the raw value range to the right of the frame, on the first body row (just under the top border). In dual mode
	// this trails the rightmost (normalized) frame.
	if (OutLines.Num() > 1)
	{
		OutLines[1] += FString::Printf(TEXT(" Range [%.2f, %.2f]"), MinLum, MaxLum);
	}

	FString Result;

	for (const FString& Line : OutLines)
	{
		if (!Result.IsEmpty())
		{
			Result += TEXT("\n");
		}

		Result += IndentString;
		Result += Line;
	}

	return Result;
}

FString BuildMetadataDomainsDescription(const UPCGData& InData, const FPCGDescriptionParams& Params)
{
	const UPCGMetadata* InMetadata = InData.ConstMetadata();

	if (!InMetadata)
	{
		return FString();
	}

	TStringBuilder<2048> Description;

	const FPCGMetadataDomainID DefaultDomainID = InData.GetDefaultMetadataDomainID();

	for (const FPCGMetadataDomainID& DomainID : InData.GetAllSupportedMetadataDomainIDs())
	{
		const FPCGMetadataDomain* Domain = InMetadata->GetConstMetadataDomain(DomainID);

		if (!Domain)
		{
			continue;
		}

		const int64 EntryCount = Domain->GetItemCountForChild();

		TArray<FName> AttrNames;
		TArray<EPCGMetadataTypes> AttrTypes;
		Domain->GetAttributes(AttrNames, AttrTypes);

		// Skip empty domains - a domain with no entries and no attributes has nothing useful to report.
		if (EntryCount == 0 && AttrNames.IsEmpty())
		{
			continue;
		}

		Description.Appendf(TEXT("\n  Domain '%s'%s: %lld entries, %d attribute(s)"),
			*GetDomainDisplayName(DomainID),
			(DomainID == DefaultDomainID) ? TEXT(" (default)") : TEXT(""),
			EntryCount,
			AttrNames.Num());

		// Always list the attributes and their types, as a single comma-separated line to keep the output compact.
		if (AttrNames.Num() > 0)
		{
			FString AttributeList;

			for (int32 AttrIndex = 0; AttrIndex < AttrNames.Num(); ++AttrIndex)
			{
				const FPCGMetadataAttributeBase* Attr = Domain->GetConstAttribute(AttrNames[AttrIndex]);
				const FString TypeString = Attr ? Attr->GetAttributeDesc().GetTypeString() : StaticEnum<EPCGMetadataTypes>()->GetNameStringByValue(static_cast<int64>(AttrTypes[AttrIndex]));

				if (AttrIndex > 0)
				{
					AttributeList += TEXT(", ");
				}

				AttributeList += FString::Printf(TEXT("%s : %s"), *AttrNames[AttrIndex].ToString(), *TypeString);
			}

			Description.Appendf(TEXT("\n    %s"), *AttributeList);
		}

		// In deep mode, additionally dump a table of element values.
		if (Params.bDeepDescription && AttrNames.Num() > 0 && EntryCount > 0)
		{
			Description.Append(TEXT("\n"));
			Description.Append(BuildDomainTable(Domain, AttrNames, AttrTypes, EntryCount, Params.MaxElementCount, TEXT("    ")));
		}
	}

	return Description.ToString();
}

FString BuildPointDataTable(const UPCGBasePointData& InPointData, uint32 InMaxElementCount, const TCHAR* IndentString)
{
	return BuildPointTable(&InPointData, InMaxElementCount, IndentString);
}

// Shared lock so that blocks produced by elements executing concurrently on different threads (and deferred re-logs that land later) never interleave line-by-line.
PCG::FLock& GetLogLock()
{
	static PCG::FLock Lock;
	return Lock;
}

void LogLinesLocked(const TArray<FString>& InLines)
{
	PCG::TScopeLock<PCG::FLock> ScopeLock(GetLogLock());
	for (const FString& Line : InLines)
	{
		UE_LOG(LogPCG, Display, TEXT("%s"), *Line);
	}
}

// Appends a header line plus the (indented) description lines.
void AppendDataBlock(TArray<FString>& OutLines, const FString& InHeader, const FString& InDescription)
{
	OutLines.Add(InHeader);

	TArray<FString> DescriptionLines;
	InDescription.ParseIntoArrayLines(DescriptionLines, /*InCullEmpty=*/false);

	for (const FString& Line : DescriptionLines)
	{
		OutLines.Add(FString::Printf(TEXT("    %s"), *Line));
	}
}

// GPU compute graphs rename pin labels to aliases like "<original-pin>-VirtualOut<N>" when the graph is collapsed. Extract the original label.
FString RemoveVirtualPinLabelPrefix(const FName InPinLabel)
{
	const FString Raw = InPinLabel.ToString();

	int32 VirtualIndex = Raw.Find(TEXT("-VirtualOut"), ESearchCase::CaseSensitive);

	if (VirtualIndex == INDEX_NONE)
	{
		VirtualIndex = Raw.Find(TEXT("-VirtualIn"), ESearchCase::CaseSensitive);
	}

	if (VirtualIndex != INDEX_NONE)
	{
		return FString::Printf(TEXT("%s  (GPU virtual pin: %s)"), *Raw.Left(VirtualIndex), *Raw);
	}

	return Raw;
}

// Builds the per-entry header (pin, and tags only when present) for a tagged data.
FString MakeDataHeader(int32 InDataIndex, const FPCGTaggedData& InTaggedData)
{
	FString Header = FString::Printf(TEXT("  Data %d  [Pin: %s]"), InDataIndex, *RemoveVirtualPinLabelPrefix(InTaggedData.Pin));
	
	if (!InTaggedData.Tags.IsEmpty())
	{
		FString TagsString;

		for (const FString& Tag : InTaggedData.Tags)
		{
			if (!TagsString.IsEmpty())
			{
				TagsString += TEXT(", ");
			}

			TagsString += Tag;
		}

		Header += FString::Printf(TEXT(" [Tags: %s]"), *TagsString);
	}
	return Header;
}

// Builds and logs the block for the whole collection, but only once every data's description is ready (or bForce is set, e.g. on timeout).
// Returns true if logging finished, false if it logged nothing because some data is not ready yet and should be polled again.
bool TryLogData(const FPCGDataCollection& InData, const TCHAR* InContextLabel, const FPCGDescriptionParams& InParams, bool bForce)
{
	const TArray<FPCGTaggedData>& TaggedDataArray = InData.TaggedData;

	// Cheap readiness probe first (null out string).
	bool bAllReady = true;
	for (const FPCGTaggedData& TaggedData : TaggedDataArray)
	{
		if (const UPCGData* Data = TaggedData.Data)
		{
			// Probe every data (don't early-out) so each gets a chance to kick its async work.
			bAllReady &= Data->GetDescriptionString(InParams, /*OutDescription=*/nullptr);
		}
	}

	if (!bAllReady && !bForce)
	{
		// Wait for the slow data (and poll again) so the block stays ordered and contiguous.
		return false;
	}

	// All ready (or forced by timeout): now build the descriptions and emit the whole block in data-item order.
	TArray<FString> Lines;

	Lines.Add(FString::Printf(TEXT("[PCG LogOutputData] %s%s - %d data item(s)"),
		InContextLabel ? InContextLabel : TEXT("<unknown>"),
		(!bAllReady && bForce) ? TEXT(" (timed out waiting for data)") : TEXT(""),
		TaggedDataArray.Num()));

	for (int32 DataIndex = 0; DataIndex < TaggedDataArray.Num(); ++DataIndex)
	{
		const FPCGTaggedData& TaggedData = TaggedDataArray[DataIndex];
		const FString Header = MakeDataHeader(DataIndex, TaggedData);

		if (!TaggedData.Data)
		{
			Lines.Add(FString::Printf(TEXT("%s = <null>"), *Header));
			continue;
		}

		FString Description;
		const bool bReady = TaggedData.Data->GetDescriptionString(InParams, &Description);

		if (!bReady)
		{
			// Only reachable under bForce: this data never became ready before the timeout.
			Description += TEXT("(not ready - timed out waiting for data)");
		}

		AppendDataBlock(Lines, Header, Description);
	}

	LogLinesLocked(Lines);
	return true;
}

// Polls TryLogData on the game thread until it logs (all data ready, or we time out).
void SchedulePolledLogData(const FPCGDataCollection& InData, FString InContextLabel, FPCGDescriptionParams InParams)
{
	TArray<TStrongObjectPtr<const UPCGData>> KeepAlive;
	KeepAlive.Reserve(InData.TaggedData.Num());

	for (const FPCGTaggedData& TaggedData : InData.TaggedData)
	{
		if (TaggedData.Data)
		{
			KeepAlive.Emplace(TaggedData.Data.Get());
		}
	}

	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Collection = InData, Label = MoveTemp(InContextLabel), InParams, KeepAlive = MoveTemp(KeepAlive), ElapsedSeconds = 0.0f](float DeltaTime) mutable -> bool
	{
		ElapsedSeconds += DeltaTime;
		const bool bForce = ElapsedSeconds >= PollTimeoutSeconds;

		// TryLogData returns true once it has logged; the ticker stops then (return false keeps it running).
		return !TryLogData(Collection, *Label, InParams, bForce);
	}), 0.0f);
}

// Logs a description of every data in the collection to LogPCG, delegating to UPCGData::GetDescriptionString for per-data detail.
void LogData(const FPCGDataCollection& InData, const TCHAR* InContextLabel, const FPCGDescriptionParams& InParams)
{
	// Building the descriptions can touch game-thread-only state, so only take the synchronous fast path when we are actually on the game thread.
	if (IsInGameThread() && TryLogData(InData, InContextLabel, InParams, /*bForce=*/false))
	{
		return;
	}

	// Either we are off the game thread, or some data (e.g. a texture awaiting GPU readback) is not ready yet. Poll on
	// the game thread until everything is ready, then log the whole block in order. We keep the data alive while polling.
	SchedulePolledLogData(InData, InContextLabel ? InContextLabel : TEXT("<unknown>"), InParams);
}

// Builds a human-readable label for an executed element.
FString BuildElementLabel(const IPCGElement& InElement, const FPCGContext& InContext)
{
	TArray<FString, TInlineAllocator<2>> ElementKinds;
	if (InElement.IsGridLinkage())
	{
		ElementKinds.Add(TEXT("Grid Linkage"));
	}
#if WITH_EDITOR
	if (InElement.IsComputeGraphElement())
	{
		ElementKinds.Add(TEXT("Compute Graph"));
	}
#endif

	const FString KindSuffix = ElementKinds.IsEmpty() ? FString() : FString::Printf(TEXT(" [%s]"), *FString::Join(ElementKinds, TEXT(", ")));
	FString SettingsSuffix;

	if (const UPCGSettingsInterface* SettingsInterface = InContext.GetInputSettingsInterface())
	{
		if (const UPCGSettings* Settings = SettingsInterface->GetSettings())
		{
			SettingsSuffix = FString::Printf(TEXT(" (%s)"), *Settings->GetClass()->GetName());
		}
	}

	if (InContext.Node)
	{
		return FString::Printf(TEXT("Node '%s'%s%s"), *PCGLog::GetNodeName(InContext.Node), *SettingsSuffix, *KindSuffix);
	}

	// Anonymous task (no node on the context, e.g. compute graph dispatch): the execution stack usually still knows the
	// owning node (e.g. the subgraph node that wraps the compute graph), which gives a friendly name.
	if (const FPCGStack* Stack = InContext.GetStack())
	{
		if (const UPCGNode* StackNode = Stack->GetNodeForCurrentFrame())
		{
			return FString::Printf(TEXT("Node '%s'%s%s"), *PCGLog::GetNodeName(StackNode), *SettingsSuffix, *KindSuffix);
		}

		// No node frame: name by the graph closest to the top of the stack.
		if (const UPCGGraph* StackGraph = Stack->GetGraphForCurrentFrame())
		{
			return FString::Printf(TEXT("Task in graph '%s'%s"), *StackGraph->GetName(), *KindSuffix);
		}
	}

	// Last resort: derive a name from the settings class if we have one.
	if (const UPCGSettingsInterface* SettingsInterface = InContext.GetInputSettingsInterface())
	{
		if (const UPCGSettings* Settings = SettingsInterface->GetSettings())
		{
			FString Name = Settings->GetClass()->GetName();
			Name.RemoveFromStart(TEXT("PCG"));
			Name.RemoveFromEnd(TEXT("Settings"));

			if (!Name.IsEmpty())
			{
				return FString::Printf(TEXT("Task '%s'%s"), *Name, *KindSuffix);
			}
		}
	}

	return FString::Printf(TEXT("Task 'anonymous'%s"), *KindSuffix);
}

// Returns true if this element's output is just noise for diagnosing generation and should not be logged.
bool ShouldSkipElementOutput(const FPCGContext& InContext)
{
	const UPCGSettingsInterface* SettingsInterface = InContext.GetInputSettingsInterface();

	// Disabled nodes only pass data through, logging them is misleading / noisy.
	if (SettingsInterface && !SettingsInterface->bEnabled)
	{
		return true;
	}

	// Internal housekeeping tasks added noise, skip them.
	if (!InContext.Node && InContext.OutputData.TaggedData.IsEmpty())
	{
		return true;
	}

	// Nodes with no output pins (e.g. Debug) can never produce output data, so skip to reduce noise.
	if (InContext.Node && InContext.Node->GetOutputPins().IsEmpty())
	{
		return true;
	}

	// CustomHLSL nodes are compiled into a compute graph, their output is done when the compute graph element executes.
	if (SettingsInterface && Cast<UPCGCustomHLSLSettings>(SettingsInterface->GetSettings()))
	{
		return true;
	}

	return false;
}

void LogElementOutput(const IPCGElement& InElement, const FPCGContext& InContext)
{
	const int32 Mode = GLogOutputData;
	if (Mode <= 0 || ShouldSkipElementOutput(InContext))
	{
		return;
	}

	FPCGDescriptionParams DescriptionParams;
	DescriptionParams.bDeepDescription = (Mode >= 2);
	DescriptionParams.MaxElementCount = static_cast<uint32>(FMath::Max(0, GLogOutputDataMaxElements));

	const FString Label = BuildElementLabel(InElement, InContext);
	LogData(InContext.OutputData, *Label, DescriptionParams);
}

}

#endif // !NO_LOGGING
