// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileSystemToolset.h"
#include "FileSystemToolsetAsync.h"
#include "FileSystemToolsetUtils.h"

#include "Async/Async.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Containers/StringConv.h"
#include "HAL/FileManager.h"
#include "HAL/UnrealMemory.h"
#include "Misc/Base64.h"
#include "Misc/DateTime.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonWriter.h"
#include "JsonObjectConverter.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace UE::FileSystemToolset::Private
{
	bool CanEncodeLegacySingleByte(const FString& Contents)
	{
		for (const TCHAR Character : Contents)
		{
			if (static_cast<uint32>(Character) > 0xff)
			{
				return false;
			}
		}
		return true;
	}

	bool SaveTextFile(const FString& FullPath, const FString& Contents, FFileHelper::EEncodingOptions Encoding)
	{
		if (Contents.IsEmpty())
		{
			TArray<uint8> Bytes;
			if (Encoding == FFileHelper::EEncodingOptions::ForceUTF8)
			{
				Bytes = { 0xef, 0xbb, 0xbf };
			}
			else if (Encoding == FFileHelper::EEncodingOptions::ForceUnicode)
			{
				Bytes = { 0xff, 0xfe };
			}
			return FFileHelper::SaveArrayToFile(Bytes, *FullPath);
		}
		if (Encoding == FFileHelper::EEncodingOptions::ForceAnsi)
		{
			TArray<uint8> Bytes;
			Bytes.Reserve(Contents.Len());
			for (const TCHAR Character : Contents)
			{
				Bytes.Add(static_cast<uint8>(Character));
			}
			return FFileHelper::SaveArrayToFile(Bytes, *FullPath);
		}
		return FFileHelper::SaveStringToFile(Contents, *FullPath, Encoding);
	}

	bool TryWriteTextFile(const FString& Path, const FString& Contents, bool bOverwrite, FFileHelper::EEncodingOptions Encoding)
	{
		FString FullPath;
		if (!TryResolvePath(Path, true, FullPath))
		{
			return false;
		}
		if (Encoding == FFileHelper::EEncodingOptions::ForceAnsi && !CanEncodeLegacySingleByte(Contents))
		{
			RaiseFileSystemError(FString::Printf(TEXT("Could not write '%s': its legacy single-byte encoding cannot represent the new text."), *FullPath));
			return false;
		}
		IFileManager& FileManager = IFileManager::Get();
		const bool bFileExists = FileManager.FileExists(*FullPath);
		if (!bOverwrite && bFileExists)
		{
			RaiseFileSystemError(FString::Printf(TEXT("File '%s' already exists. Set bOverwrite to true to replace it."), *FullPath));
			return false;
		}
		const FString ParentDirectory = FPaths::GetPath(FullPath);
		if (!FileManager.MakeDirectory(*ParentDirectory, true))
		{
			RaiseFileSystemError(FString::Printf(TEXT("Could not write '%s'."), *FullPath));
			return false;
		}
		FString PreparationError;
		if (bFileExists && !TryPrepareFileForWrite(FullPath, PreparationError))
		{
			RaiseFileSystemError(PreparationError);
			return false;
		}
		const FString TemporaryPath = FPaths::Combine(ParentDirectory, FString::Printf(TEXT("%s.%s.tmp"), *FPaths::GetCleanFilename(FullPath), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		bool bDeleteTemporaryFile = true;
		ON_SCOPE_EXIT
		{
			if (bDeleteTemporaryFile)
			{
				FileManager.Delete(*TemporaryPath, false, true, true);
			}
		};
		if (!SaveTextFile(TemporaryPath, Contents, Encoding))
		{
			RaiseFileSystemError(FString::Printf(TEXT("Could not write temporary file '%s'."), *TemporaryPath));
			return false;
		}
		FString MoveError;
		if (!MoveTemporaryFile(FullPath, TemporaryPath, bFileExists, MoveError))
		{
			RaiseFileSystemError(MoveError);
			return false;
		}
		bDeleteTemporaryFile = false;
		return true;
	}

	int64 GetEncodedTextByteCount(const FString& Contents, FFileHelper::EEncodingOptions Encoding)
	{
		if (Contents.IsEmpty())
		{
			return Encoding == FFileHelper::EEncodingOptions::ForceUTF8 ? 3 : Encoding == FFileHelper::EEncodingOptions::ForceUnicode ? 2 : 0;
		}
		if (Encoding == FFileHelper::EEncodingOptions::ForceUTF8 || Encoding == FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		{
			const FTCHARToUTF8 UTF8Contents(*Contents, Contents.Len());
			return UTF8Contents.Length() + (Encoding == FFileHelper::EEncodingOptions::ForceUTF8 ? 3 : 0);
		}
		if (Encoding == FFileHelper::EEncodingOptions::ForceUnicode || (Encoding == FFileHelper::EEncodingOptions::AutoDetect && !FCString::IsPureAnsi(*Contents, Contents.Len())))
		{
			const FTCHARToUTF16 UTF16Contents(*Contents, Contents.Len());
			return sizeof(UTF16CHAR) + static_cast<int64>(UTF16Contents.Length()) * sizeof(UTF16CHAR);
		}
		return StringCast<ANSICHAR>(*Contents, Contents.Len()).Length();
	}

	bool TryWriteEditedText(const FString& Path, const FString& OriginalContents, const FString& UpdatedContents, FFileHelper::EEncodingOptions Encoding)
	{
		if (UpdatedContents.Equals(OriginalContents, ESearchCase::CaseSensitive))
		{
			RaiseFileSystemError(FString::Printf(TEXT("Edit does not change '%s'."), *Path));
			return false;
		}
		if (GetEncodedTextByteCount(UpdatedContents, Encoding) > MaximumEditableTextFileBytes)
		{
			RaiseFileSystemError(FString::Printf(TEXT("Edited file '%s' would exceed 1 MiB."), *Path));
			return false;
		}
		return TryWriteTextFile(Path, UpdatedContents, true, Encoding);
	}

	const TCHAR* DetectLineEnding(const FString& Contents)
	{
		int32 FirstLineFeed = INDEX_NONE;
		if (!Contents.FindChar(TEXT('\n'), FirstLineFeed))
		{
			return TEXT("\n");
		}
		return FirstLineFeed > 0 && Contents[FirstLineFeed - 1] == TEXT('\r') ? TEXT("\r\n") : TEXT("\n");
	}

	FString ConvertLineEndings(const FString& Text, const TCHAR* LineEnding)
	{
		FString Converted = Text.Replace(TEXT("\r\n"), TEXT("\n"), ESearchCase::CaseSensitive);
		if (FCString::Strcmp(LineEnding, TEXT("\n")) != 0)
		{
			Converted.ReplaceInline(TEXT("\n"), LineEnding, ESearchCase::CaseSensitive);
		}
		return Converted;
	}

	const TCHAR* OppositeLineEnding(const TCHAR* LineEnding)
	{
		return FCString::Strcmp(LineEnding, TEXT("\n")) == 0 ? TEXT("\r\n") : TEXT("\n");
	}

	TArray<int32> FindLineStarts(const FString& Contents)
	{
		TArray<int32> LineStarts;
		LineStarts.Add(0);
		for (int32 Index = 0; Index < Contents.Len(); ++Index)
		{
			if (Contents[Index] == TEXT('\n'))
			{
				LineStarts.Add(Index + 1);
			}
		}
		return LineStarts;
	}

	int32 CountLines(const FString& Contents)
	{
		if (Contents.IsEmpty())
		{
			return 0;
		}
		return FindLineStarts(Contents).Num() - (Contents.EndsWith(TEXT("\n"), ESearchCase::CaseSensitive) ? 1 : 0);
	}

	int32 CountOccurrences(const FString& Contents, const FString& Anchor, int32& OutFirstIndex)
	{
		OutFirstIndex = INDEX_NONE;
		int32 Count = 0;
		int32 SearchFrom = 0;
		while (true)
		{
			const int32 Found = Contents.Find(Anchor, ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchFrom);
			if (Found == INDEX_NONE)
			{
				return Count;
			}
			if (Count == 0)
			{
				OutFirstIndex = Found;
			}
			++Count;
			SearchFrom = Found + 1;
		}
	}

	int32 LineForOffset(const TArray<int32>& LineStarts, int32 Offset)
	{
		int32 Line = 1;
		for (int32 Index = 1; Index < LineStarts.Num() && LineStarts[Index] <= Offset; ++Index)
		{
			Line = Index + 1;
		}
		return Line;
	}

	enum class EStreamTextEncoding : uint8
	{
		UndeterminedNoByteOrderMark,
		Utf8,
		Utf8WithByteOrderMark,
		LegacySingleByte,
		Utf16LittleEndian,
		Utf16BigEndian,
		AsciiLine,
	};

	bool ReadArchiveBytes(FArchive& Archive, TArray<uint8>& Buffer, int64 ByteCount)
	{
		Buffer.SetNumUninitialized(static_cast<int32>(ByteCount));
		Archive.Serialize(Buffer.GetData(), ByteCount);
		return !Archive.IsError();
	}

	struct FUtf8ValidationState
	{
		int32 RemainingContinuationBytes = 0;
		uint8 MinimumContinuationByte = 0x80;
		uint8 MaximumContinuationByte = 0xbf;
	};

	bool ValidateUtf8Bytes(TConstArrayView<uint8> Bytes, FUtf8ValidationState& State)
	{
		for (const uint8 Byte : Bytes)
		{
			if (State.RemainingContinuationBytes > 0)
			{
				if (Byte < State.MinimumContinuationByte || Byte > State.MaximumContinuationByte)
				{
					return false;
				}
				--State.RemainingContinuationBytes;
				State.MinimumContinuationByte = 0x80;
				State.MaximumContinuationByte = 0xbf;
				continue;
			}
			if (Byte <= 0x7f)
			{
				continue;
			}
			if (Byte >= 0xc2 && Byte <= 0xdf)
			{
				State.RemainingContinuationBytes = 1;
			}
			else if (Byte >= 0xe0 && Byte <= 0xef)
			{
				State.RemainingContinuationBytes = 2;
				State.MinimumContinuationByte = Byte == 0xe0 ? 0xa0 : 0x80;
				State.MaximumContinuationByte = Byte == 0xed ? 0x9f : 0xbf;
			}
			else if (Byte >= 0xf0 && Byte <= 0xf4)
			{
				State.RemainingContinuationBytes = 3;
				State.MinimumContinuationByte = Byte == 0xf0 ? 0x90 : 0x80;
				State.MaximumContinuationByte = Byte == 0xf4 ? 0x8f : 0xbf;
			}
			else
			{
				return false;
			}
		}
		return true;
	}

	bool IsValidUtf8(TConstArrayView<uint8> Bytes)
	{
		FUtf8ValidationState State;
		return ValidateUtf8Bytes(Bytes, State) && State.RemainingContinuationBytes == 0;
	}

	bool DetectStreamTextEncoding(FArchive& Archive, const FString& FullPath, EStreamTextEncoding& OutEncoding, int64& OutByteOrderMarkBytes, FString& OutError)
	{
		OutEncoding = EStreamTextEncoding::UndeterminedNoByteOrderMark;
		OutByteOrderMarkBytes = 0;
		const int64 FileBytes = Archive.TotalSize();
		TArray<uint8> Prefix;
		if (!ReadArchiveBytes(Archive, Prefix, FMath::Min<int64>(FileBytes, 3)))
		{
			OutError = FString::Printf(TEXT("Could not read '%s'."), *FullPath);
			return false;
		}
		if (Prefix.Num() >= 2 && Prefix[0] == 0xff && Prefix[1] == 0xfe)
		{
			OutEncoding = EStreamTextEncoding::Utf16LittleEndian;
			OutByteOrderMarkBytes = 2;
			if ((FileBytes - OutByteOrderMarkBytes) % sizeof(UTF16CHAR) == 0)
			{
				return true;
			}
			OutError = FString::Printf(TEXT("File '%s' contains incomplete UTF-16 text."), *FullPath);
			return false;
		}
		if (Prefix.Num() >= 2 && Prefix[0] == 0xfe && Prefix[1] == 0xff)
		{
			OutEncoding = EStreamTextEncoding::Utf16BigEndian;
			OutByteOrderMarkBytes = 2;
			if ((FileBytes - OutByteOrderMarkBytes) % sizeof(UTF16CHAR) == 0)
			{
				return true;
			}
			OutError = FString::Printf(TEXT("File '%s' contains incomplete UTF-16 text."), *FullPath);
			return false;
		}
		if (Prefix.Num() >= 3 && Prefix[0] == 0xef && Prefix[1] == 0xbb && Prefix[2] == 0xbf)
		{
			OutEncoding = EStreamTextEncoding::Utf8WithByteOrderMark;
			OutByteOrderMarkBytes = 3;
		}
		return true;
	}

	bool DecodeStreamLine(const TArray<uint8>& Bytes, EStreamTextEncoding& Encoding, const FString& FullPath, FString& OutLine, FString& OutError)
	{
		OutLine.Reset();
		if (Encoding == EStreamTextEncoding::UndeterminedNoByteOrderMark)
		{
			bool bContainsNonAsciiByte = false;
			for (const uint8 Byte : Bytes)
			{
				bContainsNonAsciiByte |= Byte >= 0x80;
			}
			if (!bContainsNonAsciiByte)
			{
				OutLine.Reserve(Bytes.Num());
				for (const uint8 Byte : Bytes)
				{
					const TCHAR Character = static_cast<TCHAR>(Byte);
				OutLine.AppendChars(&Character, 1);
				}
				return true;
			}
			if (IsValidUtf8(Bytes))
			{
				Encoding = EStreamTextEncoding::Utf8;
			}
			else
			{
#if PLATFORM_TCHAR_IS_UTF8CHAR
				OutError = FString::Printf(TEXT("File '%s' is not valid UTF-8."), *FullPath);
				return false;
#else
				Encoding = EStreamTextEncoding::LegacySingleByte;
#endif
			}
		}
		// Known ASCII keeps the same length-aware byte preservation as undecided ASCII lines.
		if (Encoding == EStreamTextEncoding::LegacySingleByte || Encoding == EStreamTextEncoding::AsciiLine)
		{
			OutLine.Reserve(Bytes.Num());
			for (const uint8 Byte : Bytes)
			{
				const TCHAR Character = static_cast<TCHAR>(Byte);
				OutLine.AppendChars(&Character, 1);
			}
			return true;
		}
		if (Encoding == EStreamTextEncoding::Utf8 || Encoding == EStreamTextEncoding::Utf8WithByteOrderMark || Encoding == EStreamTextEncoding::AsciiLine)
		{
			if (Bytes.IsEmpty())
			{
				return true;
			}
			if (!IsValidUtf8(Bytes))
			{
				OutError = FString::Printf(TEXT("File '%s' is not valid UTF-8."), *FullPath);
				return false;
			}
			const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
			OutLine = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
			return true;
		}
		if (Bytes.Num() % sizeof(UTF16CHAR) != 0)
		{
			OutError = FString::Printf(TEXT("File '%s' contains incomplete UTF-16 text."), *FullPath);
			return false;
		}
		TArray<UTF16CHAR> Characters;
		Characters.SetNumUninitialized(Bytes.Num() / sizeof(UTF16CHAR));
		for (int32 CharacterIndex = 0; CharacterIndex < Characters.Num(); ++CharacterIndex)
		{
			const int32 ByteIndex = CharacterIndex * sizeof(UTF16CHAR);
			Characters[CharacterIndex] = Encoding == EStreamTextEncoding::Utf16LittleEndian ? static_cast<UTF16CHAR>(Bytes[ByteIndex] | (Bytes[ByteIndex + 1] << 8)) : static_cast<UTF16CHAR>((Bytes[ByteIndex] << 8) | Bytes[ByteIndex + 1]);
		}
		for (int32 CharacterIndex = 0; CharacterIndex < Characters.Num(); ++CharacterIndex)
		{
			const UTF16CHAR Character = Characters[CharacterIndex];
			if (Character >= 0xd800 && Character <= 0xdbff)
			{
				if (++CharacterIndex >= Characters.Num() || Characters[CharacterIndex] < 0xdc00 || Characters[CharacterIndex] > 0xdfff)
				{
					OutError = FString::Printf(TEXT("File '%s' contains invalid UTF-16 text."), *FullPath);
					return false;
				}
			}
			else if (Character >= 0xdc00 && Character <= 0xdfff)
			{
				OutError = FString::Printf(TEXT("File '%s' contains invalid UTF-16 text."), *FullPath);
				return false;
			}
		}
		const FUTF16ToTCHAR Converted(Characters.GetData(), Characters.Num());
		OutLine = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
		return true;
	}

	// TCS measures Python len(orjson.dumps(response).decode()), not UTF-8 bytes or TCHAR units.
	// Measure the reflected envelope so new result fields also consume the page budget.
	int32 GetTextReadResponseCharacters(const FFileSystemTextReadResult& Result)
	{
		FString Json;
		if (!FJsonObjectConverter::UStructToJsonObjectString(Result, Json, 0, 0, 0, nullptr, false)) { return MAX_int32; }
		int32 Characters = 0;
		for (int32 Index = 0; Index < Json.Len(); ++Index)
		{
#if PLATFORM_TCHAR_IS_UTF8CHAR
			Characters += (static_cast<uint8>(Json[Index]) & 0xc0) != 0x80;
#else
			Characters += !StringConv::IsLowSurrogate(Json[Index]);
#endif
		}
		return Characters + UE_ARRAY_COUNT(TEXT("{\"returnValue\":}")) - 1;
	}

	struct FTextReadCosts
	{
		int32 Plain = 0;
		int32 Encoded = 0;
		bool bNeedsEncoding = false;

		void Add(uint32 Character, bool bNoncharacter)
		{
			bNeedsEncoding |= Character == 0 || bNoncharacter;
			if (bNoncharacter) { ++Plain; Encoded += 7; return; }
			if (Character == '\\' || Character == '"') { Plain += 2; Encoded += 4; }
			else if (Character == '\b' || Character == '\f' || Character == '\n' || Character == '\r' || Character == '\t') { Plain += 2; Encoded += 3; }
			else if (Character < 0x20) { Plain += 6; Encoded += 7; }
			else { ++Plain; ++Encoded; }
		}

		// The encoded form adds two escaped quotes and changes "text" to "json-string".
		int32 ResponseCharacters() const { return bNeedsEncoding ? Encoded + 4 + 7 : Plain; }
	};

	int32 TextCharacterUnits(const FString& Text, int32 Index)
	{
#if PLATFORM_TCHAR_IS_UTF8CHAR
		const uint8 Lead = static_cast<uint8>(Text[Index]);
		return Lead < 0x80 ? 1 : Lead < 0xe0 ? 2 : Lead < 0xf0 ? 3 : 4;
#else
		return StringConv::IsHighSurrogate(Text[Index]) ? 2 : 1;
#endif
	}

	bool IsTextReadNoncharacter(const FString& Text, int32 Index)
	{
#if PLATFORM_TCHAR_IS_UTF8CHAR
		return Index + 2 < Text.Len() && static_cast<uint8>(Text[Index]) == 0xef && static_cast<uint8>(Text[Index + 1]) == 0xbf && (static_cast<uint8>(Text[Index + 2]) == 0xbe || static_cast<uint8>(Text[Index + 2]) == 0xbf);
#else
		return Text[Index] == 0xfffe || Text[Index] == 0xffff;
#endif
	}

	// Count source consumption separately from the two possible delivered representations.
	// Both costs are retained so a later NUL or noncharacter can switch the whole page to JSON-string encoding.
	int32 FindTextReadPrefix(const TArray<uint8>& Source, const FString& Text, EStreamTextEncoding Encoding,
		int32 PartialBudget, int32 CompleteBudget, FTextReadCosts& Costs, int32& OutSourceBytes)
	{
		FTextReadCosts CompleteCosts = Costs;
		for (int32 Index = 0; Index < Text.Len(); Index += TextCharacterUnits(Text, Index)) { CompleteCosts.Add(static_cast<uint32>(Text[Index]), IsTextReadNoncharacter(Text, Index)); }
		if (CompleteCosts.ResponseCharacters() <= CompleteBudget)
		{
			Costs = CompleteCosts;
			OutSourceBytes = Source.Num();
			return Text.Len();
		}
		OutSourceBytes = 0;
		int32 Characters = 0;
		const bool bUtf16 = Encoding == EStreamTextEncoding::Utf16LittleEndian || Encoding == EStreamTextEncoding::Utf16BigEndian;
		while (Characters < Text.Len())
		{
			const int32 CharacterUnits = TextCharacterUnits(Text, Characters);
#if PLATFORM_TCHAR_IS_UTF8CHAR
			const int32 Utf16Units = CharacterUnits == 4 ? 2 : 1;
#else
			const int32 Utf16Units = CharacterUnits;
#endif
			FTextReadCosts NextCosts = Costs;
			NextCosts.Add(static_cast<uint32>(Text[Characters]), IsTextReadNoncharacter(Text, Characters));
			if (NextCosts.ResponseCharacters() > PartialBudget) { break; }
			const uint8 SourceLead = Source[OutSourceBytes];
			const int32 SourceBytes = bUtf16 ? Utf16Units * sizeof(UTF16CHAR) : Encoding == EStreamTextEncoding::LegacySingleByte ? 1 : SourceLead < 0x80 ? 1 : SourceLead < 0xe0 ? 2 : SourceLead < 0xf0 ? 3 : 4;
			OutSourceBytes += SourceBytes;
			Costs = NextCosts;
			Characters += CharacterUnits;
		}
		if (Characters > 0 && Characters < Text.Len() && Text[Characters - 1] == TEXT('\r') && Text[Characters] == TEXT('\n'))
		{
			--Characters;
			Costs.Plain -= 2;
			Costs.Encoded -= 3;
			OutSourceBytes -= bUtf16 ? sizeof(UTF16CHAR) : 1;
		}
		return Characters;
	}

	FString MakeTextReadCursor(const FString& FullPath, int64 FileBytes, int64 ModifiedTicks, int64 Offset, int32 Line, EStreamTextEncoding Encoding, bool bMidLine)
	{
		// Version 2 stores the native path code units, avoiding UTF-8 noncharacter substitution.
		return FString::Printf(TEXT("2|%s|%lld|%lld|%lld|%d|%d|%d"), *FBase64::Encode(reinterpret_cast<const uint8*>(*FullPath), FullPath.Len() * sizeof(TCHAR)), FileBytes, ModifiedTicks, Offset, Line, static_cast<int32>(Encoding), bMidLine ? 1 : 0);
	}

	bool ParseTextReadCursor(const FString& Cursor, const FString& FullPath, int64 FileBytes, int64 ModifiedTicks, int64 BomBytes, EStreamTextEncoding DetectedEncoding, int64& OutOffset, int32& OutLine, EStreamTextEncoding& OutEncoding, bool& bOutMidLine, FString& OutError)
	{
		TArray<FString> Fields;
		// Every issued cursor fits inside a response bounded by this maximum.
		if (Cursor.Len() > DefaultTextReadResponseCharacters)
		{
			OutError = TEXT("Invalid text read continuation cursor.");
			return false;
		}
		Cursor.ParseIntoArray(Fields, TEXT("|"), false);
		int64 Values[6] = {};
		bool bValid = Fields.Num() == 8;
		if (bValid && Fields[0] == TEXT("1"))
		{
			// Continue to accept existing version 1 cursors for paths that round-trip through UTF-8.
			FString CursorPath;
			bValid = FBase64::Decode(Fields[1], CursorPath) && CursorPath.Equals(FullPath, ESearchCase::CaseSensitive);
		}
		else if (bValid)
		{
			TArray<uint8> CursorPathBytes;
			bValid = Fields[0] == TEXT("2") && FBase64::Decode(Fields[1], CursorPathBytes)
				&& CursorPathBytes.Num() == int64(FullPath.Len()) * sizeof(TCHAR)
				&& FMemory::Memcmp(CursorPathBytes.GetData(), *FullPath, CursorPathBytes.Num()) == 0;
		}
		for (int32 Index = 0; bValid && Index < 6; ++Index)
		{
			const FString& Field = Fields[Index + 2];
			bValid = !Field.IsEmpty() && Field.Len() <= 19;
			for (const TCHAR Character : Field)
			{
				bValid &= Character >= TEXT('0') && Character <= TEXT('9');
			}
			bValid = bValid && FDefaultValueHelper::ParseInt64(Field, Values[Index]) && Values[Index] >= 0;
		}
		if (!bValid || Values[2] < BomBytes || Values[2] > Values[0] || Values[3] < 1 || Values[3] > MAX_int32 || Values[4] > static_cast<int64>(EStreamTextEncoding::AsciiLine) || Values[5] > 1)
		{
			OutError = TEXT("Invalid text read continuation cursor. Use a cursor returned for this file.");
			return false;
		}
		if (Values[0] != FileBytes || Values[1] != ModifiedTicks)
		{
			OutError = TEXT("Text file changed since the continuation cursor was issued. Restart the read without a cursor.");
			return false;
		}
		OutEncoding = static_cast<EStreamTextEncoding>(Values[4]);
		const bool bUtf16 = DetectedEncoding == EStreamTextEncoding::Utf16LittleEndian || DetectedEncoding == EStreamTextEncoding::Utf16BigEndian;
		if ((BomBytes > 0 && OutEncoding != DetectedEncoding) || (BomBytes == 0 && OutEncoding != EStreamTextEncoding::UndeterminedNoByteOrderMark && OutEncoding != EStreamTextEncoding::Utf8 && OutEncoding != EStreamTextEncoding::LegacySingleByte && OutEncoding != EStreamTextEncoding::AsciiLine) || (bUtf16 && (Values[2] - BomBytes) % 2 != 0))
		{
			OutError = TEXT("Text read continuation cursor has an invalid encoding or byte position.");
			return false;
		}
#if PLATFORM_TCHAR_IS_UTF8CHAR
		if (OutEncoding == EStreamTextEncoding::LegacySingleByte)
		{
			OutError = TEXT("Legacy single-byte text is not supported on this platform.");
			return false;
		}
#endif
		OutOffset = Values[2];
		OutLine = static_cast<int32>(Values[3]);
		bOutMidLine = Values[5] != 0;
		return true;
	}

	// Preserve the no-BOM line-based encoding decision before returning any part of a long line.
	// This lookahead uses bounded memory, but may scan the rest of that line on its first page.
	bool DetectLongLineEncoding(FArchive& Archive, const TArray<uint8>& Prefix, int64 NextSourceByte, TFunctionRef<bool()> IsCancellationRequested, EStreamTextEncoding& Encoding, FString& OutError, FTextReadStatistics* Statistics)
	{
		if (Encoding != EStreamTextEncoding::UndeterminedNoByteOrderMark)
		{
			return true;
		}
		const int64 SavedOffset = Archive.Tell();
		ON_SCOPE_EXIT { Archive.Seek(SavedOffset); };
		FUtf8ValidationState State;
		bool bValidUtf8 = ValidateUtf8Bytes(Prefix, State);
		bool bNonAscii = false;
		for (const uint8 Byte : Prefix) { bNonAscii |= Byte >= 0x80; }
		Archive.Seek(NextSourceByte);
		TArray<uint8> Buffer;
		bool bEndOfLine = false;
		while (!bEndOfLine && Archive.Tell() < Archive.TotalSize())
		{
			if (IsCancellationRequested()) { OutError = TEXT("Text read was canceled."); return false; }
			const int64 Count = FMath::Min<int64>(FileReadBufferBytes, Archive.TotalSize() - Archive.Tell());
			if (Statistics) { Statistics->SourceBytesRead += Count; Statistics->EncodingLookaheadBytes += Count; }
			if (!ReadArchiveBytes(Archive, Buffer, Count))
			{
				OutError = TEXT("Could not read text while determining its encoding.");
				return false;
			}
			for (const uint8 Byte : Buffer)
			{
				bNonAscii |= Byte >= 0x80;
				bValidUtf8 = bValidUtf8 && ValidateUtf8Bytes(MakeArrayView(&Byte, 1), State);
				if (Byte == '\n') { bEndOfLine = true; break; }
			}
		}
		if (bNonAscii)
		{
			Encoding = bValidUtf8 && State.RemainingContinuationBytes == 0 ? EStreamTextEncoding::Utf8 : EStreamTextEncoding::LegacySingleByte;
#if PLATFORM_TCHAR_IS_UTF8CHAR
			if (Encoding == EStreamTextEncoding::LegacySingleByte) { OutError = TEXT("File is not valid UTF-8."); return false; }
#endif
		}
		else { Encoding = EStreamTextEncoding::AsciiLine; }
		return true;
	}

	bool AccumulateTextReadCosts(FArchive& Archive, const TArray<uint8>& Prefix, int32& CostedBytes, int64 NextSourceByte,
		EStreamTextEncoding& Encoding, const FString& FullPath, TFunctionRef<bool()> IsCancellationRequested,
		FTextReadCosts& Costs, FString& OutError, FTextReadStatistics* Statistics)
	{
		if (Encoding == EStreamTextEncoding::UndeterminedNoByteOrderMark)
		{
			bool bNonAscii = false;
			for (int32 Index = CostedBytes; Index < Prefix.Num(); ++Index) { bNonAscii |= Prefix[Index] >= 0x80; }
			// ASCII costs are identical under either no-BOM interpretation. Resolve only when
			// non-ASCII bytes require it; partial-page finalization still resolves the cursor encoding.
			if (bNonAscii && !DetectLongLineEncoding(Archive, Prefix, NextSourceByte, IsCancellationRequested, Encoding, OutError, Statistics)) { return false; }
		}
		const int32 CodeUnitBytes = Encoding == EStreamTextEncoding::Utf16LittleEndian || Encoding == EStreamTextEncoding::Utf16BigEndian ? sizeof(UTF16CHAR) : 1;
		TArray<uint8> Chunk;
		Chunk.Append(Prefix.GetData() + CostedBytes, Prefix.Num() - CostedBytes);
		if (Encoding == EStreamTextEncoding::Utf8 || Encoding == EStreamTextEncoding::Utf8WithByteOrderMark || Encoding == EStreamTextEncoding::AsciiLine)
		{
			FUtf8ValidationState State;
			if (!ValidateUtf8Bytes(Chunk, State)) { OutError = TEXT("File is not valid UTF-8."); return false; }
			if (State.RemainingContinuationBytes > 0)
			{
				int32 End = Chunk.Num() - 1;
				while ((Chunk[End] & 0xc0) == 0x80) { --End; }
				Chunk.SetNum(End);
			}
		}
		else if (CodeUnitBytes == 2 && !Chunk.IsEmpty())
		{
			const int32 End = Chunk.Num() - 2;
			const uint16 Last = Encoding == EStreamTextEncoding::Utf16LittleEndian ? Chunk[End] | (Chunk[End + 1] << 8) : (Chunk[End] << 8) | Chunk[End + 1];
			if (Last >= 0xd800 && Last <= 0xdbff) { Chunk.SetNum(End); }
		}
		if (!Chunk.IsEmpty())
		{
			FString Decoded;
			if (Statistics) { Statistics->SourceBytesDecoded += Chunk.Num(); }
			if (!DecodeStreamLine(Chunk, Encoding, FullPath, Decoded, OutError)) { return false; }
			for (int32 Index = 0; Index < Decoded.Len(); Index += TextCharacterUnits(Decoded, Index)) { Costs.Add(static_cast<uint32>(Decoded[Index]), IsTextReadNoncharacter(Decoded, Index)); }
			CostedBytes += Chunk.Num();
		}
		return true;
	}

	bool TryReadTextFileRange(const FString& FullPath, int32 FirstLine, int32 MaximumLines, const FString& ContinuationCursor, TFunctionRef<bool()> IsCancellationRequested, FFileSystemTextReadResult& OutResult, FString& OutError, int32 MaximumResponseCharacters, FTextReadStatistics* Statistics)
	{
		OutResult = {};
		if (Statistics) { *Statistics = {}; }
		bool bSucceeded = false;
		ON_SCOPE_EXIT { if (!bSucceeded) { OutResult = {}; } };
		TUniquePtr<FArchive> Archive(IFileManager::Get().CreateFileReader(*FullPath));
		if (!Archive) { OutError = FString::Printf(TEXT("Could not read '%s'."), *FullPath); return false; }
		const int64 FileBytes = Archive->TotalSize();
		const int64 ModifiedTicks = IFileManager::Get().GetTimeStamp(*FullPath).GetTicks();
		EStreamTextEncoding Encoding;
		int64 BomBytes = 0;
		if (Statistics) { Statistics->SourceBytesRead += FMath::Min<int64>(FileBytes, 3); }
		if (!DetectStreamTextEncoding(*Archive, FullPath, Encoding, BomBytes, OutError)) { return false; }
		int64 SourceOffset = BomBytes;
		int32 CurrentLine = 1;
		bool bStartsMidLine = false;
		if (!ContinuationCursor.IsEmpty())
		{
			if (!ParseTextReadCursor(ContinuationCursor, FullPath, FileBytes, ModifiedTicks, BomBytes, Encoding, SourceOffset, CurrentLine, Encoding, bStartsMidLine, OutError)) { return false; }
			FirstLine = CurrentLine;
		}
		// A hard source-memory bound only. Incremental decoded response costs stop staging earlier.
		const int32 CompleteSourceBytes = 4 * MaximumResponseCharacters + sizeof(UTF16CHAR);
		const int32 SourceFragmentBytes = CompleteSourceBytes;
		Archive->Seek(SourceOffset);
		const int32 CodeUnitBytes = Encoding == EStreamTextEncoding::Utf16LittleEndian || Encoding == EStreamTextEncoding::Utf16BigEndian ? sizeof(UTF16CHAR) : 1;
		TArray<uint8> Buffer;
		TArray<uint8> SelectedLineBytes;
		FUtf8ValidationState SkippedLineUtf8State;
		bool bSkippedLineIsValidUtf8 = true;
		bool bSkippedLineContainsNonAscii = false;
		int32 ReturnedLineCount = 0;
		FTextReadCosts ReturnedCosts;
		int64 SelectedLineStart = SourceOffset;
		bool bStopReading = false;
		bool bReadFailed = false;
		FTextReadCosts StagedCosts;
		int32 CostedSourceBytes = 0;
		int32 EscapeLimitedSourceBytes = MAX_int32;
		int32 StagingBudget = 0;
		auto ResetStagingCosts = [&]()
		{
			StagedCosts = ReturnedCosts;
			CostedSourceBytes = 0;
			EscapeLimitedSourceBytes = MAX_int32;
			FFileSystemTextReadResult Metadata;
			Metadata.FirstLine = ReturnedLineCount == 0 ? FMath::Max(CurrentLine, FirstLine) : OutResult.FirstLine;
			Metadata.LastLine = CurrentLine;
			// Use the shortest possible metadata so staging does not underfill a deliverable page.
			Metadata.bTruncated = Metadata.bStartsMidLine = Metadata.bEndsMidLine = true;
			if (FileBytes - SelectedLineStart > CompleteSourceBytes)
			{
				Metadata.NextCursor = MakeTextReadCursor(FullPath, FileBytes, ModifiedTicks, SelectedLineStart, CurrentLine, Encoding, true);
			}
			// A bounded EOF candidate may omit its cursor, including after skipped lines.
			StagingBudget = MaximumResponseCharacters - GetTextReadResponseCharacters(Metadata);
		};
		ResetStagingCosts();
		auto UpdateStagingCosts = [&](int64 NextSourceByte)
		{
			if (!AccumulateTextReadCosts(*Archive, SelectedLineBytes, CostedSourceBytes, NextSourceByte, Encoding, FullPath, IsCancellationRequested, StagedCosts, OutError, Statistics)) { return false; }
			if (CostedSourceBytes > 0 && StagedCosts.ResponseCharacters() > StagingBudget)
			{
				EscapeLimitedSourceBytes = FMath::Min(EscapeLimitedSourceBytes, CostedSourceBytes - CodeUnitBytes);
			}
			return true;
		};
		auto ContinueAt = [&](int64 Offset, int32 Line, bool bMidLine)
		{
			OutResult.bTruncated = true;
			OutResult.NextCursor = MakeTextReadCursor(FullPath, FileBytes, ModifiedTicks, Offset, Line, Encoding, bMidLine);
		};
		// Before shortening a complete line for cursor space, try the entire bounded EOF tail.
		// A failed fit leaves the ordinary pagination decision and its source position intact.
		auto TryCompleteTail = [&](const FString& Line, int64 NextSourceByte)
		{
			if (FileBytes - SelectedLineStart > CompleteSourceBytes || ReturnedLineCount + 1 >= MaximumLines) { return false; }
			FFileSystemTextReadResult Candidate = OutResult;
			if (ReturnedLineCount == 0) { Candidate.FirstLine = CurrentLine; Candidate.bStartsMidLine = bStartsMidLine; }
			Candidate.LastLine = CurrentLine;
			FTextReadCosts Costs = ReturnedCosts;
			auto AppendCandidateLine = [&](const FString& Decoded)
			{
				for (int32 Index = 0; Index < Decoded.Len(); Index += TextCharacterUnits(Decoded, Index)) { Costs.Add(static_cast<uint32>(Decoded[Index]), IsTextReadNoncharacter(Decoded, Index)); }
				FFileSystemTextReadResult CandidateMetadata;
				CandidateMetadata.FirstLine = Candidate.FirstLine;
				CandidateMetadata.LastLine = Candidate.LastLine;
				CandidateMetadata.bStartsMidLine = Candidate.bStartsMidLine;
				if (Costs.ResponseCharacters() > MaximumResponseCharacters - GetTextReadResponseCharacters(CandidateMetadata)) { return false; }
				Candidate.Contents += Decoded;
				return true;
			};
			if (!AppendCandidateLine(Line)) { return false; }
			if (Statistics) { ++Statistics->CompleteTailProbes; }
			const int64 SavedPosition = Archive->Tell();
			ON_SCOPE_EXIT { Archive->Seek(SavedPosition); };
			Archive->Seek(NextSourceByte);
			TArray<uint8> TailBuffer, TailLine;
			EStreamTextEncoding TailEncoding = Encoding == EStreamTextEncoding::AsciiLine ? EStreamTextEncoding::UndeterminedNoByteOrderMark : Encoding;
			int32 CandidateLineCount = ReturnedLineCount + 1;
			int32 CostedTailBytes = 0;
			FTextReadCosts ProbeCosts = Costs;
			while (Archive->Tell() < FileBytes)
			{
				if (IsCancellationRequested()) { OutError = TEXT("Text read was canceled."); bReadFailed = true; bStopReading = true; return false; }
				FFileSystemTextReadResult ProbeMetadata;
				ProbeMetadata.FirstLine = Candidate.FirstLine;
				ProbeMetadata.LastLine = Candidate.LastLine;
				ProbeMetadata.bStartsMidLine = Candidate.bStartsMidLine;
				const int32 ProbeBudget = MaximumResponseCharacters - GetTextReadResponseCharacters(ProbeMetadata);
				int32 ChunkBytes = FMath::Clamp(FMath::Max(0, ProbeBudget - ProbeCosts.ResponseCharacters()) / 7, 4, TextReadStagingChunkBytes);
				ChunkBytes -= ChunkBytes % CodeUnitBytes;
				const int64 BufferStart = Archive->Tell();
				const int64 Count = FMath::Min<int64>(ChunkBytes, FileBytes - BufferStart);
				if (Statistics) { Statistics->SourceBytesRead += Count; Statistics->EofProbeBytesRead += Count; }
				if (!ReadArchiveBytes(*Archive, TailBuffer, Count)) { OutError = TEXT("Could not read complete text tail."); bReadFailed = true; bStopReading = true; return false; }
				for (int32 Index = 0; Index < TailBuffer.Num(); Index += CodeUnitBytes)
				{
					TailLine.Append(TailBuffer.GetData() + Index, CodeUnitBytes);
					const uint16 Unit = CodeUnitBytes == 1 ? TailBuffer[Index] : TailEncoding == EStreamTextEncoding::Utf16LittleEndian
						? static_cast<uint16>(TailBuffer[Index] | (TailBuffer[Index + 1] << 8)) : static_cast<uint16>((TailBuffer[Index] << 8) | TailBuffer[Index + 1]);
					const int64 NextByte = BufferStart + Index + CodeUnitBytes;
					if (Unit == TEXT('\n') || NextByte == FileBytes)
					{
						if (IsCancellationRequested()) { OutError = TEXT("Text read was canceled."); bReadFailed = true; bStopReading = true; return false; }
						if (CandidateLineCount >= MaximumLines || Candidate.LastLine == MAX_int32) { return false; }
						FString Decoded, DecodeError;
						// Invalid speculative text must not discard an otherwise valid earlier page.
						if (Statistics) { Statistics->SourceBytesDecoded += TailLine.Num(); }
						if (!DecodeStreamLine(TailLine, TailEncoding, FullPath, Decoded, DecodeError)) { return false; }
						++Candidate.LastLine;
						++CandidateLineCount;
						if (!AppendCandidateLine(Decoded)) { return false; }
						TailLine.Reset();
						CostedTailBytes = 0;
						ProbeCosts = Costs;
						if (TailEncoding == EStreamTextEncoding::AsciiLine) { TailEncoding = EStreamTextEncoding::UndeterminedNoByteOrderMark; }
					}
					else if (TailLine.Num() - CostedTailBytes >= TextReadStagingChunkBytes || Index + CodeUnitBytes == TailBuffer.Num())
					{
						FString ProbeError;
						if (!AccumulateTextReadCosts(*Archive, TailLine, CostedTailBytes, NextByte, TailEncoding, FullPath, IsCancellationRequested, ProbeCosts, ProbeError, Statistics))
						{
							if (Archive->IsError() || ProbeError == TEXT("Text read was canceled.")) { OutError = MoveTemp(ProbeError); bReadFailed = true; bStopReading = true; }
							return false;
						}
						if (ProbeCosts.ResponseCharacters() > ProbeBudget) { return false; }
					}
				}
			}
			OutResult = MoveTemp(Candidate);
			ReturnedCosts = Costs;
			SelectedLineBytes.Reset();
			bStopReading = true;
			return true;
		};
		auto FinishSelectedLine = [&](bool bComplete, int64 NextSourceByte)
		{
			if (!bComplete)
			{
				if (!DetectLongLineEncoding(*Archive, SelectedLineBytes, NextSourceByte, IsCancellationRequested, Encoding, OutError, Statistics)) { bReadFailed = true; bStopReading = true; return; }
				if (Encoding == EStreamTextEncoding::Utf8 || Encoding == EStreamTextEncoding::Utf8WithByteOrderMark || Encoding == EStreamTextEncoding::AsciiLine)
				{
					FUtf8ValidationState State;
					if (!ValidateUtf8Bytes(SelectedLineBytes, State)) { OutError = TEXT("File is not valid UTF-8."); bReadFailed = true; bStopReading = true; return; }
					if (State.RemainingContinuationBytes > 0)
					{
						int32 End = SelectedLineBytes.Num() - 1;
						while ((SelectedLineBytes[End] & 0xc0) == 0x80) { --End; }
						SelectedLineBytes.SetNum(End);
					}
				}
				else if (CodeUnitBytes == 2)
				{
					const int32 End = SelectedLineBytes.Num() - 2;
					const uint16 Last = Encoding == EStreamTextEncoding::Utf16LittleEndian ? SelectedLineBytes[End] | (SelectedLineBytes[End + 1] << 8) : (SelectedLineBytes[End] << 8) | SelectedLineBytes[End + 1];
					if (Last >= 0xd800 && Last <= 0xdbff) { SelectedLineBytes.SetNum(End); }
				}
			}
			FString Line;
			if (Statistics) { Statistics->SourceBytesDecoded += SelectedLineBytes.Num(); }
			if (!DecodeStreamLine(SelectedLineBytes, Encoding, FullPath, Line, OutError)) { bReadFailed = true; bStopReading = true; return; }
			FFileSystemTextReadResult Metadata;
			Metadata.FirstLine = ReturnedLineCount == 0 ? CurrentLine : OutResult.FirstLine;
			Metadata.LastLine = CurrentLine;
			// Reserve the longest continuation in this fragment. False bools are longest too.
			// This costs only a few spare characters, without serializing the page for every code point.
			Metadata.NextCursor = MakeTextReadCursor(FullPath, FileBytes, ModifiedTicks, NextSourceByte, CurrentLine == MAX_int32 ? CurrentLine : CurrentLine + 1, Encoding, true);
			const int32 PartialBudget = MaximumResponseCharacters - GetTextReadResponseCharacters(Metadata);
			if (bComplete && NextSourceByte == FileBytes) { Metadata.NextCursor.Reset(); }
			const int32 CompleteBudget = MaximumResponseCharacters - GetTextReadResponseCharacters(Metadata);
			FTextReadCosts CandidateCosts = ReturnedCosts;
			int32 SourceBytes = 0;
			const int32 PrefixCharacters = FindTextReadPrefix(SelectedLineBytes, Line, Encoding, PartialBudget, CompleteBudget, CandidateCosts, SourceBytes);
			if (PrefixCharacters < Line.Len() && bComplete && NextSourceByte < FileBytes)
			{
				if (TryCompleteTail(Line, NextSourceByte) || bReadFailed) { return; }
			}
			const bool bPartial = !bComplete || PrefixCharacters < Line.Len();
			if (PrefixCharacters < Line.Len() && ReturnedLineCount > 0)
			{
				ContinueAt(SelectedLineStart, CurrentLine, false);
				bStopReading = true;
				return;
			}
			if (PrefixCharacters == 0 && !Line.IsEmpty())
			{
				OutError = TEXT("MaximumResponseCharacters is too small for the response metadata, cursor, and one complete character or CRLF pair.");
				bReadFailed = true;
				bStopReading = true;
				return;
			}
			Line.LeftInline(PrefixCharacters);
			if (ReturnedLineCount == 0) { OutResult.FirstLine = CurrentLine; OutResult.bStartsMidLine = bStartsMidLine; }
			OutResult.Contents += Line;
			OutResult.LastLine = CurrentLine;
			ReturnedCosts = CandidateCosts;
			++ReturnedLineCount;
			if (bPartial)
			{
				OutResult.bEndsMidLine = true;
				ContinueAt(SelectedLineStart + SourceBytes, CurrentLine, true);
				bStopReading = true;
			}
			SelectedLineBytes.Reset();
		};

		while (!bStopReading && Archive->Tell() < FileBytes)
		{
			if (IsCancellationRequested()) { OutError = TEXT("Text read was canceled."); return false; }
			const int64 BufferStart = Archive->Tell();
			// Limit speculative read-ahead. Actual decoded costs, including representation switches,
			// determine the stopping point; this chunk-size heuristic never determines page contents.
			const int32 RemainingCharacters = FMath::Max(0, StagingBudget - StagedCosts.ResponseCharacters());
			int64 ReadBufferBytes = CurrentLine < FirstLine ? FileReadBufferBytes : FMath::Clamp(RemainingCharacters / 7, 4, TextReadStagingChunkBytes);
			ReadBufferBytes -= ReadBufferBytes % CodeUnitBytes;
			const int64 BytesToRead = FMath::Min<int64>(ReadBufferBytes, FileBytes - BufferStart);
			if (Statistics) { Statistics->SourceBytesRead += BytesToRead; }
			if (BytesToRead % CodeUnitBytes != 0 || !ReadArchiveBytes(*Archive, Buffer, BytesToRead)) { OutError = FString::Printf(TEXT("Could not read '%s'."), *FullPath); return false; }
			for (int32 ByteIndex = 0; ByteIndex < Buffer.Num() && !bStopReading; ByteIndex += CodeUnitBytes)
			{
				const int64 Position = BufferStart + ByteIndex;
				if (CurrentLine >= FirstLine && ReturnedLineCount >= MaximumLines) { ContinueAt(Position, CurrentLine, false); bStopReading = true; break; }
				const bool bSelectedLine = CurrentLine >= FirstLine;
				if (!bSelectedLine && Encoding == EStreamTextEncoding::UndeterminedNoByteOrderMark)
				{
					bSkippedLineContainsNonAscii |= Buffer[ByteIndex] >= 0x80;
					bSkippedLineIsValidUtf8 = bSkippedLineIsValidUtf8 && ValidateUtf8Bytes(MakeArrayView(Buffer.GetData() + ByteIndex, 1), SkippedLineUtf8State);
				}
				if (bSelectedLine) { SelectedLineBytes.Append(Buffer.GetData() + ByteIndex, CodeUnitBytes); }
				const uint16 CodeUnit = CodeUnitBytes == 1 ? Buffer[ByteIndex] : Encoding == EStreamTextEncoding::Utf16LittleEndian ? static_cast<uint16>(Buffer[ByteIndex] | (Buffer[ByteIndex + 1] << 8)) : static_cast<uint16>((Buffer[ByteIndex] << 8) | Buffer[ByteIndex + 1]);
				if (CodeUnit == TEXT('\n'))
				{
					if (!bSelectedLine && Encoding == EStreamTextEncoding::UndeterminedNoByteOrderMark)
					{
						if (bSkippedLineContainsNonAscii)
						{
							Encoding = bSkippedLineIsValidUtf8 && SkippedLineUtf8State.RemainingContinuationBytes == 0 ? EStreamTextEncoding::Utf8 : EStreamTextEncoding::LegacySingleByte;
#if PLATFORM_TCHAR_IS_UTF8CHAR
							if (Encoding == EStreamTextEncoding::LegacySingleByte) { OutError = FString::Printf(TEXT("File '%s' is not valid UTF-8."), *FullPath); return false; }
#endif
						}
						SkippedLineUtf8State = {};
						bSkippedLineIsValidUtf8 = true;
						bSkippedLineContainsNonAscii = false;
					}
					if (bSelectedLine) { FinishSelectedLine(true, Position + CodeUnitBytes); if (bStopReading) { break; } }
					if (CurrentLine == MAX_int32)
					{
						if (Position + CodeUnitBytes < FileBytes) { OutError = TEXT("Text file exceeds the supported line-number range."); return false; }
						bStopReading = true;
						break;
					}
					if (Encoding == EStreamTextEncoding::AsciiLine) { Encoding = EStreamTextEncoding::UndeterminedNoByteOrderMark; }
					++CurrentLine;
					SelectedLineStart = Position + CodeUnitBytes;
					ResetStagingCosts();
				}
				else if (bSelectedLine)
				{
					if (SelectedLineBytes.Num() - CostedSourceBytes >= TextReadStagingChunkBytes || ByteIndex + CodeUnitBytes == Buffer.Num())
					{
						if (!UpdateStagingCosts(Position + CodeUnitBytes)) { return false; }
					}
					const int32 SourceLimit = FMath::Min(SourceFragmentBytes, EscapeLimitedSourceBytes);
					if (SelectedLineBytes.Num() <= SourceLimit) { continue; }
					const bool bAtEnd = Position + CodeUnitBytes == FileBytes;
					// Defer at most one code unit to keep a possible CRLF pair together.
					if (CodeUnit == TEXT('\r') && !bAtEnd)
					{
						if (SelectedLineBytes.Num() <= SourceLimit + CodeUnitBytes) { continue; }
						SelectedLineBytes.SetNum(SelectedLineBytes.Num() - CodeUnitBytes);
						FinishSelectedLine(false, Position);
					}
					else { FinishSelectedLine(bAtEnd, Position + CodeUnitBytes); }
				}
			}
		}
		if (!bStopReading && !SelectedLineBytes.IsEmpty()) { FinishSelectedLine(true, FileBytes); }
		if (IFileManager::Get().FileSize(*FullPath) != FileBytes || IFileManager::Get().GetTimeStamp(*FullPath).GetTicks() != ModifiedTicks)
		{
			OutError = TEXT("Text file changed during the read. Restart the read without a cursor.");
			return false;
		}
		if (!bReadFailed && ReturnedCosts.bNeedsEncoding)
		{
			FString Encoded;
			const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Encoded);
			Writer->WriteValue(FStringView(OutResult.Contents));
			Writer->Close();
			// Preserve the decoded characters through the browser's TCHAR-to-UTF8 conversion.
			// Literal backslash-u text has already been escaped by the JSON writer.
			Encoded.ReplaceInline(TEXT("\ufffe"), TEXT("\\ufffe"), ESearchCase::CaseSensitive);
			Encoded.ReplaceInline(TEXT("\uffff"), TEXT("\\uffff"), ESearchCase::CaseSensitive);
			OutResult.Contents = MoveTemp(Encoded);
			OutResult.ContentsEncoding = TEXT("json-string");
		}
		if (!bReadFailed && GetTextReadResponseCharacters(OutResult) > MaximumResponseCharacters)
		{
			OutError = TEXT("MaximumResponseCharacters is too small for the serialized response.");
			return false;
		}
		bSucceeded = !bReadFailed;
		return bSucceeded;
	}

	// A failed read must remain distinct from an empty file because an edit could otherwise truncate the file.
	bool TryReadEditableTextFile(const FString& Path, FString& OutContents, FFileHelper::EEncodingOptions& OutEncoding)
	{
		OutContents.Reset();
		FString FullPath;
		if (!TryResolvePath(Path, false, FullPath))
		{
			return false;
		}
		if (IFileManager::Get().FileSize(*FullPath) > MaximumEditableTextFileBytes)
		{
			RaiseFileSystemError(FString::Printf(TEXT("File '%s' exceeds 1 MiB."), *FullPath));
			return false;
		}
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *FullPath))
		{
			RaiseFileSystemError(FString::Printf(TEXT("Could not read '%s'."), *FullPath));
			return false;
		}
		if (Bytes.Num() > MaximumEditableTextFileBytes)
		{
			RaiseFileSystemError(FString::Printf(TEXT("File '%s' exceeds 1 MiB."), *FullPath));
			return false;
		}
		const bool bUtf16BigEndian = Bytes.Num() >= 2 && Bytes[0] == 0xfe && Bytes[1] == 0xff;
		if (bUtf16BigEndian)
		{
			RaiseFileSystemError(FString::Printf(TEXT("File '%s' uses big-endian UTF-16, which this tool cannot edit without changing its encoding."), *FullPath));
			return false;
		}
		const bool bUtf16LittleEndian = Bytes.Num() >= 2 && Bytes[0] == 0xff && Bytes[1] == 0xfe;
		const bool bUTF8WithByteOrderMark = Bytes.Num() >= 3 && Bytes[0] == 0xef && Bytes[1] == 0xbb && Bytes[2] == 0xbf;
		if (bUtf16LittleEndian && (Bytes.Num() - 2) % sizeof(UTF16CHAR) != 0)
		{
			RaiseFileSystemError(FString::Printf(TEXT("File '%s' contains incomplete UTF-16 text."), *FullPath));
			return false;
		}
		if (bUTF8WithByteOrderMark && !IsValidUtf8(MakeArrayView(Bytes).RightChop(3)))
		{
			RaiseFileSystemError(FString::Printf(TEXT("File '%s' is not valid UTF-8."), *FullPath));
			return false;
		}
		if (bUtf16LittleEndian || bUTF8WithByteOrderMark)
		{
			FFileHelper::BufferToString(OutContents, Bytes.GetData(), Bytes.Num());
			OutEncoding = bUtf16LittleEndian ? FFileHelper::EEncodingOptions::ForceUnicode : FFileHelper::EEncodingOptions::ForceUTF8;
			return true;
		}
		if (Bytes.IsEmpty())
		{
			OutEncoding = FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM;
			return true;
		}
		const FUTF8ToTCHAR UTF8(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
		const FTCHARToUTF8 RoundTrip(UTF8.Get(), UTF8.Length());
		const bool bValidUTF8 = RoundTrip.Length() == Bytes.Num() && FMemory::Memcmp(RoundTrip.Get(), Bytes.GetData(), Bytes.Num()) == 0;
		if (bValidUTF8)
		{
			OutContents = FString::ConstructFromPtrSize(UTF8.Get(), UTF8.Length());
			OutEncoding = FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM;
			return true;
		}
#if PLATFORM_TCHAR_IS_UTF8CHAR
		RaiseFileSystemError(FString::Printf(TEXT("File '%s' is not valid UTF-8."), *FullPath));
		return false;
#else
		OutContents.Reserve(Bytes.Num());
		for (const uint8 Byte : Bytes)
		{
			OutContents.AppendChar(static_cast<TCHAR>(Byte));
		}
		OutEncoding = FFileHelper::EEncodingOptions::ForceAnsi;
		return true;
#endif
	}

	int32 EditLinesInSnapshot(const FString& Path, const FString& Contents, FFileHelper::EEncodingOptions Encoding, int32 FirstLine, int32 LastLine, const FString& NewText, EFileSystemEditMode EditMode)
	{
		if (EditMode != EFileSystemEditMode::Replace && EditMode != EFileSystemEditMode::InsertBefore && EditMode != EFileSystemEditMode::InsertAfter)
		{
			RaiseFileSystemError(TEXT("EditMode is invalid."));
			return -1;
		}

		const int32 LineCount = CountLines(Contents);
		if (FirstLine < 1 || FirstLine > LineCount)
		{
			RaiseFileSystemError(FString::Printf(TEXT("FirstLine %d is out of range for a file of %d lines."), FirstLine, LineCount));
			return -1;
		}
		if (LastLine < FirstLine || LastLine > LineCount)
		{
			RaiseFileSystemError(FString::Printf(TEXT("LastLine %d is out of range for FirstLine %d in a file of %d lines."), LastLine, FirstLine, LineCount));
			return -1;
		}

		const TArray<int32> LineStarts = FindLineStarts(Contents);
		const int32 SelectionStartOffset = LineStarts[FirstLine - 1];
		const int32 SelectionEndOffset = LineStarts.IsValidIndex(LastLine) ? LineStarts[LastLine] : Contents.Len();
		const int32 StartOffset = EditMode == EFileSystemEditMode::InsertAfter ? SelectionEndOffset : SelectionStartOffset;
		const int32 EndOffset = EditMode == EFileSystemEditMode::Replace ? SelectionEndOffset : StartOffset;

		const TCHAR* LineEnding = DetectLineEnding(Contents);
		FString Replacement = ConvertLineEndings(NewText, LineEnding);
		const bool bAppendingAfterUnterminatedLine = EditMode == EFileSystemEditMode::InsertAfter && StartOffset == Contents.Len() && !Contents.EndsWith(TEXT("\n"), ESearchCase::CaseSensitive) && !Replacement.IsEmpty();
		if (bAppendingAfterUnterminatedLine)
		{
			Replacement = LineEnding + Replacement;
		}
		const bool bNeedsTrailingEnding = !Replacement.IsEmpty() && (EndOffset < Contents.Len() || Contents.EndsWith(TEXT("\n"), ESearchCase::CaseSensitive));
		if (bNeedsTrailingEnding && !Replacement.EndsWith(LineEnding, ESearchCase::CaseSensitive))
		{
			Replacement += LineEnding;
		}

		const FString Updated = Contents.Left(StartOffset) + Replacement + Contents.RightChop(EndOffset);
		return TryWriteEditedText(Path, Contents, Updated, Encoding) ? CountLines(Updated) : -1;
	}
}

UToolCallAsyncResultFileSystemTextRead* UFileSystemToolset::ReadTextFile(const FString& Path, int32 FirstLine, int32 MaximumLines, const FString& ContinuationCursor, int32 MaximumResponseCharacters)
{
	using namespace UE::AsyncFunctionResult;

	if (MaximumResponseCharacters < 1 || MaximumResponseCharacters > UE::FileSystemToolset::Private::DefaultTextReadResponseCharacters)
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemTextRead>(TEXT("FileSystemToolset: MaximumResponseCharacters must be from 1 through 80000."));
	}
	if (ContinuationCursor.IsEmpty() && FirstLine < 1)
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemTextRead>(TEXT("FileSystemToolset: FirstLine must be at least 1."));
	}
	if (MaximumLines < 1 || MaximumLines > UE::FileSystemToolset::Private::MaximumReadLineCount)
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemTextRead>(FString::Printf(TEXT("FileSystemToolset: MaximumLines must be from 1 through %d."), UE::FileSystemToolset::Private::MaximumReadLineCount));
	}
	FString FullPath;
	if (!UE::FileSystemToolset::Private::TryResolvePath(Path, false, FullPath))
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemTextRead>(TEXT("FileSystemToolset: Path is invalid."));
	}
	TSharedPtr<UE::FileSystemToolset::Private::FTrackedAsyncWork, ESPMode::ThreadSafe> Work = UE::FileSystemToolset::Private::BeginTrackedAsyncWork();
	if (!Work.IsValid())
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemTextRead>(TEXT("FileSystemToolset: File system work is shutting down."));
	}
	UToolCallAsyncResultFileSystemTextRead* Result = NewObject<UToolCallAsyncResultFileSystemTextRead>();
	TSharedRef<TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead>, ESPMode::ThreadSafe> StrongResult = MakeShared<TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead>, ESPMode::ThreadSafe>(Result);
	Async(EAsyncExecution::ThreadPool, [FullPath = MoveTemp(FullPath), FirstLine, MaximumLines, ContinuationCursor, MaximumResponseCharacters, StrongResult, Work = MoveTemp(Work)]()
	{
		FFileSystemTextReadResult TextRead;
		FString Error;
		const bool bSucceeded = UE::FileSystemToolset::Private::TryReadTextFileRange(FullPath, FirstLine, MaximumLines, ContinuationCursor, [StrongResult, Work]() { return (*StrongResult)->IsCanceled() || Work->IsCancellationRequested(); }, TextRead, Error, MaximumResponseCharacters);
		AsyncTask(ENamedThreads::GameThread, [StrongResult, Work, TextRead = MoveTemp(TextRead), Error = MoveTemp(Error), bSucceeded]() mutable
		{
			if ((*StrongResult)->IsCanceled() || Work->IsCancellationRequested())
			{
				UE::FileSystemToolset::Private::SetAsyncError(**StrongResult, TEXT("Text read was canceled."));
			}
			else if (bSucceeded)
			{
				(*StrongResult)->SetValue(TextRead);
			}
			else
			{
				UE::FileSystemToolset::Private::SetAsyncError(**StrongResult, Error);
			}
		});
	});
	return Result;
}

bool UFileSystemToolset::WriteTextFile(const FString& Path, const FString& Contents, bool bOverwrite)
{
	return UE::FileSystemToolset::Private::TryWriteTextFile(Path, Contents, bOverwrite, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

int32 UFileSystemToolset::EditTextByAnchor(const FString& Path, const FString& AnchorText, const FString& NewText, EFileSystemEditMode EditMode)
{
	if (EditMode != EFileSystemEditMode::Replace && EditMode != EFileSystemEditMode::InsertBefore && EditMode != EFileSystemEditMode::InsertAfter)
	{
		UE::FileSystemToolset::Private::RaiseFileSystemError(TEXT("EditMode is invalid."));
		return -1;
	}
	if (AnchorText.IsEmpty())
	{
		UE::FileSystemToolset::Private::RaiseFileSystemError(TEXT("AnchorText must not be empty."));
		return -1;
	}

	FString Contents;
	FFileHelper::EEncodingOptions Encoding;
	if (!UE::FileSystemToolset::Private::TryReadEditableTextFile(Path, Contents, Encoding))
	{
		return -1;
	}
	const TCHAR* LineEnding = UE::FileSystemToolset::Private::DetectLineEnding(Contents);

	int32 FirstIndex = INDEX_NONE;
	FString Anchor = AnchorText;
	int32 Occurrences = UE::FileSystemToolset::Private::CountOccurrences(Contents, Anchor, FirstIndex);
	if (Occurrences == 0 && AnchorText.Contains(TEXT("\n"), ESearchCase::CaseSensitive))
	{
		const FString NormalizedAnchor = UE::FileSystemToolset::Private::ConvertLineEndings(AnchorText, LineEnding);
		if (NormalizedAnchor != AnchorText)
		{
			Anchor = NormalizedAnchor;
			Occurrences = UE::FileSystemToolset::Private::CountOccurrences(Contents, Anchor, FirstIndex);
		}
		if (Occurrences == 0)
		{
			const FString OppositeAnchor = UE::FileSystemToolset::Private::ConvertLineEndings(AnchorText, UE::FileSystemToolset::Private::OppositeLineEnding(LineEnding));
			if (OppositeAnchor != AnchorText && OppositeAnchor != NormalizedAnchor)
			{
				Anchor = OppositeAnchor;
				Occurrences = UE::FileSystemToolset::Private::CountOccurrences(Contents, Anchor, FirstIndex);
			}
		}
	}

	if (Occurrences == 0)
	{
		UE::FileSystemToolset::Private::RaiseFileSystemError(TEXT("AnchorText was not found."));
		return -1;
	}
	// Reject multiple matches because the caller did not select one.
	if (Occurrences > 1)
	{
		UE::FileSystemToolset::Private::RaiseFileSystemError(FString::Printf(TEXT("AnchorText matches %d places. Extend it until it is unique."), Occurrences));
		return -1;
	}

	if (EditMode == EFileSystemEditMode::Replace)
	{
		const FString Updated = Contents.Left(FirstIndex) + UE::FileSystemToolset::Private::ConvertLineEndings(NewText, LineEnding) + Contents.RightChop(FirstIndex + Anchor.Len());
		if (!UE::FileSystemToolset::Private::TryWriteEditedText(Path, Contents, Updated, Encoding))
		{
			return -1;
		}
		return UE::FileSystemToolset::Private::CountLines(Updated);
	}

	const TArray<int32> LineStarts = UE::FileSystemToolset::Private::FindLineStarts(Contents);
	if (EditMode == EFileSystemEditMode::InsertBefore)
	{
		const int32 AnchorLine = UE::FileSystemToolset::Private::LineForOffset(LineStarts, FirstIndex);
		return UE::FileSystemToolset::Private::EditLinesInSnapshot(Path, Contents, Encoding, AnchorLine, AnchorLine, NewText, EditMode);
	}
	const int32 AnchorLine = UE::FileSystemToolset::Private::LineForOffset(LineStarts, FirstIndex + Anchor.Len() - 1);
	return UE::FileSystemToolset::Private::EditLinesInSnapshot(Path, Contents, Encoding, AnchorLine, AnchorLine, NewText, EditMode);
}

int32 UFileSystemToolset::EditTextByLineRange(const FString& Path, int32 FirstLine, int32 LastLine, const FString& NewText, EFileSystemEditMode EditMode)
{
	FString Contents;
	FFileHelper::EEncodingOptions Encoding;
	if (!UE::FileSystemToolset::Private::TryReadEditableTextFile(Path, Contents, Encoding))
	{
		return -1;
	}
	return UE::FileSystemToolset::Private::EditLinesInSnapshot(Path, Contents, Encoding, FirstLine, LastLine, NewText, EditMode);
}

