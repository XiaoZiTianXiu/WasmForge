// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "FileSystemToolset.h"
#include "FileSystemToolsetUtils.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/StringConv.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Timespan.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "JsonObjectConverter.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ToolsetRegistry/ToolsetRegistry.h"

#if PLATFORM_UNIX || PLATFORM_MAC
#include <sys/stat.h>
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::FileSystemToolset::Tests::Text
{
	static constexpr int32 LargeTextFixtureBytes = 1024 * 1024;
	const auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;

	struct FCancelAfterCompleteTailProbe
	{
		const UE::FileSystemToolset::Private::FTextReadStatistics& Statistics;

		bool operator()() const
		{
			return Statistics.CompleteTailProbes > 0;
		}
	};

	static bool WaitForAsyncCompletion(FAutomationTestBase& Test, UAsyncFunctionResult* Result)
	{
		if (!Test.TestNotNull(TEXT("Async result"), Result))
		{
			return false;
		}
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (!Result->bIsComplete && FPlatformTime::Seconds() < Deadline)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FPlatformProcess::SleepNoStats(0.001f);
		}
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		return Test.TestTrue(TEXT("Async result completed"), Result->bIsComplete);
	}

	static FFileSystemTextReadResult ReadTextFile(FAutomationTestBase& Test, const FString& Path, int32 FirstLine = 1, int32 MaximumLines = UE::FileSystemToolset::Private::DefaultReadLineCount, const FString& Cursor = FString())
	{
		TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Result(UFileSystemToolset::ReadTextFile(Path, FirstLine, MaximumLines, Cursor));
		return WaitForAsyncCompletion(Test, Result.Get()) ? Result->Value : FFileSystemTextReadResult();
	}

	static FString DecodePage(FAutomationTestBase& Test, const FFileSystemTextReadResult& Page)
	{
		if (Page.ContentsEncoding == TEXT("text")) { return Page.Contents; }
		if (!Test.TestEqual(TEXT("Recognized page encoding"), Page.ContentsEncoding, FString(TEXT("json-string")))) { return {}; }
		TArray<TSharedPtr<FJsonValue>> Values;
		const auto Reader = TJsonReaderFactory<>::Create(TEXT("[") + Page.Contents + TEXT("]"));
		if (!Test.TestTrue(TEXT("Encoded page parses as one JSON string"), FJsonSerializer::Deserialize(Reader, Values) && Values.Num() == 1 && Values[0]->Type == EJson::String)) { return {}; }
		return Values[0]->AsString();
	}

	static FString ReadAllPages(FAutomationTestBase& Test, const FString& Path, int32 MaximumLines = 1000)
	{
		FString Contents;
		FString Cursor;
		for (int32 PageIndex = 0; PageIndex < 4096; ++PageIndex)
		{
			TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Result(UFileSystemToolset::ReadTextFile(Path, 1, MaximumLines, Cursor));
			if (!WaitForAsyncCompletion(Test, Result.Get())) { return Contents; }
			Test.TestTrue(TEXT("Page read succeeds"), Result->Error.IsEmpty());
			const FFileSystemTextReadResult Page = Result->Value;
			const FString Decoded = DecodePage(Test, Page);
			Test.TestTrue(TEXT("Every complete response stays within the serialized character budget"), UE::FileSystemToolset::Private::GetTextReadResponseCharacters(Page) <= UE::FileSystemToolset::Private::DefaultTextReadResponseCharacters);
			Test.TestEqual(TEXT("Truncation has an explicit continuation"), Page.bTruncated, !Page.NextCursor.IsEmpty());
			Contents += Decoded;
			if (!Page.bTruncated) { return Contents; }
			Test.TestFalse(TEXT("A continuation page makes progress"), Page.Contents.IsEmpty());
			Test.TestTrue(TEXT("Continuation advances"), Page.NextCursor != Cursor);
			Cursor = Page.NextCursor;
		}
		Test.AddError(TEXT("Text paging did not finish within the test page limit."));
		return Contents;
	}

	static FString ReadTextFileContents(FAutomationTestBase& Test, const FString& Path)
	{
		return ReadTextFile(Test, Path).Contents;
	}
}

BEGIN_DEFINE_SPEC(FFileSystemToolsetTextSpec, "AIAssistant.Toolsets.FileSystemToolset.Text", UE::FileSystemToolset::Tests::Text::TestFlags)
	FString TemporaryDirectory;
END_DEFINE_SPEC(FFileSystemToolsetTextSpec)

void FFileSystemToolsetTextSpec::Define()
{
	BeforeEach([this]()
	{
		TemporaryDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), FGuid::NewGuid().ToString()));
		TestTrue(TEXT("Temporary directory created"), IFileManager::Get().MakeDirectory(*TemporaryDirectory, true));
	});
	AfterEach([this]()
	{
		IFileManager::Get().DeleteDirectory(*TemporaryDirectory, false, true);
		TemporaryDirectory.Reset();
	});

	Describe(TEXT("ReadTextFile"), [this]()
	{
		It("Writes and reads text files.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Nested"), TEXT("Example.txt"));
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha beta"), false));
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("alpha beta")));
			FString RelativeFilePath = FilePath;
			TestTrue(TEXT("Relative path created"), FPaths::MakePathRelativeTo(RelativeFilePath, *FPaths::ConvertRelativePathToFull(FPaths::ProjectDir())));
			TestEqual(TEXT("Default working directory contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, RelativeFilePath), FString(TEXT("alpha beta")));
		});

		It("Reads a selected line range.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("RangeRead.txt"));
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\r\ntwo\r\nthree\r\nfour"), false));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 2, 2);
			TestEqual(TEXT("Contents"), Result.Contents, FString(TEXT("two\r\nthree\r\n")));
			TestEqual(TEXT("First line"), Result.FirstLine, 2);
			TestEqual(TEXT("Last line"), Result.LastLine, 3);
			TestTrue(TEXT("More lines remain"), Result.bTruncated);
		});

		It("Returns an empty range after the final line.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("PastEnd.txt"));
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo\n"), false));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 3, 1);
			TestTrue(TEXT("Contents are empty"), Result.Contents.IsEmpty());
			TestEqual(TEXT("First line"), Result.FirstLine, 0);
			TestEqual(TEXT("Last line"), Result.LastLine, 0);
			TestFalse(TEXT("Result is not truncated"), Result.bTruncated);
		});

		It("Reads across the stream buffer boundary.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("BufferBoundary.txt"));
			const FString Contents = FString::ChrN(UE::FileSystemToolset::Private::FileReadBufferBytes - 1, TEXT('a')) + TEXT("\u00e9\nsecond");
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 2);
			TestEqual(TEXT("Contents"), Result.Contents, Contents);
			TestEqual(TEXT("Last line"), Result.LastLine, 2);
			TestFalse(TEXT("Result is not truncated"), Result.bTruncated);
		});

		It("Decodes only the selected no-BOM line.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("ConsistentEncoding.txt"));
			const TArray<uint8> Bytes = { 'c', 'a', 'f', 0xc3, 0xa9, '\n', 'l', 'e', 'g', 'a', 'c', 'y', 0xe9, '\n' };
			TestTrue(TEXT("File written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 1);
			TestEqual(TEXT("Selected UTF-8 line"), Result.Contents, FString(TEXT("caf\u00e9\n")));
			TestTrue(TEXT("More lines remain"), Result.bTruncated);
		});

		It("Uses the same no-BOM encoding across read ranges.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("RangeEncoding.txt"));
			const TArray<uint8> Bytes = { 0xe9, '\n', 0xc3, 0xa9, '\n' };
			TestTrue(TEXT("File written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FFileSystemTextReadResult Combined = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 2);
			const FFileSystemTextReadResult SecondLine = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 2, 1);
#if PLATFORM_TCHAR_IS_UTF8CHAR
			TestTrue(TEXT("Legacy combined read rejected"), Combined.Contents.IsEmpty());
			TestTrue(TEXT("Legacy range read rejected"), SecondLine.Contents.IsEmpty());
#else
			TestEqual(TEXT("Legacy interpretation retained"), SecondLine.Contents, FString(TEXT("\u00c3\u00a9\n")));
			TestEqual(TEXT("Range matches combined read"), SecondLine.Contents, Combined.Contents.Mid(2));
#endif
		});

		It("Rejects mixed no-BOM encodings within one range.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("MixedEncoding.txt"));
			const TArray<uint8> Bytes = { 'c', 'a', 'f', 0xc3, 0xa9, '\n', 'l', 'e', 'g', 'a', 'c', 'y', 0xe9, '\n' };
			TestTrue(TEXT("File written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 2);
			TestTrue(TEXT("Contents are empty"), Result.Contents.IsEmpty());
			TestEqual(TEXT("First line"), Result.FirstLine, 0);
			TestEqual(TEXT("Last line"), Result.LastLine, 0);
			TestFalse(TEXT("Result is not truncated"), Result.bTruncated);
		});

		It("Clears a range after a later decode failure.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("LateDecodeFailure.txt"));
			const TArray<uint8> Bytes = { 0xef, 0xbb, 0xbf, 'f', 'i', 'r', 's', 't', '\n', 's', 'e', 'c', 'o', 'n', 'd', 0xff, '\n' };
			TestTrue(TEXT("File written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 2);
			TestTrue(TEXT("Contents are empty"), Result.Contents.IsEmpty());
			TestEqual(TEXT("First line"), Result.FirstLine, 0);
			TestEqual(TEXT("Last line"), Result.LastLine, 0);
			TestFalse(TEXT("Result is not truncated"), Result.bTruncated);
		});

		It("Rejects unpaired UTF-16 surrogates.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("InvalidUtf16.txt"));
			const TArray<uint8> Bytes = { 0xff, 0xfe, 0x00, 0xd8 };
			TestTrue(TEXT("File written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath);
			TestTrue(TEXT("Contents are empty"), Result.Contents.IsEmpty());
			TestEqual(TEXT("First line"), Result.FirstLine, 0);
			TestEqual(TEXT("Last line"), Result.LastLine, 0);
			TestFalse(TEXT("Result is not truncated"), Result.bTruncated);
		});

	#if PLATFORM_TCHAR_IS_UTF8CHAR
		It("Rejects legacy single-byte text on UTF-8 TCHAR platforms.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("LegacySingleByte.txt"));
			const TArray<uint8> OriginalBytes = { 'c', 'a', 'f', 0xe9 };
			TestTrue(TEXT("Legacy single-byte file written"), FFileHelper::SaveArrayToFile(OriginalBytes, *FilePath));
			TestTrue(TEXT("Legacy single-byte file rejected"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath).IsEmpty());
		});
	#endif

		It("Reads a range from little-endian UTF-16 text.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Utf16Range.txt"));
			TestTrue(TEXT("File written"), FFileHelper::SaveStringToFile(TEXT("one\r\ntwo\r\nthree"), *FilePath, FFileHelper::EEncodingOptions::ForceUnicode));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 2, 1);
			TestEqual(TEXT("Contents"), Result.Contents, FString(TEXT("two\r\n")));
			TestEqual(TEXT("First line"), Result.FirstLine, 2);
			TestEqual(TEXT("Last line"), Result.LastLine, 2);
			TestTrue(TEXT("More lines remain"), Result.bTruncated);
		});

		It("Reads a range from big-endian UTF-16 text.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Utf16BigEndianRange.txt"));
			TestTrue(TEXT("File written"), FFileHelper::SaveStringToFile(TEXT("one\ntwo\nthree"), *FilePath, FFileHelper::EEncodingOptions::ForceUnicode));
			TArray<uint8> Bytes;
			TestTrue(TEXT("File loaded"), FFileHelper::LoadFileToArray(Bytes, *FilePath));
			for (int32 ByteIndex = 0; ByteIndex + 1 < Bytes.Num(); ByteIndex += sizeof(UTF16CHAR))
			{
				Swap(Bytes[ByteIndex], Bytes[ByteIndex + 1]);
			}
			TestTrue(TEXT("Big-endian file written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 2, 1);
			TestEqual(TEXT("Contents"), Result.Contents, FString(TEXT("two\n")));
			TestEqual(TEXT("First line"), Result.FirstLine, 2);
			TestEqual(TEXT("Last line"), Result.LastLine, 2);
			TestTrue(TEXT("More lines remain"), Result.bTruncated);
		});

		It("Skips a large unselected line.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("LargeSkippedLine.txt"));
			const FString Contents = FString::ChrN(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes + 1, TEXT('x')) + TEXT("\nselected");
			TestTrue(TEXT("File written"), FFileHelper::SaveStringToFile(Contents, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 2, 1);
			TestEqual(TEXT("Contents"), Result.Contents, FString(TEXT("selected")));
			TestEqual(TEXT("First line"), Result.FirstLine, 2);
			TestEqual(TEXT("Last line"), Result.LastLine, 2);
			TestFalse(TEXT("Result is not truncated"), Result.bTruncated);
		});

		It("Limits the default result line count.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("DefaultLineLimit.txt"));
			FString Contents;
			for (int32 LineIndex = 0; LineIndex <= UE::FileSystemToolset::Private::DefaultReadLineCount; ++LineIndex)
			{
				Contents += TEXT("line\n");
			}
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath);
			TestEqual(TEXT("First line"), Result.FirstLine, 1);
			TestEqual(TEXT("Last line"), Result.LastLine, UE::FileSystemToolset::Private::DefaultReadLineCount);
			TestTrue(TEXT("More lines remain"), Result.bTruncated);
		});

		It("Stops before the UTF-8 result limit splits a line.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("ResultByteLimit.txt"));
			const FString FirstLine = FString::ChrN(UE::FileSystemToolset::Private::DefaultTextReadResponseCharacters / 2, TEXT('a')) + TEXT("\n");
			const FString SecondLine = FString::ChrN(UE::FileSystemToolset::Private::DefaultTextReadResponseCharacters / 2, TEXT('b'));
			TestTrue(TEXT("File written"), FFileHelper::SaveStringToFile(FirstLine + SecondLine, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
			const FFileSystemTextReadResult Result = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 2);
			TestEqual(TEXT("Contents"), Result.Contents, FirstLine);
			TestEqual(TEXT("Last line"), Result.LastLine, 1);
			TestTrue(TEXT("More text remains"), Result.bTruncated);
		});

		It("Rejects invalid read ranges.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("InvalidReadRange.txt"));
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("line"), false));
			TestTrue(TEXT("Zero first line rejected"), UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 0, 1).Contents.IsEmpty());
			TestTrue(TEXT("Zero maximum rejected"), UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 0).Contents.IsEmpty());
			TestTrue(TEXT("Maximum above limit rejected"), UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, UE::FileSystemToolset::Private::MaximumReadLineCount + 1).Contents.IsEmpty());
		});

		It("Returns an oversized selected line with a usable continuation.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Large.txt"));
			const int32 Limit = UE::FileSystemToolset::Private::DefaultTextReadResponseCharacters;
			const FString Contents = FString::ChrN(Limit + 1, TEXT('x'));
			TestTrue(TEXT("Large file written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
			const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath);
			TestTrue(TEXT("First page uses available response capacity"), First.Contents.Len() > UE::FileSystemToolset::Private::DefaultTextReadResponseCharacters - 2000);
			TestFalse(TEXT("First page starts at the line beginning"), First.bStartsMidLine);
			TestTrue(TEXT("First page ends within the line"), First.bEndsMidLine);
			TestEqual(TEXT("Partial line number"), First.LastLine, 1);
			const FFileSystemTextReadResult Last = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 0, 1000, First.NextCursor);
			TestTrue(TEXT("Continuation starts within the line"), Last.bStartsMidLine);
			TestFalse(TEXT("Final page ends at EOF"), Last.bEndsMidLine);
			TestFalse(TEXT("Final page is complete"), Last.bTruncated);
			TestEqual(TEXT("FirstLine argument is ignored on continuation"), Last.FirstLine, 1);
			TestEqual(TEXT("Reconstructed text"), First.Contents + Last.Contents, Contents);
		});

		It("Retains submitted UTF-16 decoding for noncharacters across pages.", [this]()
		{
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			for (const bool bLong : { false, true })
			{
				TArray<UTF16CHAR> Characters;
				Characters.Init(static_cast<UTF16CHAR>('x'), bLong ? Limit + 7 : 4);
				Characters[0] = 0xfffe;
				Characters[1] = 0xffff;
				Characters.Last() = '\n';
				// The submitted reader appends this decoded text, without a UTF-8 round trip.
				const FUTF16ToTCHAR Decoded(Characters.GetData(), Characters.Num());
				const FString Expected = FString::ConstructFromPtrSize(Decoded.Get(), Decoded.Length());
				for (const bool bBigEndian : { false, true })
				{
					const FString FilePath = FPaths::Combine(TemporaryDirectory, FString::Printf(TEXT("Noncharacters%d%d.txt"), bLong, bBigEndian));
					TArray<uint8> Bytes = bBigEndian ? TArray<uint8>{ 0xfe, 0xff } : TArray<uint8>{ 0xff, 0xfe };
					for (const UTF16CHAR Character : Characters)
					{
						Bytes.Add(static_cast<uint8>(bBigEndian ? Character >> 8 : Character));
						Bytes.Add(static_cast<uint8>(bBigEndian ? Character : Character >> 8));
					}
					TestTrue(TEXT("UTF-16 fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
					const FString Actual = UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath);
					TestTrue(TEXT("Decoded characters match submitted semantics"), Actual.GetCharArray() == Expected.GetCharArray());
				}
			}
		});

		It("Retains engine UTF-8 decoding for noncharacters.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Utf8Noncharacters.txt"));
			const TArray<uint8> Contents = { 0xef, 0xbf, 0xbe, 0xef, 0xbf, 0xbf, '\n' };
			const FUTF8ToTCHAR Decoded(reinterpret_cast<const ANSICHAR*>(Contents.GetData()), Contents.Num());
			const FString Expected = FString::ConstructFromPtrSize(Decoded.Get(), Decoded.Length());
			TArray<uint8> Bytes = { 0xef, 0xbb, 0xbf };
			Bytes.Append(Contents);
			TestTrue(TEXT("UTF-8 fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FString Actual = UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath);
			TestTrue(TEXT("UTF-8 decoding unchanged"), Actual.GetCharArray() == Expected.GetCharArray());
		});

		It("Distinguishes NUL from literal JSON escapes in encoded pages.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("NulEscapes.txt"));
			const TArray<uint8> Bytes = { 0, 'A', '\\', 'u', '0', '0', '0', '0', '\\', '"', '\r', '\n', 0, 'B', 0 };
			TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FFileSystemTextReadResult Page = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath);
			TestEqual(TEXT("NUL page explicitly encoded"), Page.ContentsEncoding, FString(TEXT("json-string")));
			for (const TCHAR Character : Page.Contents) { TestTrue(TEXT("Transport contains no actual NUL"), Character != 0); }
			TArray<TCHAR> ExpectedCharacters;
			for (const uint8 Byte : Bytes) { ExpectedCharacters.Add(static_cast<TCHAR>(Byte)); }
			const FString Expected = FString::ConstructFromPtrSize(ExpectedCharacters.GetData(), ExpectedCharacters.Num());
			TestTrue(TEXT("Exact NUL and escape reconstruction"), UE::FileSystemToolset::Tests::Text::DecodePage(*this, Page).GetCharArray() == Expected.GetCharArray());
		});

		It("Preserves embedded NUL characters across continuation pages.", [this]()
		{
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			TArray<uint8> FillBytes = { 'x' };
#if !PLATFORM_TCHAR_IS_UTF8CHAR
			FillBytes.Add(0xe9);
#endif
			for (const uint8 FillByte : FillBytes)
			{
				const FString FilePath = FPaths::Combine(TemporaryDirectory, FString::Printf(TEXT("Nul%d.txt"), FillByte));
				TArray<uint8> Bytes;
				Bytes.Init(FillByte, FillByte == 'x' ? Limit + 3 : Limit / 2 + 3);
				Bytes[0] = 0;
				TestTrue(TEXT("NUL fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
				TArray<TCHAR> ExpectedCharacters;
				for (const uint8 Byte : Bytes) { ExpectedCharacters.Add(static_cast<TCHAR>(Byte)); }
				const FString Expected = FString::ConstructFromPtrSize(ExpectedCharacters.GetData(), ExpectedCharacters.Num());
				const FString Actual = UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath);
				TestTrue(TEXT("All characters including NUL reconstructed exactly"), Actual.GetCharArray() == Expected.GetCharArray());
			}
		});

#if !PLATFORM_TCHAR_IS_UTF8CHAR
		It("Does not mistake a source-buffer limit for EOF or split CRLF.", [this]()
		{
			const int32 RepeatCount = static_cast<int32>(UE::FileSystemToolset::Private::MaximumTextReadSourceLineBytes / 3);
			for (const bool bCrLf : { false, true })
			{
				const FString FilePath = FPaths::Combine(TemporaryDirectory, bCrLf ? TEXT("SourceCrLf.txt") : TEXT("SourceEof.txt"));
				TArray<uint8> Bytes = { 0xef, 0xbb, 0xbf };
				Bytes.Reserve(3 + RepeatCount * 3 + 3);
				for (int32 Index = 0; Index < RepeatCount; ++Index) { Bytes.Append({ 0xef, 0xbf, 0xbe }); }
				Bytes.Append(bCrLf ? TArray<uint8>{ 'x', '\r', '\n' } : TArray<uint8>{ 'x', 'y' });
				TestTrue(TEXT("Source-limit fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
				const FString Expected = FString::ChrN(RepeatCount, TEXT('?')) + (bCrLf ? TEXT("x\r\n") : TEXT("xy"));
				const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath);
				TestTrue(TEXT("Long decoded text requires continuation"), First.bTruncated);
				TestTrue(TEXT("Source cutoff does not masquerade as EOF"), !First.NextCursor.IsEmpty());
				TestTrue(TEXT("Source-limit text reconstructed exactly"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath).GetCharArray() == Expected.GetCharArray());
			}
		});
#endif

		It("Reconstructs a long CR-only line without unbounded delimiter deferral.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("LongCr.txt"));
			const FString Contents = FString::ChrN(3 * UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes + 7, TEXT('\r'));
			TestTrue(TEXT("CR fixture written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
			TestTrue(TEXT("CR text reconstructed exactly"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath).GetCharArray() == Contents.GetCharArray());
		});

		It("Reconstructs multi-megabyte single-line JSON across bounded pages.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Survey.json"));
			const FString Contents = TEXT("{\"survey\":\"") + FString::ChrN(3 * UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes + 7, TEXT('x')) + TEXT("\"}");
			TestTrue(TEXT("Large JSON written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
			TestEqual(TEXT("JSON reconstructed exactly"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath), Contents);
		});

		It("Preserves complete lines when the next line does not fit the response.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("DeferredLine.txt"));
			const FString FirstLine = TEXT("first\r\n");
			const FString LongLine = FString::ChrN(2 * UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes + 3, TEXT('x')) + TEXT("\r\nlast\n");
			const FString Contents = FirstLine + LongLine;
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
			const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath);
			TestEqual(TEXT("Complete first line retained"), First.Contents, FirstLine);
			TestFalse(TEXT("No partial last line"), First.bEndsMidLine);
			const FFileSystemTextReadResult Second = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 1000, First.NextCursor);
			TestEqual(TEXT("Deferred line number"), Second.FirstLine, 2);
			TestFalse(TEXT("Deferred line starts at its beginning"), Second.bStartsMidLine);
			TestEqual(TEXT("All line endings retained"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath, 1), Contents);
		});

		It("Keeps multibyte characters and CRLF intact at page boundaries.", [this]()
		{
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			const TArray<FString> ContentsCases = {
				FString::ChrN(Limit - 1, TEXT('x')) + TEXT("\u00e9\u20ac\U0001f642\n"),
				FString::ChrN(Limit - 1, TEXT('x')) + TEXT("\r\nnext"),
				FString::ChrN(2 * Limit + 1, TEXT('x')) + TEXT("\U0001f642\nlast")
			};
			for (const FString& Contents : ContentsCases)
			{
				const FString FilePath = FPaths::Combine(TemporaryDirectory, FGuid::NewGuid().ToString() + TEXT(".txt"));
				TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
				const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath);
				TestFalse(TEXT("No partial CRLF"), First.Contents.EndsWith(TEXT("\r")));
				TestEqual(TEXT("Characters reconstructed exactly"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath), Contents);
			}
		});

		It("Reconstructs BOM-marked UTF-8 and both UTF-16 byte orders.", [this]()
		{
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			for (const FString& Contents : TArray<FString>{
				FString::ChrN(Limit + 1, TEXT('x')) + TEXT("\U0001f642\u20ac\r\nlast"),
				FString::ChrN(Limit - 1, TEXT('x')) + TEXT("\U0001f642\r\nlast"),
				FString::ChrN(Limit - 3, TEXT('x')) + TEXT("\u20ac\U0001f642\r\nlast"),
				FString::ChrN(Limit - 1, TEXT('x')) + TEXT("\r\nlast") })
			{
				for (int32 EncodingCase = 0; EncodingCase < 3; ++EncodingCase)
				{
					const FString FilePath = FPaths::Combine(TemporaryDirectory, FString::Printf(TEXT("Bom%d.txt"), EncodingCase));
					const auto Encoding = EncodingCase == 0 ? FFileHelper::EEncodingOptions::ForceUTF8 : FFileHelper::EEncodingOptions::ForceUnicode;
					TestTrue(TEXT("BOM file written"), FFileHelper::SaveStringToFile(Contents, *FilePath, Encoding));
					if (EncodingCase == 2)
					{
						TArray<uint8> Bytes;
						TestTrue(TEXT("UTF-16 file loaded"), FFileHelper::LoadFileToArray(Bytes, *FilePath));
						for (int32 Index = 0; Index + 1 < Bytes.Num(); Index += 2) { Swap(Bytes[Index], Bytes[Index + 1]); }
						TestTrue(TEXT("Big-endian file written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
					}
					TestEqual(TEXT("BOM text reconstructed exactly"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath), Contents);
				}
			}
		});

#if !PLATFORM_TCHAR_IS_UTF8CHAR
		It("Budgets legacy text by serialized Unicode characters rather than source bytes.", [this]()
		{
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("LegacyBudget.txt"));
			TArray<uint8> Bytes;
			Bytes.Init(0xe9, Limit / 2 + 7);
			TestTrue(TEXT("Legacy fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath);
			TestTrue(TEXT("Non-ASCII text uses the character budget efficiently"), First.Contents.Len() > UE::FileSystemToolset::Private::DefaultTextReadResponseCharacters - 2000);
			TestEqual(TEXT("Legacy text reconstructed exactly"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath), FString::ChrN(Bytes.Num(), TEXT('\u00e9')));
		});

		It("Preserves legacy inference after long ASCII lines and within long legacy lines.", [this]()
		{
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			for (const bool bNewLine : { false, true })
			{
				const FString FilePath = FPaths::Combine(TemporaryDirectory, FGuid::NewGuid().ToString() + TEXT(".txt"));
				TArray<uint8> Bytes;
				Bytes.Init('x', 3 * Limit + 1);
				if (bNewLine) { Bytes.Add('\n'); }
				Bytes.Add(0xe9);
				Bytes.Add('\n');
				TestTrue(TEXT("Legacy fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
				const FString Expected = FString::ChrN(3 * Limit + 1, TEXT('x')) + (bNewLine ? TEXT("\n") : TEXT("")) + TEXT("\u00e9\n");
				TestEqual(TEXT("Legacy interpretation retained"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath), Expected);
			}
		});
#endif


		It("Rejects invalid and insufficient response budgets without partial results.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Budget.txt"));
			TestTrue(TEXT("Fixture written"), UFileSystemToolset::WriteTextFile(FilePath, FString::ChrN(2000, TEXT('x')), false));
			for (const int32 Budget : { -1, 0, 1, 80001 })
			{
				TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Result(UFileSystemToolset::ReadTextFile(FilePath, 1, 1000, FString(), Budget));
				UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Result.Get());
				TestFalse(TEXT("Budget error is explicit"), Result->Error.IsEmpty());
				TestTrue(TEXT("No partial result on error"), Result->Value.Contents.IsEmpty() && Result->Value.NextCursor.IsEmpty());
			}
		});

		It("Fits exact EOF and empty responses without reserving an unused cursor.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("ExactBudget.txt"));
			for (const bool bEmpty : { false, true })
			{
				FFileSystemTextReadResult Expected;
				if (!bEmpty) { Expected.Contents = TEXT("x"); Expected.FirstLine = Expected.LastLine = 1; }
				TestTrue(TEXT("Fixture written"), UFileSystemToolset::WriteTextFile(FilePath, Expected.Contents, true));
				const int32 Budget = UE::FileSystemToolset::Private::GetTextReadResponseCharacters(Expected);
				TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Result(UFileSystemToolset::ReadTextFile(FilePath, 1, 1000, FString(), Budget));
				UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Result.Get());
				TestTrue(TEXT("Exact response budget succeeds"), Result->Error.IsEmpty());
				TestEqual(TEXT("Exact contents"), Result->Value.Contents, Expected.Contents);
				TestFalse(TEXT("EOF does not continue"), Result->Value.bTruncated);
			}
		});

		It("Reconstructs escaped and NUL-heavy text while budgets change across cursors.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("EscapedBudget.txt"));
			const TArray<uint8> Pattern = { 'x', '\\', 'u', '0', '0', '0', '0', '"', '\r', '\n', 0, '\t', 1, 0xc3, 0xa9, 0xf0, 0x9f, 0x99, 0x82 };
			TArray<uint8> Bytes;
			for (int32 Index = 0; Index < 1000; ++Index) { Bytes.Append(Pattern); }
			TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
			const FString Expected = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
			FString Actual, Cursor;
			bool bFinished = false;
			for (int32 Index = 0; Index < 1000; ++Index)
			{
				const int32 Budget = (Index % 2 != 0) ? 2048 : 1024;
				TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Result(UFileSystemToolset::ReadTextFile(FilePath, Cursor.IsEmpty() ? 1 : 999, 1000, Cursor, Budget));
				if (!UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Result.Get()) || !TestTrue(TEXT("Budgeted read succeeds"), Result->Error.IsEmpty())) { break; }
				const FFileSystemTextReadResult& Page = Result->Value;
				TestTrue(TEXT("Whole response fits requested budget"), UE::FileSystemToolset::Private::GetTextReadResponseCharacters(Page) <= Budget);
				Actual += UE::FileSystemToolset::Tests::Text::DecodePage(*this, Page);
				if (!Page.bTruncated) { bFinished = true; break; }
				TestTrue(TEXT("Cursor advances"), !Page.NextCursor.IsEmpty() && Cursor != Page.NextCursor);
				Cursor = Page.NextCursor;
			}
			TestTrue(TEXT("Reconstruction finishes"), bFinished);
			TestTrue(TEXT("NUL and all other characters reconstructed"), Actual.GetCharArray() == Expected.GetCharArray());
		});

		It("Reconstructs real registry responses and exports delivery fixtures on request.", [this]()
		{
			using namespace UE::FileSystemToolset::Tests::Text;
			auto* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("Registry available"), Registry)) { return; }
			FString ExportDirectory;
			FParse::Value(FCommandLine::Get(), TEXT("FileSystemDeliveryOutput="), ExportDirectory);
			struct FFixture { FString Name; TArray<uint8> Bytes; FString Expected; int32 Budget = 80000; };
			TArray<FFixture> Fixtures;
			auto AddUtf8 = [&](const FString& Name, const FString& Text, int32 Budget = 80000)
			{
				const FTCHARToUTF8 Utf8(*Text, Text.Len());
				FFixture& Fixture = Fixtures.AddDefaulted_GetRef();
				Fixture.Name = Name;
				Fixture.Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
				Fixture.Expected = Text;
				Fixture.Budget = Budget;
			};
			AddUtf8(TEXT("AsciiLong"), TEXT("BEGIN") + FString::ChrN(LargeTextFixtureBytes - 5, TEXT(' ')) + TEXT("\u00e9TAIL\r\nSECOND\n"));
			FString Unicode;
			for (int32 Index = 0; Index < 60000; ++Index) { Unicode += TEXT("\u00e9\U0001f642"); }
			AddUtf8(TEXT("UnicodeLong"), Unicode);
			FString Nuls;
			const TCHAR Nul = 0;
			for (int32 Index = 0; Index < 20000; ++Index) { Nuls.AppendChars(&Nul, 1); Nuls += TEXT("\\u0000\\\"\t"); }
			AddUtf8(TEXT("NulEscapes"), Nuls);
			FString Mixed = TEXT("plain first line\r\n") + Nuls.Left(2000) + TEXT("\r\nlast");
			AddUtf8(TEXT("SmallBudget"), Mixed, 1024);
			FString Controls;
			for (int32 Index = 0; Index < 30000; ++Index) { const TCHAR Character = static_cast<TCHAR>(1 + Index % 31); Controls.AppendChars(&Character, 1); }
			AddUtf8(TEXT("Controls"), Controls);
			for (const bool bBigEndian : { false, true })
			{
				FFixture& Fixture = Fixtures.AddDefaulted_GetRef();
				Fixture.Name = bBigEndian ? TEXT("Utf16BE") : TEXT("Utf16LE");
				Fixture.Expected = Unicode.Left(1998) + Nuls.Left(2000) + TEXT("\r\nend");
				Fixture.Budget = 2048;
				const FTCHARToUTF16 Converted(*Fixture.Expected, Fixture.Expected.Len());
				Fixture.Bytes = bBigEndian ? TArray<uint8>{ 0xfe, 0xff } : TArray<uint8>{ 0xff, 0xfe };
				for (int32 Index = 0; Index < Converted.Length(); ++Index)
				{
					const uint16 Character = Converted.Get()[Index];
					Fixture.Bytes.Add(static_cast<uint8>(bBigEndian ? Character >> 8 : Character));
					Fixture.Bytes.Add(static_cast<uint8>(bBigEndian ? Character : Character >> 8));
				}
			}
			// The decoder regression also has to survive native JSON-to-UTF8 delivery.
			FFixture& Noncharacters = Fixtures.AddDefaulted_GetRef();
			Noncharacters.Name = TEXT("Utf16Noncharacters");
			Noncharacters.Bytes = { 0xff, 0xfe, 0xfe, 0xff, 0xff, 0xff, 'x', 0 };
			const UTF16CHAR NoncharacterUnits[] = { 0xfffe, 0xffff, 'x' };
			const FUTF16ToTCHAR NoncharacterDecoded(NoncharacterUnits, UE_ARRAY_COUNT(NoncharacterUnits));
			Noncharacters.Expected = FString::ConstructFromPtrSize(NoncharacterDecoded.Get(), NoncharacterDecoded.Length());
			for (const bool bBigEndian : { false, true })
			{
				FFixture& Fixture = Fixtures.AddDefaulted_GetRef();
				Fixture.Name = bBigEndian ? TEXT("NoncharactersLongBE") : TEXT("NoncharactersLongLE");
				Fixture.Bytes = bBigEndian ? TArray<uint8>{ 0xfe, 0xff } : TArray<uint8>{ 0xff, 0xfe };
				TArray<UTF16CHAR> Units;
				for (int32 Index = 0; Index < 10000; ++Index) { Units.Add(0xfffe); Units.Add(0xffff); }
				for (const UTF16CHAR Character : Units)
				{
					Fixture.Bytes.Add(static_cast<uint8>(bBigEndian ? Character >> 8 : Character));
					Fixture.Bytes.Add(static_cast<uint8>(bBigEndian ? Character : Character >> 8));
				}
				const FUTF16ToTCHAR Decoded(Units.GetData(), Units.Num());
				Fixture.Expected = FString::ConstructFromPtrSize(Decoded.Get(), Decoded.Length());
			}
#if PLATFORM_WINDOWS
			AddUtf8(TEXT("LongCursor"), FString::ChrN(100000, TEXT('x')));
#endif
			AddUtf8(TEXT("MultilineEOF"), TEXT("a\nb"), 1024);
			for (const bool bBigEndian : { false, true })
			{
				FFixture& Fixture = Fixtures.AddDefaulted_GetRef();
				Fixture.Name = bBigEndian ? TEXT("MultilineEOF_BE") : TEXT("MultilineEOF_LE");
				Fixture.Budget = 1024;
				Fixture.Bytes = bBigEndian ? TArray<uint8>{ 0xfe, 0xff } : TArray<uint8>{ 0xff, 0xfe };
				const UTF16CHAR Units[] = { 'a', '\n', 0, 0xfffe, 0xffff, '\n', '\\', 'u', '0', '0', '0', '0' };
				for (const UTF16CHAR Character : Units)
				{
					Fixture.Bytes.Add(static_cast<uint8>(bBigEndian ? Character >> 8 : Character));
					Fixture.Bytes.Add(static_cast<uint8>(bBigEndian ? Character : Character >> 8));
				}
				const FUTF16ToTCHAR Decoded(Units, UE_ARRAY_COUNT(Units));
				Fixture.Expected = FString::ConstructFromPtrSize(Decoded.Get(), Decoded.Length());
			}
			TArray<TSharedPtr<FJsonValue>> Manifest;
			for (const FFixture& Fixture : Fixtures)
			{
				FString FixtureDirectory = FPaths::Combine(TemporaryDirectory, FString::ChrN(60, TEXT('p')));
#if PLATFORM_WINDOWS
				if (Fixture.Name == TEXT("LongCursor"))
				{
					for (int32 Index = 0; Index < 125; ++Index) { FixtureDirectory /= FString::ChrN(200, TEXT('\u4e00')); }
				}
#endif
				if (Fixture.Name.StartsWith(TEXT("MultilineEOF")))
				{
					for (int32 Index = 0; Index < 8; ++Index) { FixtureDirectory /= FString::ChrN(100, TEXT('p')); }
				}
				const FString FilePath = FPaths::Combine(FixtureDirectory, Fixture.Name + TEXT(".txt"));
				TestTrue(TEXT("Fixture directory created"), IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true));
				if (!TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(Fixture.Bytes, *FilePath))) { return; }
				FString Actual, Cursor;
				TArray<TSharedPtr<FJsonValue>> Pages;
				bool bFinished = false;
				for (int32 PageIndex = 0; PageIndex < 4096; ++PageIndex)
				{
					const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
					Arguments->SetStringField(TEXT("path"), FilePath);
					Arguments->SetNumberField(TEXT("firstLine"), Cursor.IsEmpty() ? 1 : 999);
					Arguments->SetNumberField(TEXT("maximumLines"), 1000);
					Arguments->SetStringField(TEXT("continuationCursor"), Cursor);
					Arguments->SetNumberField(TEXT("maximumResponseCharacters"), Fixture.Budget);
					FString Input;
					FJsonSerializer::Serialize(Arguments, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Input));
					auto Future = Registry->ExecuteTool(TEXT("FileSystemToolset.FileSystemToolset.ReadTextFile"), Input);
					const double Deadline = FPlatformTime::Seconds() + 10.0;
					while (!Future.IsReady() && FPlatformTime::Seconds() < Deadline)
					{
						FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
						FPlatformProcess::SleepNoStats(0.001f);
					}
					if (!TestTrue(TEXT("Registry call completes"), Future.IsReady())) { return; }
					const auto& Result = Future.Get();
					if (!TestTrue(TEXT("Registry call succeeds"), Result.HasValue())) { if (Result.HasError()) { AddError(Result.GetError()); } return; }
					const FString& Json = Result.GetValue();
					TSharedPtr<FJsonObject> Envelope;
					if (!TestTrue(TEXT("Real result is JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Envelope))) { return; }
					const TSharedPtr<FJsonObject>* ReturnValue = nullptr;
					if (!TestTrue(TEXT("Exactly one returnValue envelope"), Envelope->TryGetObjectField(TEXT("returnValue"), ReturnValue))) { return; }
					FFileSystemTextReadResult Page;
					if (!TestTrue(TEXT("Real result decodes"), FJsonObjectConverter::JsonObjectToUStruct(ReturnValue->ToSharedRef(), &Page))) { return; }
					TestTrue(TEXT("Complete serialized response fits"), UE::FileSystemToolset::Private::GetTextReadResponseCharacters(Page) <= Fixture.Budget);
					if (Fixture.Name == TEXT("LongCursor") && PageIndex == 0) { TestTrue(TEXT("Issued cursor exceeds the old 64 KiB parser cap"), Page.NextCursor.Len() > 64 * 1024); }
					const FString Decoded = DecodePage(*this, Page);
					Actual += Decoded;
					if (!ExportDirectory.IsEmpty())
					{
						const FString Directory = FPaths::Combine(ExportDirectory, Fixture.Name);
						IFileManager::Get().MakeDirectory(*Directory, true);
						const FString PageName = FString::Printf(TEXT("%d.json"), PageIndex);
						TestTrue(TEXT("Real registry output saved"), FFileHelper::SaveStringToFile(Json, *FPaths::Combine(Directory, PageName), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
						const TSharedRef<FJsonObject> Record = MakeShared<FJsonObject>();
						Record->SetStringField(TEXT("file"), Fixture.Name / PageName);
						Record->SetStringField(TEXT("inputCursor"), Cursor);
						Pages.Add(MakeShared<FJsonValueObject>(Record));
					}
					if (!Page.bTruncated) { bFinished = true; break; }
					if (!TestTrue(TEXT("Delivered cursor advances"), !Page.NextCursor.IsEmpty() && Page.NextCursor != Cursor && !Decoded.IsEmpty())) { return; }
					Cursor = Page.NextCursor;
				}
				TestTrue(TEXT("Registry reconstruction finishes"), bFinished);
				TestTrue(*Fixture.Name, Actual.GetCharArray() == Fixture.Expected.GetCharArray());
				if (!ExportDirectory.IsEmpty())
				{
					FString ExpectedJson;
					const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ExpectedJson);
					Writer->WriteValue(FStringView(Fixture.Expected)); Writer->Close();
					// Keep this independent oracle safe from platform UTF-8 noncharacter replacement.
					ExpectedJson.ReplaceInline(TEXT("\ufffe"), TEXT("\\ufffe"), ESearchCase::CaseSensitive);
					ExpectedJson.ReplaceInline(TEXT("\uffff"), TEXT("\\uffff"), ESearchCase::CaseSensitive);
					TestTrue(TEXT("Expected decoded text saved"), FFileHelper::SaveStringToFile(ExpectedJson, *FPaths::Combine(ExportDirectory, Fixture.Name, TEXT("expected.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
					const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
					Entry->SetStringField(TEXT("name"), Fixture.Name);
					Entry->SetNumberField(TEXT("budget"), Fixture.Budget);
					Entry->SetArrayField(TEXT("pages"), Pages);
					Manifest.Add(MakeShared<FJsonValueObject>(Entry));
				}
			}
			if (!ExportDirectory.IsEmpty())
			{
				FString Json;
				FJsonSerializer::Serialize(Manifest, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
				TestTrue(TEXT("Delivery manifest saved"), FFileHelper::SaveStringToFile(Json, *FPaths::Combine(ExportDirectory, TEXT("manifest.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
			}
		});
#if PLATFORM_WINDOWS && !PLATFORM_TCHAR_IS_UTF8CHAR
		It("Resumes unchanged cursors for filenames containing noncharacters.", [this]()
		{
			for (const TCHAR Character : { static_cast<TCHAR>(0xfffe), static_cast<TCHAR>(0xffff) })
			{
				const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Cursor") + FString::Chr(Character) + TEXT(".txt"));
				TestTrue(TEXT("Fixture written"), FFileHelper::SaveStringToFile(TEXT("one\ntwo\n"), *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
				const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 1);
				TestTrue(TEXT("First page issues a cursor"), !First.NextCursor.IsEmpty());
				TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Next(UFileSystemToolset::ReadTextFile(FilePath, 1, 1, First.NextCursor));
				UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Next.Get());
				TestTrue(TEXT("Unchanged cursor path is preserved"), Next->Error.IsEmpty());
				if (Next->Error.IsEmpty()) { TestEqual(TEXT("Continuation contents"), Next->Value.Contents, FString(TEXT("two\n"))); }
			}
		});
#endif

		It("Bounds source reads for a small response budget with known encoding.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("SmallBudgetSource.txt"));
			TestTrue(TEXT("Known UTF8 fixture written"), FFileHelper::SaveStringToFile(FString::ChrN(4 * 1024 * 1024, TEXT('x')), *FilePath, FFileHelper::EEncodingOptions::ForceUTF8));
			UE::FileSystemToolset::Private::FTextReadStatistics Statistics;
			FFileSystemTextReadResult Page;
			FString Error;
			TestTrue(TEXT("Small-budget page succeeds"), UE::FileSystemToolset::Private::TryReadTextFileRange(FilePath, 1, 1000, FString(), []() { return false; }, Page, Error, 1024, &Statistics));
			TestTrue(TEXT("Source reads stay close to returned bytes"), Statistics.SourceBytesRead <= Page.Contents.Len() + 2 * UE::FileSystemToolset::Private::TextReadStagingChunkBytes + 3);
			TestTrue(TEXT("Page advances within the line"), !Page.Contents.IsEmpty() && Page.bEndsMidLine && !Page.NextCursor.IsEmpty());
			TestTrue(TEXT("Complete response fits"), UE::FileSystemToolset::Private::GetTextReadResponseCharacters(Page) <= 1024);
		});

		It("Continues existing version 1 cursors for ordinary paths.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Version1.txt"));
			TestTrue(TEXT("Fixture written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo\n"), false));
			const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 1);
			TArray<FString> Fields;
			First.NextCursor.ParseIntoArray(Fields, TEXT("|"), false);
			if (!TestEqual(TEXT("Cursor field count"), Fields.Num(), 8)) { return; }
			Fields[0] = TEXT("1");
			Fields[1] = FBase64::Encode(FilePath);
			TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Next(UFileSystemToolset::ReadTextFile(FilePath, 1, 1, FString::Join(Fields, TEXT("|"))));
			UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Next.Get());
			TestTrue(TEXT("Version 1 cursor remains usable"), Next->Error.IsEmpty());
			TestEqual(TEXT("Continuation contents"), Next->Value.Contents, FString(TEXT("two\n")));
		});

		It("Allows a complete EOF range after skipped lines even when its cursor cannot fit.", [this]()
		{
			FString Directory = TemporaryDirectory;
			for (int32 Index = 0; Index < 8; ++Index) { Directory /= FString::ChrN(100, TEXT('p')); }
			if (!TestTrue(TEXT("Long fixture directory created"), IFileManager::Get().MakeDirectory(*Directory, true))) { return; }
			const FString FilePath = FPaths::Combine(Directory, TEXT("SelectedTail.txt"));
			for (const FFileHelper::EEncodingOptions Encoding : { FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, FFileHelper::EEncodingOptions::ForceUnicode })
			{
				for (const bool bTrailingNewline : { false, true })
				{
					const FString Expected = FString::ChrN(100, TEXT('b')) + (bTrailingNewline ? TEXT("\n") : TEXT(""));
					TestTrue(TEXT("Fixture written"), FFileHelper::SaveStringToFile(FString::ChrN(5000, TEXT('a')) + TEXT("\n") + Expected, *FilePath, Encoding));
					FFileSystemTextReadResult Page;
					FString Error;
					TestTrue(TEXT("Complete selected tail fits without a cursor"), UE::FileSystemToolset::Private::TryReadTextFileRange(FilePath, 2, 1000, FString(), []() { return false; }, Page, Error, 1024));
					TestEqual(TEXT("Complete selected tail"), Page.Contents, Expected);
					TestEqual(TEXT("Requested first line"), Page.FirstLine, 2);
					TestEqual(TEXT("Final line"), Page.LastLine, 2);
					TestTrue(TEXT("No unnecessary continuation"), !Page.bTruncated && Page.NextCursor.IsEmpty());
					TestTrue(TEXT("Complete response fits"), UE::FileSystemToolset::Private::GetTextReadResponseCharacters(Page) <= 1024);
				}
			}
		});

		It("Budgets complete multiline EOF responses without an unused cursor.", [this]()
		{
			FString Directory = TemporaryDirectory;
			for (int32 Index = 0; Index < 8; ++Index) { Directory /= FString::ChrN(100, TEXT('p')); }
			if (!TestTrue(TEXT("Long fixture directory created"), IFileManager::Get().MakeDirectory(*Directory, true))) { return; }
			const FString FilePath = FPaths::Combine(Directory, TEXT("MultilineTail.txt"));
			FString NulTail(TEXT("a\n"));
			const TCHAR TailNul = 0;
			NulTail.AppendChars(&TailNul, 1);
			NulTail += TEXT("\n\u0000\r\n");
			for (const FFileHelper::EEncodingOptions Encoding : { FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, FFileHelper::EEncodingOptions::ForceUTF8, FFileHelper::EEncodingOptions::ForceUnicode })
			{
				for (const bool bSkipLine : { false, true })
				{
					for (const FString& Expected : TArray<FString>{ TEXT("a\nb"), TEXT("a\r\nb\r\n"), NulTail })
					{
						const FString Source = (bSkipLine ? FString::ChrN(5000, TEXT('x')) + TEXT("\n") : FString()) + Expected;
						TestTrue(TEXT("Multiline fixture written"), FFileHelper::SaveStringToFile(Source, *FilePath, Encoding));
						FFileSystemTextReadResult Page;
						FString Error;
						const int32 FirstLine = bSkipLine ? 2 : 1;
						TestTrue(TEXT("Complete multiline tail succeeds"), UE::FileSystemToolset::Private::TryReadTextFileRange(FilePath, FirstLine, 1000, FString(), []() { return false; }, Page, Error, 1024));
						TestTrue(TEXT("Decoded tail is exact"), UE::FileSystemToolset::Tests::Text::DecodePage(*this, Page).GetCharArray() == Expected.GetCharArray());
						int32 LineCount = Expected.EndsWith(TEXT("\n")) ? 0 : 1;
						for (const TCHAR Character : Expected) { LineCount += Character == TEXT('\n'); }
						TestEqual(TEXT("Selected first line"), Page.FirstLine, FirstLine);
						TestEqual(TEXT("Selected last line"), Page.LastLine, FirstLine + LineCount - 1);
						TestTrue(TEXT("No cursor or partial-line flags"), !Page.bTruncated && Page.NextCursor.IsEmpty() && !Page.bStartsMidLine && !Page.bEndsMidLine);
						TestTrue(TEXT("Complete response fits"), UE::FileSystemToolset::Private::GetTextReadResponseCharacters(Page) <= 1024);
						TestFalse(TEXT("Line limit cannot be bypassed to omit a required cursor"), UE::FileSystemToolset::Private::TryReadTextFileRange(FilePath, FirstLine, 1, FString(), []() { return false; }, Page, Error, 1024));
						TestTrue(TEXT("Failed limited read returns no contents"), Page.Contents.IsEmpty());
					}
				}
			}
		});

		It("Falls back to ordinary pagination when a complete tail exceeds its budget.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("TailFallback.txt"));
			const FString Expected = FString::ChrN(800, TEXT('a')) + TEXT("\n") + FString::ChrN(800, TEXT('b'));
			TestTrue(TEXT("Fallback fixture written"), FFileHelper::SaveStringToFile(Expected, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8));
			FString Actual, Cursor;
			bool bFinished = false;
			for (int32 Index = 0; Index < 32; ++Index)
			{
				FFileSystemTextReadResult Page;
				FString Error;
				if (!TestTrue(TEXT("Fallback page succeeds"), UE::FileSystemToolset::Private::TryReadTextFileRange(FilePath, 1, 1000, Cursor, []() { return false; }, Page, Error, 1024))) { return; }
				Actual += UE::FileSystemToolset::Tests::Text::DecodePage(*this, Page);
				TestTrue(TEXT("Fallback page fits"), UE::FileSystemToolset::Private::GetTextReadResponseCharacters(Page) <= 1024);
				if (!Page.bTruncated) { bFinished = true; break; }
				TestTrue(TEXT("Fallback cursor advances"), !Page.NextCursor.IsEmpty() && Page.NextCursor != Cursor);
				Cursor = Page.NextCursor;
			}
			TestTrue(TEXT("Fallback completes"), bFinished);
			TestEqual(TEXT("Fallback reconstruction"), Actual, Expected);
		});

		It("Honors cancellation while checking a complete EOF tail.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("CancelTail.txt"));
			TestTrue(TEXT("Cancellation fixture written"), FFileHelper::SaveStringToFile(FString::ChrN(800, TEXT('a')) + TEXT("\nend"), *FilePath, FFileHelper::EEncodingOptions::ForceUTF8));
			FFileSystemTextReadResult Page;
			FString Error;
			UE::FileSystemToolset::Private::FTextReadStatistics Statistics;
			const UE::FileSystemToolset::Tests::Text::FCancelAfterCompleteTailProbe IsCancellationRequested{ Statistics };
			TestFalse(TEXT("No cancellation before the first EOF probe"), IsCancellationRequested());
			TestFalse(TEXT("Tail probe cancels"), UE::FileSystemToolset::Private::TryReadTextFileRange(FilePath, 1, 1000, FString(), IsCancellationRequested, Page, Error, 1024, &Statistics));
			TestEqual(TEXT("Cancellation starts at the first EOF probe"), Statistics.CompleteTailProbes, 1);
			TestTrue(TEXT("Predicate observes the updated probe count"), IsCancellationRequested());
			TestTrue(TEXT("Cancellation is reported"), Error.Contains(TEXT("canceled")));
			TestTrue(TEXT("Cancellation returns no partial success"), Page.Contents.IsEmpty() && Page.NextCursor.IsEmpty());
		});

		It("Preserves trailing NUL after incremental ASCII classification.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("AsciiTrailingNul.txt"));
			TArray<uint8> Bytes;
			Bytes.Init('x', 120000);
			Bytes.Add(0);
			TestTrue(TEXT("ASCII fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			FString Expected = FString::ChrN(120000, TEXT('x'));
			const TCHAR Nul = 0;
			Expected.AppendChars(&Nul, 1);
			TestEqual(TEXT("Expected fixture includes the final NUL"), Expected.Len(), Bytes.Num());
			FString Actual, Cursor;
			for (int32 Index = 0; Index < 8; ++Index)
			{
				const FFileSystemTextReadResult Page = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 1000, Cursor);
				const FString Decoded = UE::FileSystemToolset::Tests::Text::DecodePage(*this, Page);
				AddInfo(FString::Printf(TEXT("TRAILING_NUL Page=%d Encoding=%s ContentsLength=%d DecodedLength=%d EncodedNulAtEnd=%d Truncated=%d"), Index, *Page.ContentsEncoding, Page.Contents.Len(), Decoded.Len(), Page.Contents.EndsWith(TEXT("\\u0000\"")), Page.bTruncated));
				Actual += Decoded;
				if (!Page.bTruncated) { break; }
				Cursor = Page.NextCursor;
			}
			AddInfo(FString::Printf(TEXT("TRAILING_NUL ActualLength=%d ExpectedLength=%d"), Actual.Len(), Expected.Len()));
			TestTrue(TEXT("Trailing NUL is preserved across known-ASCII pages"), Actual.GetCharArray() == Expected.GetCharArray());
		});

		It("Stops an escape-heavy EOF probe when its complete response cannot fit.", [this]()
		{
			using namespace UE::FileSystemToolset::Private;
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("ProbeAmplification.txt"));
			TArray<uint8> Bytes = { 0xef, 0xbb, 0xbf };
			for (int32 Index = 0; Index < 800; ++Index) { Bytes.Add('a'); }
			Bytes.Add('\n');
			Bytes.AddZeroed(3000);
			TestTrue(TEXT("Probe fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath));
			FFileSystemTextReadResult Page;
			FString Error;
			FTextReadStatistics Statistics;
			TestTrue(TEXT("Probe falls back to a valid page"), TryReadTextFileRange(FilePath, 1, 1000, FString(), []() { return false; }, Page, Error, 1024, &Statistics));
			TestTrue(TEXT("EOF probe was exercised"), Statistics.CompleteTailProbes > 0);
			TestTrue(TEXT("Probe stops without reading its entire escaping tail"), Statistics.EofProbeBytesRead <= TextReadStagingChunkBytes);
			TestTrue(TEXT("Overall source read remains near returned bytes"), Statistics.SourceBytesRead <= Page.Contents.Len() + 2 * TextReadStagingChunkBytes + 3);
			TestTrue(TEXT("Original page remains plain and resumable"), Page.ContentsEncoding == TEXT("text") && Page.bTruncated && !Page.NextCursor.IsEmpty());
			TestTrue(TEXT("Probe did not contaminate returned contents"), Page.Contents == FString::ChrN(Page.Contents.Len(), TEXT('a')));
			AddInfo(FString::Printf(TEXT("EOF_AMPLIFICATION Read=%lld ProbeRead=%lld Advanced=%d"), Statistics.SourceBytesRead, Statistics.EofProbeBytesRead, Page.Contents.Len()));
		});

		It("Bounds source read amplification for escape-heavy continuation pages.", [this]()
		{
			using namespace UE::FileSystemToolset::Private;
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Amplification.txt"));
			for (const uint8 Character : { uint8(0), uint8(1), uint8('\\'), uint8('"') })
			{
				for (const int32 Format : { 0, 1, 2 })
				{
					TArray<uint8> Bytes = Format == 0 ? TArray<uint8>{ 0xef, 0xbb, 0xbf } : Format == 1 ? TArray<uint8>{ 0xff, 0xfe } : TArray<uint8>{ 0xfe, 0xff };
					const int32 BomBytes = Bytes.Num();
					for (int32 Index = 0; Index < 1024 * 1024; ++Index)
					{
						Bytes.Add(Format == 2 ? 0 : Character);
						if (Format != 0) { Bytes.Add(Format == 2 ? Character : 0); }
					}
					if (!TestTrue(TEXT("Amplification fixture written"), FFileHelper::SaveArrayToFile(Bytes, *FilePath))) { return; }
					for (const int32 Budget : { 1024, 80000 })
					{
						FString Cursor;
						int64 Offset = BomBytes, TotalRead = 0, TotalDecoded = 0, TotalAdvanced = 0;
						for (int32 PageIndex = 0; PageIndex < 3; ++PageIndex)
						{
							FFileSystemTextReadResult Page;
							FString Error;
							FTextReadStatistics Statistics;
							if (!TestTrue(TEXT("Measured page succeeds"), TryReadTextFileRange(FilePath, 1, 1000, Cursor, []() { return false; }, Page, Error, Budget, &Statistics))) { return; }
							TArray<FString> Fields;
							Page.NextCursor.ParseIntoArray(Fields, TEXT("|"), false);
							if (!TestEqual(TEXT("Measured page continues"), Fields.Num(), 8)) { return; }
							const int64 NextOffset = FCString::Atoi64(*Fields[4]);
							const int64 Advanced = NextOffset - Offset;
							const FString Decoded = UE::FileSystemToolset::Tests::Text::DecodePage(*this, Page);
							TestTrue(TEXT("Complete response fits"), GetTextReadResponseCharacters(Page) <= Budget);
							TestEqual(TEXT("Source advance matches decoded characters"), Advanced, int64(Decoded.Len()) * (Format == 0 ? 1 : 2));
							TestTrue(TEXT("All decoded characters preserved"), Decoded.GetCharArray() == FString::ChrN(Decoded.Len(), static_cast<TCHAR>(Character)).GetCharArray());
							TestEqual(TEXT("BOM needs no encoding lookahead"), Statistics.EncodingLookaheadBytes, int64(0));
							TestEqual(TEXT("Long line needs no EOF probe"), Statistics.EofProbeBytesRead, int64(0));
							TestTrue(TEXT("Read bytes stay within two small chunks of cursor advancement"), Statistics.SourceBytesRead <= Advanced + 2 * TextReadStagingChunkBytes + 3);
							TestTrue(TEXT("Decoded bytes stay linear in cursor advancement"), Statistics.SourceBytesDecoded <= 2 * (Advanced + 2 * TextReadStagingChunkBytes));
							TotalRead += Statistics.SourceBytesRead; TotalDecoded += Statistics.SourceBytesDecoded; TotalAdvanced += Advanced;
							Offset = NextOffset; Cursor = Page.NextCursor;
						}
						AddInfo(FString::Printf(TEXT("AMPLIFICATION Character=%d Format=%d Budget=%d Read=%lld Decoded=%lld Advanced=%lld"), Character, Format, Budget, TotalRead, TotalDecoded, TotalAdvanced));
					}
				}
			}
		});

		It("Rejects malformed cross-file and stale continuation cursors.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Cursor.txt"));
			const FString OtherPath = FPaths::Combine(TemporaryDirectory, TEXT("Other.txt"));
			TestTrue(TEXT("Cursor fixture written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo\n"), false));
			TestTrue(TEXT("Other fixture written"), UFileSystemToolset::WriteTextFile(OtherPath, TEXT("one\ntwo\n"), false));
			const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 1);
			for (const FString& Cursor : TArray<FString>{ TEXT("not-a-cursor"), First.NextCursor + TEXT("|extra"), FString::ChrN(64 * 1024 + 1, TEXT('x')) })
			{
				TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Result(UFileSystemToolset::ReadTextFile(FilePath, 1, 1000, Cursor));
				UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Result.Get());
				TestTrue(TEXT("Malformed cursor reports an error"), Result->Error.Contains(TEXT("cursor")));
				TestTrue(TEXT("No contents on cursor failure"), Result->Value.Contents.IsEmpty());
			}
			TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Other(UFileSystemToolset::ReadTextFile(OtherPath, 1, 1000, First.NextCursor));
			UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Other.Get());
			TestFalse(TEXT("Cross-file cursor rejected"), Other->Error.IsEmpty());
			TestTrue(TEXT("File replaced"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("z"), true));
			TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Stale(UFileSystemToolset::ReadTextFile(FilePath, 1, 1000, First.NextCursor));
			UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Stale.Get());
			TestTrue(TEXT("Changed file reports a stale cursor"), Stale->Error.Contains(TEXT("changed")));
			TestTrue(TEXT("No continuation on failure"), Stale->Value.NextCursor.IsEmpty());
		});

#if PLATFORM_LINUX
		It("Rejects cursors for distinct paths differing only by case.", [this]()
		{
			const FString UpperPath = FPaths::Combine(TemporaryDirectory, TEXT("CaseCursor.txt"));
			const FString LowerPath = FPaths::Combine(TemporaryDirectory, TEXT("casecursor.txt"));
			// Linux FileExists can match the other case, so do not use WriteTextFile's no-overwrite check for these fixtures.
			if (!TestTrue(TEXT("Upper fixture written"), FFileHelper::SaveStringToFile(TEXT("one\nAAA\n"), *UpperPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))) { return; }
			if (!TestTrue(TEXT("Lower fixture written"), FFileHelper::SaveStringToFile(TEXT("one\nBBB\n"), *LowerPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))) { return; }
			struct stat UpperInfo = {};
			struct stat LowerInfo = {};
			if (!TestEqual(TEXT("Upper fixture exists with exact case"), stat(TCHAR_TO_UTF8(*UpperPath), &UpperInfo), 0)) { return; }
			if (!TestEqual(TEXT("Lower fixture exists with exact case"), stat(TCHAR_TO_UTF8(*LowerPath), &LowerInfo), 0)) { return; }
			if (!TestTrue(TEXT("Fixtures are distinct files"), UpperInfo.st_dev != LowerInfo.st_dev || UpperInfo.st_ino != LowerInfo.st_ino)) { return; }
			TestEqual(TEXT("Upper fixture byte count"), static_cast<int64>(UpperInfo.st_size), int64(8));
			TestEqual(TEXT("Matching fixture sizes"), static_cast<int64>(LowerInfo.st_size), static_cast<int64>(UpperInfo.st_size));
			TestEqual(TEXT("Upper fixture contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, UpperPath), FString(TEXT("one\nAAA\n")));
			TestEqual(TEXT("Lower fixture contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, LowerPath), FString(TEXT("one\nBBB\n")));
			if (!TestTrue(TEXT("Matching timestamps set"), IFileManager::Get().SetTimeStamp(*LowerPath, IFileManager::Get().GetTimeStamp(*UpperPath)))) { return; }
			TestEqual(TEXT("Matching fixture timestamps"), IFileManager::Get().GetTimeStamp(*LowerPath), IFileManager::Get().GetTimeStamp(*UpperPath));
			for (const bool bUpperSource : { true, false })
			{
				const FString& SourcePath = bUpperSource ? UpperPath : LowerPath;
				const FString& OtherPath = bUpperSource ? LowerPath : UpperPath;
				TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> First(UFileSystemToolset::ReadTextFile(SourcePath, 1, 1));
				if (!UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, First.Get())) { return; }
				if (!TestTrue(TEXT("First page succeeds"), First->Error.IsEmpty())) { return; }
				TestEqual(TEXT("First page contents"), First->Value.Contents, FString(TEXT("one\n")));
				if (!TestFalse(TEXT("First page issues a cursor"), First->Value.NextCursor.IsEmpty())) { return; }
				TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Same(UFileSystemToolset::ReadTextFile(SourcePath, 1, 1000, First->Value.NextCursor));
				if (!UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Same.Get())) { return; }
				if (!TestTrue(TEXT("Same-file cursor succeeds"), Same->Error.IsEmpty())) { return; }
				TestEqual(TEXT("Same-file continuation contents"), Same->Value.Contents, FString(bUpperSource ? TEXT("AAA\n") : TEXT("BBB\n")));
				TestTrue(TEXT("Same-file continuation reaches EOF"), Same->Value.NextCursor.IsEmpty());
				TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Other(UFileSystemToolset::ReadTextFile(OtherPath, 1, 1000, First->Value.NextCursor));
				if (!UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Other.Get())) { return; }
				TestTrue(TEXT("Case-distinct cross-file cursor rejected"), Other->Error.Contains(TEXT("Invalid text read continuation cursor")));
				TestTrue(TEXT("No contents on path mismatch"), Other->Value.Contents.IsEmpty());
				TestTrue(TEXT("No continuation on path mismatch"), Other->Value.NextCursor.IsEmpty());
			}
		});
#endif

		It("Rejects same-size files whose modification timestamp changed.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Timestamp.txt"));
			TestTrue(TEXT("Fixture written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo\n"), false));
			const FFileSystemTextReadResult First = UE::FileSystemToolset::Tests::Text::ReadTextFile(*this, FilePath, 1, 1);
			const FDateTime OriginalTime = IFileManager::Get().GetTimeStamp(*FilePath);
			TestTrue(TEXT("Timestamp advanced"), IFileManager::Get().SetTimeStamp(*FilePath, OriginalTime + FTimespan::FromSeconds(2)));
			TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Result(UFileSystemToolset::ReadTextFile(FilePath, 1, 1000, First.NextCursor));
			UE::FileSystemToolset::Tests::Text::WaitForAsyncCompletion(*this, Result.Get());
			TestTrue(TEXT("Timestamp change invalidates the cursor"), Result->Error.Contains(TEXT("changed")));
		});

		It("Cancels bounded reads and long-line encoding lookahead without returning partial results.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Canceled.txt"));
			TestTrue(TEXT("Large fixture written"), UFileSystemToolset::WriteTextFile(FilePath, FString::ChrN(3 * UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes, TEXT('x')), false));
			for (const int32 CancelAt : { 1, 34 })
			{
				FFileSystemTextReadResult Result;
				FString Error;
				int32 PollCount = 0;
				TestFalse(TEXT("Cancellation fails the read"), UE::FileSystemToolset::Private::TryReadTextFileRange(FilePath, 1, 1000, FString(), [&PollCount, CancelAt]() { return ++PollCount >= CancelAt; }, Result, Error));
				TestTrue(TEXT("Cancellation error returned"), Error.Contains(TEXT("canceled")));
				TestTrue(TEXT("Partial results cleared"), Result.Contents.IsEmpty() && Result.NextCursor.IsEmpty());
			}
		});

		It("Rejects an empty text path.", [this]()
		{
			TestTrue(TEXT("Contents are empty"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, TEXT("")).IsEmpty());
		});
	});

	Describe(TEXT("WriteTextFile"), [this]()
	{
		It("Writes new files as UTF-8 without a byte order mark.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Utf8Write.txt"));
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("caf\u00e9"), false));
			TArray<uint8> Bytes;
			TestTrue(TEXT("File read"), FFileHelper::LoadFileToArray(Bytes, *FilePath));
			const TArray<uint8> ExpectedBytes = { 'c', 'a', 'f', 0xc3, 0xa9 };
			TestTrue(TEXT("UTF-8 bytes"), Bytes == ExpectedBytes);
		});

		It("Accepts ASCII text below and at the 1 MiB limit.", [this]()
		{
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			for (const int32 Length : { Limit - 1, Limit })
			{
				const FString FilePath = FPaths::Combine(TemporaryDirectory, FString::Printf(TEXT("Boundary%d.txt"), Length));
				const FString Contents = FString::ChrN(Length, TEXT('x'));
				TestTrue(TEXT("Boundary file written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
				TestEqual(TEXT("UTF-8 file size"), IFileManager::Get().FileSize(*FilePath), int64(Length));
				TestTrue(TEXT("Boundary text reads back"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath).GetCharArray() == Contents.GetCharArray());
			}
		});

		It("Accepts multibyte UTF-8 text at the 1 MiB limit.", [this]()
		{
			const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Utf8Boundary.txt"));
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			const FString Contents = FString::ChrN(Limit - 2, TEXT('x')) + TEXT("\u00e9");
			TestTrue(TEXT("Multibyte boundary file written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
			TestEqual(TEXT("UTF-8 file size"), IFileManager::Get().FileSize(*FilePath), int64(Limit));
			TestTrue(TEXT("Multibyte text reads back"), UE::FileSystemToolset::Tests::Text::ReadAllPages(*this, FilePath).GetCharArray() == Contents.GetCharArray());
		});

		It("Writes single-line and multiline UTF-8 files larger than the response budget.", [this]()
		{
			const int32 Limit = static_cast<int32>(UE::FileSystemToolset::Tests::Text::LargeTextFixtureBytes);
			const TArray<FString> ContentsCases = {
				FString::ChrN(2 * Limit + 1, TEXT('x')),
				FString::ChrN(Limit - 1, TEXT('x')) + TEXT("\u00e9"),
				FString::ChrN(Limit, TEXT('x')) + TEXT("\n") + FString::ChrN(Limit, TEXT('y'))
			};
			for (const FString& Contents : ContentsCases)
			{
				const FString FilePath = FPaths::Combine(TemporaryDirectory, FGuid::NewGuid().ToString() + TEXT(".txt"));
				TestTrue(TEXT("Large file written"), UFileSystemToolset::WriteTextFile(FilePath, Contents, false));
				FString StoredContents;
				TestTrue(TEXT("Large file loaded"), FFileHelper::LoadFileToString(StoredContents, *FilePath));
				TestEqual(TEXT("Stored text is exact"), StoredContents, Contents);
			}
		});

		It("Requires approval before replacing a file.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Overwrite.txt"));
			TestTrue(TEXT("Original file written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("original"), false));
			TestFalse(TEXT("Replacement rejected"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("rejected"), false));
			TestEqual(TEXT("Original contents preserved"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("original")));
			TestTrue(TEXT("Replacement approved"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("replacement"), true));
			TestEqual(TEXT("Replacement contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("replacement")));
		});

		It("Reports a direct write failure.", [this]()
		{
			TestFalse(TEXT("Empty path rejected"), UFileSystemToolset::WriteTextFile(TEXT(""), TEXT("contents"), false));
		});
	});

	Describe(TEXT("EditTextByAnchor"), [this]()
	{
		It("Replaces the anchor, including part of a line.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Replace.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha beta gamma\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta"), TEXT("BETA"), EFileSystemEditMode::Replace), 1);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("alpha BETA gamma\n")));
		});

		It("Deletes the anchor when the text is empty.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("DeleteAnchor.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha beta gamma\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta "), TEXT(""), EFileSystemEditMode::Replace), 1);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("alpha gamma\n")));
		});

		It("Matches a multi-line anchor against a file that uses CRLF.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Crlf.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha\r\nbeta\r\ngamma\r\n"), false);
			// The caller writes LF and the file holds CRLF. A verbatim match would find nothing.
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("alpha\nbeta"), TEXT("one\ntwo"), EFileSystemEditMode::Replace), 3);
			TestEqual(TEXT("Untouched lines keep CRLF"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\r\ntwo\r\ngamma\r\n")));
		});

		It("Matches a multi-line anchor against a file that uses LF.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Lf.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha\nbeta\ngamma\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("alpha\r\nbeta"), TEXT("one\r\ntwo"), EFileSystemEditMode::Replace), 3);
			TestEqual(TEXT("Untouched lines keep LF"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\ntwo\ngamma\n")));
		});

		It("Matches an exact anchor with mixed line endings.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("MixedAnchor.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha\r\nbeta\ngamma\r\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("alpha\r\nbeta\ngamma"), TEXT("updated"), EFileSystemEditMode::Replace), 1);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("updated\r\n")));
		});

		It("Inserts above the line holding the anchor.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Above.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha\nbeta\ngamma\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta"), TEXT("inserted"), EFileSystemEditMode::InsertBefore), 4);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("alpha\ninserted\nbeta\ngamma\n")));
		});

		It("Inserts below the line holding the anchor.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Below.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha\nbeta\ngamma\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta"), TEXT("inserted"), EFileSystemEditMode::InsertAfter), 4);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("alpha\nbeta\ninserted\ngamma\n")));
		});

		It("Inserts below an anchor that spans several lines.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Spanning.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha\nbeta\ngamma\n"), false);
			// The anchor ends on the beta line, so the text lands after beta rather than after alpha.
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("alpha\nbeta"), TEXT("inserted"), EFileSystemEditMode::InsertAfter), 4);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("alpha\nbeta\ninserted\ngamma\n")));
		});

		It("Inserts below the last line.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Last.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("alpha\nbeta\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta"), TEXT("gamma"), EFileSystemEditMode::InsertAfter), 3);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("alpha\nbeta\ngamma\n")));
		});

		It("Inserts below a last line without an ending.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("InsertAfterWithoutEnding.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("two"), TEXT("three"), EFileSystemEditMode::InsertAfter), 3);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\ntwo\nthree")));
		});

		It("Rejects a repeated anchor in every mode.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Ambiguous.txt"));
			const FString Original = TEXT("beta\nalpha\nbeta\n");
			UFileSystemToolset::WriteTextFile(FilePath, Original, false);
			// Direct C++ calls return -1 because RaiseScriptError has no script stack frame.
			TestEqual(TEXT("Replace rejected"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta"), TEXT("x"), EFileSystemEditMode::Replace), -1);
			TestEqual(TEXT("InsertBefore rejected"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta"), TEXT("x"), EFileSystemEditMode::InsertBefore), -1);
			TestEqual(TEXT("InsertAfter rejected"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta"), TEXT("x"), EFileSystemEditMode::InsertAfter), -1);
			TestEqual(TEXT("File untouched"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), Original);
		});

		It("Rejects overlapping anchor matches.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Overlapping.txt"));
			const FString Original = TEXT("aaa");
			UFileSystemToolset::WriteTextFile(FilePath, Original, false);
			TestEqual(TEXT("Overlapping anchor rejected"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("aa"), TEXT("x"), EFileSystemEditMode::Replace), -1);
			TestEqual(TEXT("File untouched"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), Original);
		});

		It("Rejects an anchor that is absent or empty.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Absent.txt"));
			const FString Original = TEXT("alpha\nbeta\n");
			UFileSystemToolset::WriteTextFile(FilePath, Original, false);
			TestEqual(TEXT("Absent anchor"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("delta"), TEXT("x"), EFileSystemEditMode::InsertAfter), -1);
			TestEqual(TEXT("Empty anchor"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT(""), TEXT("x"), EFileSystemEditMode::InsertAfter), -1);
			TestEqual(TEXT("File untouched"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), Original);
		});

		It("Rejects an invalid edit mode.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("InvalidMode.txt"));
			const FString Original = TEXT("alpha beta\n");
			TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, Original, false));
			TestEqual(TEXT("Invalid mode rejected"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("beta"), TEXT("BETA"), static_cast<EFileSystemEditMode>(255)), -1);
			TestEqual(TEXT("File unchanged"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), Original);
		});

		It("Refuses to edit a file that does not exist.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Absent"), TEXT("NoSuchFile.txt"));
			AddExpectedMessagePlain(FString::Printf(TEXT("Failed to read file '%s' error."), *FilePath), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Exact, 1);
			TestEqual(TEXT("Edit refused"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("anchor"), TEXT("x"), EFileSystemEditMode::Replace), -1);
			TestFalse(TEXT("Nothing was created"), IFileManager::Get().FileExists(*FilePath));
		});

		It("Refuses an edit result above 1 MiB.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("LargeResult.txt"));
			TestTrue(TEXT("Original file written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("anchor"), false));
			TestEqual(TEXT("Edit refused"), UFileSystemToolset::EditTextByAnchor(FilePath, TEXT("anchor"), FString::ChrN(UE::FileSystemToolset::Private::MaximumEditableTextFileBytes + 1, TEXT('x')), EFileSystemEditMode::Replace), -1);
			TestEqual(TEXT("Original contents preserved"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("anchor")));
		});
	});

	Describe(TEXT("EditTextByLineRange"), [this]()
	{
		It("Replaces a range of lines.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Lines.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo\nthree\nfour\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 3, TEXT("TWO\nTHREE\nEXTRA"), EFileSystemEditMode::Replace), 5);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\nTWO\nTHREE\nEXTRA\nfour\n")));
		});

		It("Inserts before a line range.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Insert.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("inserted"), EFileSystemEditMode::InsertBefore), 3);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\ninserted\ntwo\n")));
		});

		It("Inserts after the last line.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Append.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("three"), EFileSystemEditMode::InsertAfter), 3);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\ntwo\nthree\n")));
		});

		It("Appends after a last line without an ending.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("AppendWithoutEnding.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("three"), EFileSystemEditMode::InsertAfter), 3);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\ntwo\nthree")));
		});

		It("Deletes a range when the text is empty.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("DeleteRange.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo\nthree\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT(""), EFileSystemEditMode::Replace), 2);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\nthree\n")));
		});

		It("Reports zero lines after successfully emptying a file.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Empty.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 1, 1, TEXT(""), EFileSystemEditMode::Replace), 0);
			TestTrue(TEXT("File is empty"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath).IsEmpty());
		});

		It("Rejects an edit that does not change the file.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Unchanged.txt"));
			TestTrue(TEXT("File written"), FFileHelper::SaveStringToFile(TEXT("one\ntwo\n"), *FilePath));
			TestEqual(TEXT("Edit rejected"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("two"), EFileSystemEditMode::Replace), -1);
			TestEqual(TEXT("Contents unchanged"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\ntwo\n")));
		});

	#if PLATFORM_UNIX || PLATFORM_MAC
		It("Preserves file permissions while editing.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Permissions.txt"));
			TestTrue(TEXT("File written"), FFileHelper::SaveStringToFile(TEXT("one\ntwo\n"), *FilePath));
			TestEqual(TEXT("Permissions set"), chmod(TCHAR_TO_UTF8(*FilePath), 0640), 0);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("changed"), EFileSystemEditMode::Replace), 2);
			struct stat FileInfo;
			TestEqual(TEXT("File status read"), stat(TCHAR_TO_UTF8(*FilePath), &FileInfo), 0);
			TestEqual(TEXT("Permissions preserved"), FileInfo.st_mode & 07777, static_cast<mode_t>(0640));
		});
	#endif

		It("Preserves UTF-8 without a byte order mark while editing.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Utf8.txt"));
			TestTrue(TEXT("UTF-8 file written"), FFileHelper::SaveStringToFile(TEXT("caf\u00e9\nsecond\n"), *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("changed"), EFileSystemEditMode::Replace), 2);
			TArray<uint8> Bytes;
			TestTrue(TEXT("Edited bytes read"), FFileHelper::LoadFileToArray(Bytes, *FilePath));
			TestTrue(TEXT("No UTF-16 byte order mark"), Bytes.Num() < 2 || Bytes[0] != 0xff || Bytes[1] != 0xfe);
			TestTrue(TEXT("No UTF-8 byte order mark"), Bytes.Num() < 3 || Bytes[0] != 0xef || Bytes[1] != 0xbb || Bytes[2] != 0xbf);
		});

		It("Preserves an empty UTF-8 byte order mark while editing.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("EmptyUtf8Bom.txt"));
			TestTrue(TEXT("UTF-8 file written"), FFileHelper::SaveStringToFile(TEXT("x"), *FilePath, FFileHelper::EEncodingOptions::ForceUTF8));
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 1, 1, TEXT(""), EFileSystemEditMode::Replace), 0);
			TArray<uint8> Bytes;
			TestTrue(TEXT("Edited bytes read"), FFileHelper::LoadFileToArray(Bytes, *FilePath));
			const TArray<uint8> ExpectedBytes = { 0xef, 0xbb, 0xbf };
			TestTrue(TEXT("UTF-8 byte order mark preserved"), Bytes == ExpectedBytes);
		});

		It("Preserves an empty UTF-16 byte order mark while editing.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("EmptyUtf16Bom.txt"));
			TestTrue(TEXT("UTF-16 file written"), FFileHelper::SaveStringToFile(TEXT("x"), *FilePath, FFileHelper::EEncodingOptions::ForceUnicode));
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 1, 1, TEXT(""), EFileSystemEditMode::Replace), 0);
			TArray<uint8> Bytes;
			TestTrue(TEXT("Edited bytes read"), FFileHelper::LoadFileToArray(Bytes, *FilePath));
			const TArray<uint8> ExpectedBytes = { 0xff, 0xfe };
			TestTrue(TEXT("UTF-16 byte order mark preserved"), Bytes == ExpectedBytes);
		});

		It("Rejects invalid UTF-8 with a byte order mark while editing.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("InvalidUtf8Bom.txt"));
			const TArray<uint8> OriginalBytes = { 0xef, 0xbb, 0xbf, 'x', 0xff };
			TestTrue(TEXT("Invalid UTF-8 file written"), FFileHelper::SaveArrayToFile(OriginalBytes, *FilePath));
			TestEqual(TEXT("Edit rejected"), UFileSystemToolset::EditTextByLineRange(FilePath, 1, 1, TEXT("changed"), EFileSystemEditMode::Replace), -1);
			TArray<uint8> Bytes;
			TestTrue(TEXT("Original bytes read"), FFileHelper::LoadFileToArray(Bytes, *FilePath));
			TestTrue(TEXT("Original bytes preserved"), Bytes == OriginalBytes);
		});

		It("Rejects incomplete UTF-16 while editing.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("IncompleteUtf16.txt"));
			const TArray<uint8> OriginalBytes = { 0xff, 0xfe, 'x' };
			TestTrue(TEXT("Incomplete UTF-16 file written"), FFileHelper::SaveArrayToFile(OriginalBytes, *FilePath));
			TestEqual(TEXT("Edit rejected"), UFileSystemToolset::EditTextByLineRange(FilePath, 1, 1, TEXT("changed"), EFileSystemEditMode::Replace), -1);
			TArray<uint8> Bytes;
			TestTrue(TEXT("Original bytes read"), FFileHelper::LoadFileToArray(Bytes, *FilePath));
			TestTrue(TEXT("Original bytes preserved"), Bytes == OriginalBytes);
		});

	#if !PLATFORM_TCHAR_IS_UTF8CHAR
		It("Preserves legacy single-byte text while editing.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("LegacySingleByte.txt"));
			const TArray<uint8> OriginalBytes = { 'c', 'a', 'f', 0xe9, '\n', 's', 'e', 'c', 'o', 'n', 'd', '\n' };
			TestTrue(TEXT("Legacy single-byte file written"), FFileHelper::SaveArrayToFile(OriginalBytes, *FilePath));
			TestEqual(TEXT("Legacy single-byte contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("caf\u00e9\nsecond\n")));
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("changed"), EFileSystemEditMode::Replace), 2);
			TArray<uint8> EditedBytes;
			TestTrue(TEXT("Edited bytes read"), FFileHelper::LoadFileToArray(EditedBytes, *FilePath));
			const TArray<uint8> ExpectedBytes = { 'c', 'a', 'f', 0xe9, '\n', 'c', 'h', 'a', 'n', 'g', 'e', 'd', '\n' };
			TestTrue(TEXT("Legacy single-byte bytes preserved"), EditedBytes == ExpectedBytes);
		});
	#endif

		It("Keeps a file without a trailing line ending from gaining one.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("NoTrailing.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\ntwo"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("TWO"), EFileSystemEditMode::Replace), 2);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\nTWO")));
		});

		It("Writes replacement lines with the ending the file already uses.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("CrlfLines.txt"));
			UFileSystemToolset::WriteTextFile(FilePath, TEXT("one\r\ntwo\r\nthree\r\n"), false);
			TestEqual(TEXT("Line count"), UFileSystemToolset::EditTextByLineRange(FilePath, 2, 2, TEXT("TWO\nTWOB"), EFileSystemEditMode::Replace), 4);
			TestEqual(TEXT("Contents"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), FString(TEXT("one\r\nTWO\r\nTWOB\r\nthree\r\n")));
		});

		It("Rejects a line range outside the file.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Range.txt"));
			const FString Original = TEXT("one\ntwo\n");
			UFileSystemToolset::WriteTextFile(FilePath, Original, false);
			TestEqual(TEXT("Rejected start"), UFileSystemToolset::EditTextByLineRange(FilePath, 4, 4, TEXT("x"), EFileSystemEditMode::Replace), -1);
			TestEqual(TEXT("Rejected end"), UFileSystemToolset::EditTextByLineRange(FilePath, 1, 5, TEXT("x"), EFileSystemEditMode::Replace), -1);
			TestEqual(TEXT("File untouched"), UE::FileSystemToolset::Tests::Text::ReadTextFileContents(*this, FilePath), Original);
		});

		It("Refuses to edit a file that does not exist.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Absent"), TEXT("NoSuchFile.txt"));
			AddExpectedMessagePlain(FString::Printf(TEXT("Failed to read file '%s' error."), *FilePath), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Exact, 1);
			TestEqual(TEXT("Edit refused"), UFileSystemToolset::EditTextByLineRange(FilePath, 1, 1, TEXT("text"), EFileSystemEditMode::InsertBefore), -1);
			TestFalse(TEXT("Nothing was created"), IFileManager::Get().FileExists(*FilePath));
		});

		It("Refuses to edit a file above 1 MiB rather than truncating it.", [this]()
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("TooLarge.txt"));
			const int32 OriginalLength = static_cast<int32>(UE::FileSystemToolset::Private::MaximumEditableTextFileBytes + 1);
			TestTrue(TEXT("Large fixture written"), FFileHelper::SaveStringToFile(FString::ChrN(OriginalLength, TEXT('x')), *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
			// A failed read must not truncate the file.
			TestEqual(TEXT("Refused"), UFileSystemToolset::EditTextByLineRange(FilePath, 1, 1, TEXT("tiny"), EFileSystemEditMode::InsertBefore), -1);
			TestEqual(TEXT("File left intact"), IFileManager::Get().FileSize(*FilePath), int64(OriginalLength));
		});

	});
}

#endif
