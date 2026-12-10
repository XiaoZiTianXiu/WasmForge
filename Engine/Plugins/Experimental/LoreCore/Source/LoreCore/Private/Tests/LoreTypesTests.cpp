// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "LoreTypes.h"
#include "LoreTestCommon.h"

#include <type_traits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{

/**
 * A lore_string_t as LoreLib would hand us one in a callback
 */
lore_string_t MakeLorelibString(const TArray<UTF8CHAR>& InBytes)
{
	return lore_string_t{ reinterpret_cast<const char*>(InBytes.GetData()),
						  StaticCast<uintptr_t>(InBytes.Num()) };
}

/**
 * A lore_string_array_t as LoreLib would hand us one in a callback. The spans it points at have to
 * outlive it, so the caller keeps the TArray alive.
 */
lore_string_array_t MakeLorelibStringArray(const TArray<lore_string_t>& InElements)
{
	return lore_string_array_t{ InElements.GetData(), StaticCast<uintptr_t>(InElements.Num()) };
}

TArray<UTF8CHAR> EncodeUtf8(FStringView InString)
{
	const auto Converted = StringCast<UTF8CHAR>(InString.GetData(), InString.Len());
	TArray<UTF8CHAR> Bytes;
	Bytes.Append(Converted.Get(), Converted.Length());

	return Bytes;
}

/**
 * A lore_trace_location_t as LoreLib would hand us one in a callback. The spans it points at have to
 * outlive it, so the caller keeps the TArrays alive.
 */
lore_trace_location_t MakeLorelibTraceLocation(
	const TArray<UTF8CHAR>& InFile, uint32 InLine, uint32 InColumn, const TArray<UTF8CHAR>& InContext)
{
	return lore_trace_location_t{
		MakeLorelibString(InFile), InLine, InColumn, MakeLorelibString(InContext) };
}

} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreStringConversionTest,
	"LoreCore.LoreTypes.StringConversion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreStringConversionTest::RunTest(const FString& Parameters)
{
	// Round trips: UE -> UTF-8 -> UE.
	for (const TCHAR* Text : { TEXT("hello world"), LoreTestCommon::MultiByteText, TEXT("") })
	{
		const FLoreString Wrapped(Text);
		const lore_string_t Native = Wrapped;

		TestEqual(FString::Printf(TEXT("Round trips '%s' through the native span"), Text),
			FLoreStringView(Native).ToString(), FString(Text));

		// The owning string has no ToString() of its own -- it is write-only, like FLoreGlobalArgs.
		// Reading one back goes through a view, which its lore_string_t conversion makes reachable.
		TestEqual(FString::Printf(TEXT("Round trips '%s' through a view of the owning string"), Text),
			FLoreStringView(Wrapped).ToString(), FString(Text));
	}

	// Byte counts are UTF-8 byte counts, not character counts.
	TestEqual(TEXT("Counts multi-byte UTF-8 bytes"), FLoreString(LoreTestCommon::MultiByteText).NumBytes(), LoreTestCommon::MultiByteBytes);
	TestEqual(TEXT("Counts ASCII bytes"), FLoreString(TEXT("hello")).NumBytes(), 5);

	// Empty.
	const FLoreString Empty;
	TestTrue(TEXT("A default-constructed FLoreString is empty"), Empty.IsEmpty());
	TestEqual(TEXT("An empty FLoreString has no bytes"), Empty.NumBytes(), 0);
	TestTrue(TEXT("An empty FLoreString converts to an empty FString"),
		FLoreStringView(Empty).ToString().IsEmpty());
	TestTrue(TEXT("An empty FString round trips as empty"), FLoreString(TEXT("")).IsEmpty());

	// What we actually hand LoreLib for an empty string: a null span, not a live pointer
	// with zero length.
	const lore_string_t DefaultSpan = Empty;
	TestNull(TEXT("A default-constructed FLoreString yields a null pointer"), DefaultSpan.string);
	TestEqual(TEXT("A default-constructed FLoreString yields zero length"),
		StaticCast<int32>(DefaultSpan.length), 0);

	const FLoreString   ConstructedEmpty(TEXT(""));
	const lore_string_t ConstructedEmptySpan = ConstructedEmpty;
	TestNull(TEXT("An FLoreString built from an empty FString yields a null pointer"),
		ConstructedEmptySpan.string);
	TestEqual(TEXT("An FLoreString built from an empty FString yields zero length"),
		StaticCast<int32>(ConstructedEmptySpan.length), 0);

	// The other side of that branch: a populated one hands over a live pointer.
	const FLoreString   Populated(TEXT("hello"));
	const lore_string_t PopulatedSpan = Populated;
	TestNotNull(TEXT("A populated FLoreString yields a pointer"), PopulatedSpan.string);
	TestEqual(TEXT("A populated FLoreString yields its byte count"),
		StaticCast<int32>(PopulatedSpan.length), 5);

	// A null span with length zero is what LoreLib sends for an absent string.
	TestTrue(TEXT("A null span converts to an empty FString"),
		FLoreStringView(lore_string_t{ nullptr, 0 }).ToString().IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreStringViewTest,
	"LoreCore.LoreTypes.StringView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreStringViewTest::RunTest(const FString& Parameters)
{
	// A view borrows; it must not allocate, own, or outlive anything of its own.
	static_assert(std::is_trivially_copyable_v<FLoreStringView>,
		"A view is a borrowed span; copying one must not do work.");
	static_assert(std::is_trivially_destructible_v<FLoreStringView>,
		"A view owns nothing, so it has nothing to release.");

	// Reads a span LoreLib owns, without taking a copy of the bytes.
	for (const TCHAR* Text : { TEXT("hello world"), LoreTestCommon::MultiByteText, TEXT("") })
	{
		const TArray<UTF8CHAR> Bytes = EncodeUtf8(Text);
		const lore_string_t    Span  = MakeLorelibString(Bytes);

		const FLoreStringView View(Span);

		TestEqual(FString::Printf(TEXT("Transcodes '%s' out of a borrowed span"), Text),
			View.ToString(), FString(Text));
		TestEqual(FString::Printf(TEXT("Measures '%s' in UTF-8 bytes"), Text),
			View.NumBytes(), Bytes.Num());
	}

	// Byte counts are byte counts, not character counts.
	{
		const TArray<UTF8CHAR> Bytes = EncodeUtf8(LoreTestCommon::MultiByteText);
		const FLoreStringView  View(MakeLorelibString(Bytes));

		TestEqual(TEXT("Counts multi-byte UTF-8 bytes"), View.NumBytes(), LoreTestCommon::MultiByteBytes);
		TestTrue(TEXT("A multi-byte view is longer in bytes than in UTF-16 units"),
			View.NumBytes() > FCString::Strlen(LoreTestCommon::MultiByteText));
	}

	// A default view is what a falsy event sub-view hands back, so it has to read as empty rather
	// than fault.
	{
		const FLoreStringView Default;

		TestTrue(TEXT("A default view is empty"), Default.IsEmpty());
		TestEqual(TEXT("A default view has no bytes"), Default.NumBytes(), 0);
		TestTrue(TEXT("A default view transcodes to an empty FString"), Default.ToString().IsEmpty());
	}

	// The absent-string shape LoreLib actually sends, and the degenerate one it does not.
	{
		TestTrue(TEXT("A null span reads as empty"),
			FLoreStringView(lore_string_t{ nullptr, 0 }).IsEmpty());

		const TArray<UTF8CHAR> Bytes = EncodeUtf8(TEXT("ignored"));
		const FLoreStringView  ZeroLength(lore_string_t{
			reinterpret_cast<const char*>(Bytes.GetData()), 0 });

		TestTrue(TEXT("A live pointer with zero length reads as empty"), ZeroLength.IsEmpty());
		TestTrue(TEXT("A live pointer with zero length transcodes to an empty FString"),
			ZeroLength.ToString().IsEmpty());
	}

	// A view over an owning string reaches through its lore_string_t conversion. Unambiguous
	// because FLoreString has no conversion to FLoreStringView competing with it.
	{
		const FLoreString Owned(TEXT("owned bytes"));

		TestEqual(TEXT("A view of an owning string reads its text"),
			FLoreStringView(Owned).ToString(), FString(TEXT("owned bytes")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreStringArrayViewTest,
	"LoreCore.LoreTypes.StringArrayView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreStringArrayViewTest::RunTest(const FString& Parameters)
{
	// A view borrows; it must not allocate, own, or outlive anything of its own.
	static_assert(std::is_trivially_copyable_v<FLoreStringArrayView>,
		"A view is a borrowed span; copying one must not do work.");
	static_assert(std::is_trivially_destructible_v<FLoreStringArrayView>,
		"A view owns nothing, so it has nothing to release.");

	const TArray<FString> Source = { TEXT("a"), TEXT("bb"), FString(LoreTestCommon::MultiByteText) };

	// An array LoreLib owns: the element bytes and the element spans both live out here, and the
	// view points at them without copying either.
	TArray<TArray<UTF8CHAR>> Bytes;
	TArray<lore_string_t>    Elements;
	Bytes.Reserve(Source.Num());
	Elements.Reserve(Source.Num());

	for (const FString& String : Source)
	{
		Elements.Add(MakeLorelibString(Bytes.Emplace_GetRef(EncodeUtf8(String))));
	}

	{
		const FLoreStringArrayView View(MakeLorelibStringArray(Elements));

		TestFalse(TEXT("A populated view is not empty"), View.IsEmpty());
		TestEqual(TEXT("Counts every element"), View.Num(), 3);
		TestTrue(TEXT("Transcodes the whole array out of a borrowed span"), View.ToArray() == Source);

		// Indexing reads one element without transcoding the rest.
		TestEqual(TEXT("Element 0 reads its text"), View[0].ToString(), FString(TEXT("a")));
		TestEqual(TEXT("Element 1 reads its text"), View[1].ToString(), FString(TEXT("bb")));
		TestEqual(TEXT("Element 2 reads its text"), View[2].ToString(), FString(LoreTestCommon::MultiByteText));

		// Per element, the byte counts are UTF-8 byte counts.
		TestEqual(TEXT("Element 0 has its own byte count"), View[0].NumBytes(), 1);
		TestEqual(TEXT("Element 1 has its own byte count"), View[1].NumBytes(), 2);
		TestEqual(TEXT("Element 2 has its own byte count"), View[2].NumBytes(), LoreTestCommon::MultiByteBytes);

		// Ranged-for yields the elements in order, as FLoreStringViews into the same buffer.
		TArray<FString> Iterated;
		for (const FLoreStringView Element : View)
		{
			Iterated.Add(Element.ToString());
		}
		TestTrue(TEXT("Iterating yields every element in order"), Iterated == Source);
	}

	// A default view is what a falsy event sub-view hands back, so it has to read as empty rather
	// than fault.
	{
		const FLoreStringArrayView Default;

		TestTrue(TEXT("A default view is empty"), Default.IsEmpty());
		TestEqual(TEXT("A default view has no elements"), Default.Num(), 0);
		TestEqual(TEXT("A default view transcodes to an empty TArray"), Default.ToArray().Num(), 0);
		TestTrue(TEXT("A default view iterates zero times"), Default.begin() == Default.end());
	}

	// The absent-array shape LoreLib actually sends, and the degenerate ones it does not.
	{
		TestTrue(TEXT("A null array reads as empty"),
			FLoreStringArrayView(lore_string_array_t{ nullptr, 0 }).IsEmpty());
		TestEqual(TEXT("A null array transcodes to an empty TArray"),
			FLoreStringArrayView(lore_string_array_t{ nullptr, 0 }).ToArray().Num(), 0);

		const FLoreStringArrayView ZeroCount(lore_string_array_t{ Elements.GetData(), 0 });
		TestTrue(TEXT("A live pointer with zero count reads as empty"), ZeroCount.IsEmpty());
		TestEqual(TEXT("A live pointer with zero count transcodes to an empty TArray"),
			ZeroCount.ToArray().Num(), 0);

		// Num() answers zero here rather than 3, which is what keeps indexing and iteration from
		// walking off a null pointer.
		const FLoreStringArrayView NullWithCount(lore_string_array_t{ nullptr, 3 });
		TestTrue(TEXT("A null pointer with a count reads as empty"), NullWithCount.IsEmpty());
		TestEqual(TEXT("A null pointer with a count reports no elements"), NullWithCount.Num(), 0);
		TestTrue(TEXT("A null pointer with a count iterates zero times"),
			NullWithCount.begin() == NullWithCount.end());
	}

	// A view over an owning array reaches through its lore_string_array_t conversion, the same way
	// a view over an owning string reaches through lore_string_t.
	{
		const FLoreStringArray Owned(Source);

		TestTrue(TEXT("A view of an owning array reads its elements"),
			FLoreStringArrayView(Owned).ToArray() == Source);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreBytesViewTest,
	"LoreCore.LoreTypes.BytesView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreBytesViewTest::RunTest(const FString& Parameters)
{
	// A view borrows; it must not allocate, own, or outlive anything of its own.
	static_assert(std::is_trivially_copyable_v<FLoreBytesView>,
		"A view is a borrowed span; copying one must not do work.");
	static_assert(std::is_trivially_destructible_v<FLoreBytesView>,
		"A view owns nothing, so it has nothing to release.");

	const TArray<uint8> Source = { 1, 2, 3, 4 };

	// Bytes LoreLib owns: the view hands them out in place, without taking a copy.
	{
		const FLoreBytesView View(lore_bytes_t{ Source.GetData(), StaticCast<uintptr_t>(Source.Num()) });

		TestTrue(TEXT("Borrows the source bytes rather than copying them"),
			View.GetDataView().GetData() == Source.GetData());
		TestEqual(TEXT("Spans every byte"), View.GetDataView().Num(), Source.Num());
	}

	// A default view is what a falsy event sub-view hands back, so it has to borrow nothing rather
	// than fault.
	TestTrue(TEXT("A default view borrows nothing"), FLoreBytesView().GetDataView().IsEmpty());

	// The degenerate shapes LoreLib does not send.
	{
		TestTrue(TEXT("A live pointer with zero length borrows nothing"),
			FLoreBytesView(lore_bytes_t{ Source.GetData(), 0 }).GetDataView().IsEmpty());

		// An empty span here rather than a 3-byte one, which is what keeps a reader from walking off
		// a null pointer.
		TestTrue(TEXT("A null pointer with a length borrows nothing"),
			FLoreBytesView(lore_bytes_t{ nullptr, 3 }).GetDataView().IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreTraceLocationViewTest,
	"LoreCore.LoreTypes.TraceLocationView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreTraceLocationViewTest::RunTest(const FString& Parameters)
{
	// A view borrows; it must not allocate, own, or outlive anything of its own.
	static_assert(std::is_trivially_copyable_v<FLoreTraceLocationView>,
		"A view is a borrowed pointer; copying one must not do work.");
	static_assert(std::is_trivially_destructible_v<FLoreTraceLocationView>,
		"A view owns nothing, so it has nothing to release.");

	const TArray<UTF8CHAR> File    = EncodeUtf8(TEXT("src/lib.rs"));
	const TArray<UTF8CHAR> Context = EncodeUtf8(LoreTestCommon::MultiByteText);

	// A location LoreLib owns: the strings live out here, and the view points at them without
	// copying either.
	{
		const lore_trace_location_t Native = MakeLorelibTraceLocation(File, 42, 7, Context);
		const FLoreTraceLocationView View(Native);

		TestTrue(TEXT("A view over a location is truthy"), static_cast<bool>(View));
		TestEqual(TEXT("Reads the file"), View.GetFile().ToString(), FString(TEXT("src/lib.rs")));
		TestEqual(TEXT("Reads the line"), StaticCast<int32>(View.GetLine()), 42);
		TestEqual(TEXT("Reads the column"), StaticCast<int32>(View.GetColumn()), 7);
		TestEqual(TEXT("Reads the context"),
			View.GetContext().ToString(), FString(LoreTestCommon::MultiByteText));
	}

	// A location with no context carries an empty string, which has to read as empty.
	{
		const lore_trace_location_t Native = MakeLorelibTraceLocation(File, 1, 2, TArray<UTF8CHAR>());
		const FLoreTraceLocationView View(Native);

		TestTrue(TEXT("An absent context reads as empty"), View.GetContext().IsEmpty());
		TestEqual(TEXT("The file is still read"), View.GetFile().ToString(), FString(TEXT("src/lib.rs")));
	}

	// A default view is what a falsy event sub-view hands back, so it has to read as empty rather
	// than fault.
	{
		const FLoreTraceLocationView Default;

		TestFalse(TEXT("A default view is falsy"), static_cast<bool>(Default));
		TestTrue(TEXT("A default view has no file"), Default.GetFile().IsEmpty());
		TestEqual(TEXT("A default view has line zero"), StaticCast<int32>(Default.GetLine()), 0);
		TestEqual(TEXT("A default view has column zero"), StaticCast<int32>(Default.GetColumn()), 0);
		TestTrue(TEXT("A default view has no context"), Default.GetContext().IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreTraceLocationArrayViewTest,
	"LoreCore.LoreTypes.TraceLocationArrayView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreTraceLocationArrayViewTest::RunTest(const FString& Parameters)
{
	// A view borrows; it must not allocate, own, or outlive anything of its own.
	static_assert(std::is_trivially_copyable_v<FLoreTraceLocationArrayView>,
		"A view is a borrowed span; copying one must not do work.");
	static_assert(std::is_trivially_destructible_v<FLoreTraceLocationArrayView>,
		"A view owns nothing, so it has nothing to release.");

	// An array LoreLib owns: the strings and the element structs both live out here, and the view
	// points at them without copying either.
	const TArray<FString> Files = { TEXT("a.rs"), TEXT("bb.rs"), FString(LoreTestCommon::MultiByteText) };

	TArray<TArray<UTF8CHAR>>      FileBytes;
	TArray<lore_trace_location_t> Elements;
	FileBytes.Reserve(Files.Num());
	Elements.Reserve(Files.Num());

	for (int32 Index = 0; Index < Files.Num(); ++Index)
	{
		Elements.Add(MakeLorelibTraceLocation(
			FileBytes.Emplace_GetRef(EncodeUtf8(Files[Index])),
			StaticCast<uint32>(10 * (Index + 1)),
			StaticCast<uint32>(Index + 1),
			TArray<UTF8CHAR>()));
	}

	{
		const FLoreTraceLocationArrayView View(
			lore_trace_location_array_t{ Elements.GetData(), StaticCast<uintptr_t>(Elements.Num()) });

		TestFalse(TEXT("A populated view is not empty"), View.IsEmpty());
		TestEqual(TEXT("Counts every element"), View.Num(), 3);

		// Indexing reads one element without touching the rest.
		TestEqual(TEXT("Element 0 reads its file"), View[0].GetFile().ToString(), Files[0]);
		TestEqual(TEXT("Element 1 reads its file"), View[1].GetFile().ToString(), Files[1]);
		TestEqual(TEXT("Element 2 reads its file"), View[2].GetFile().ToString(), Files[2]);
		TestEqual(TEXT("Element 0 reads its line"), StaticCast<int32>(View[0].GetLine()), 10);
		TestEqual(TEXT("Element 2 reads its column"), StaticCast<int32>(View[2].GetColumn()), 3);

		// Ranged-for yields the elements in order, as FLoreTraceLocationViews into the same buffer.
		TArray<FString> IteratedFiles;
		TArray<int32>   IteratedLines;
		for (const FLoreTraceLocationView Element : View)
		{
			IteratedFiles.Add(Element.GetFile().ToString());
			IteratedLines.Add(StaticCast<int32>(Element.GetLine()));
		}
		TestTrue(TEXT("Iterating yields every file in order"), IteratedFiles == Files);
		TestTrue(TEXT("Iterating yields every line in order"), IteratedLines == TArray<int32>({ 10, 20, 30 }));
	}

	// A default view is what a falsy event sub-view hands back, so it has to read as empty rather
	// than fault.
	{
		const FLoreTraceLocationArrayView Default;

		TestTrue(TEXT("A default view is empty"), Default.IsEmpty());
		TestEqual(TEXT("A default view has no elements"), Default.Num(), 0);
		TestTrue(TEXT("A default view iterates zero times"), Default.begin() == Default.end());
	}

	// The absent-array shape LoreLib actually sends, and the degenerate ones it does not.
	{
		TestTrue(TEXT("A null array reads as empty"),
			FLoreTraceLocationArrayView(lore_trace_location_array_t{ nullptr, 0 }).IsEmpty());

		const FLoreTraceLocationArrayView ZeroCount(lore_trace_location_array_t{ Elements.GetData(), 0 });
		TestTrue(TEXT("A live pointer with zero count reads as empty"), ZeroCount.IsEmpty());
		TestEqual(TEXT("A live pointer with zero count reports no elements"), ZeroCount.Num(), 0);

		// Num() answers zero here rather than 3, which is what keeps indexing and iteration from
		// walking off a null pointer.
		const FLoreTraceLocationArrayView NullWithCount(lore_trace_location_array_t{ nullptr, 3 });
		TestTrue(TEXT("A null pointer with a count reads as empty"), NullWithCount.IsEmpty());
		TestEqual(TEXT("A null pointer with a count reports no elements"), NullWithCount.Num(), 0);
		TestTrue(TEXT("A null pointer with a count iterates zero times"),
			NullWithCount.begin() == NullWithCount.end());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreErrorDetailViewTest,
	"LoreCore.LoreTypes.ErrorDetailView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreErrorDetailViewTest::RunTest(const FString& Parameters)
{
	// A view borrows; it must not allocate, own, or outlive anything of its own.
	static_assert(std::is_trivially_copyable_v<FLoreErrorDetailView>,
		"A view is a borrowed pointer; copying one must not do work.");
	static_assert(std::is_trivially_destructible_v<FLoreErrorDetailView>,
		"A view owns nothing, so it has nothing to release.");

	const TArray<UTF8CHAR> Message = EncodeUtf8(LoreTestCommon::MultiByteText);
	const TArray<UTF8CHAR> File    = EncodeUtf8(TEXT("src/lib.rs"));

	// A failure LoreLib owns: the message, the trace strings and the trace array all live out here,
	// and the view points at them without copying any.
	TArray<lore_trace_location_t> Trace;
	Trace.Add(MakeLorelibTraceLocation(File, 10, 1, TArray<UTF8CHAR>()));
	Trace.Add(MakeLorelibTraceLocation(File, 20, 2, TArray<UTF8CHAR>()));

	{
		const lore_error_detail_t Native{
			-1,
			MakeLorelibString(Message),
			lore_trace_location_array_t{ Trace.GetData(), StaticCast<uintptr_t>(Trace.Num()) } };
		const FLoreErrorDetailView View(Native);

		TestTrue(TEXT("A view over a detail is truthy"), static_cast<bool>(View));
		TestEqual(TEXT("Reads the error code"), View.GetErrorCode(), -1);
		TestEqual(TEXT("Reads the message"),
			View.GetMessage().ToString(), FString(LoreTestCommon::MultiByteText));

		const FLoreTraceLocationArrayView Locations = View.GetTraceLocations();
		TestEqual(TEXT("Reads every trace location"), Locations.Num(), 2);
		TestEqual(TEXT("Reads the first location's line"), StaticCast<int32>(Locations[0].GetLine()), 10);
		TestEqual(TEXT("Reads the second location's line"), StaticCast<int32>(Locations[1].GetLine()), 20);
	}

	// What Lore reports on success: code zero, an empty message and an empty trace.
	{
		const lore_error_detail_t Native{
			0, lore_string_t{ nullptr, 0 }, lore_trace_location_array_t{ nullptr, 0 } };
		const FLoreErrorDetailView View(Native);

		TestTrue(TEXT("A success detail is still a view"), static_cast<bool>(View));
		TestEqual(TEXT("A success detail has code zero"), View.GetErrorCode(), 0);
		TestTrue(TEXT("A success detail has no message"), View.GetMessage().IsEmpty());
		TestTrue(TEXT("A success detail has no trace"), View.GetTraceLocations().IsEmpty());
	}

	// A default view is what a falsy event sub-view hands back, so it has to read as empty rather
	// than fault, and its code must not read as success.
	{
		const FLoreErrorDetailView Default;

		TestFalse(TEXT("A default view is falsy"), static_cast<bool>(Default));
		TestEqual(TEXT("A default view answers MAX_int32, never the success code"),
			Default.GetErrorCode(), MAX_int32);
		TestTrue(TEXT("A default view has no message"), Default.GetMessage().IsEmpty());
		TestTrue(TEXT("A default view has no trace"), Default.GetTraceLocations().IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreStringLifetimeTest,
	"LoreCore.LoreTypes.StringLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreStringLifetimeTest::RunTest(const FString& Parameters)
{
	// FLoreString stores the lore_string_t, so the copy constructor has to deep-copy the
	// bytes.
	const FString     Text = TEXT("a string comfortably longer than any inline buffer");
	const FLoreString Original(Text);
	const FLoreString Copied = Original;

	const lore_string_t OriginalSpan = Original;
	const lore_string_t CopiedSpan   = Copied;

	TestTrue(TEXT("A copy points at its own buffer"), OriginalSpan.string != CopiedSpan.string);
	TestEqual(TEXT("A copy carries the same text"), FLoreStringView(CopiedSpan).ToString(), Text);
	TestEqual(TEXT("The original is unchanged by the copy"),
		FLoreStringView(OriginalSpan).ToString(), Text);

	// The same for the move constructor.
	FLoreString       Source(Text);
	const FLoreString Moved = MoveTemp(Source);
	TestEqual(TEXT("A move carries the text across"), FLoreStringView(Moved).ToString(), Text);
	TestTrue(TEXT("A moved FLoreString is empty"), Source.IsEmpty());

	// A copy has to survive its source. Scoped so Doomed is destroyed before we read.
	FLoreString Survivor;
	{
		const FLoreString Doomed(Text);
		Survivor = Doomed;
	}
	TestEqual(TEXT("A copy outlives the object it came from"),
		FLoreStringView(Survivor).ToString(), Text);

	// TArray reallocates as it grows, moving every element. Each one must still resolve.
	TArray<FLoreString> Many;
	TArray<FString>     Expected;
	for (int32 Index = 0; Index < 100; ++Index)
	{
		// Mixed lengths, spanning any small-string threshold an allocator might have.
		const FString Entry = FString::Printf(TEXT("entry-%d-%s"), Index, *FString::ChrN(Index % 40, TEXT('x')));
		Expected.Add(Entry);
		Many.Emplace(Entry);
	}

	bool bAllSurvived = true;
	for (int32 Index = 0; Index < Many.Num(); ++Index)
	{
		bAllSurvived &= FLoreStringView(Many[Index]).ToString() == Expected[Index];
	}
	TestTrue(TEXT("Every element survives the array's reallocations"), bAllSurvived);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreStringOwnershipTest,
	"LoreCore.LoreTypes.StringOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreStringOwnershipTest::RunTest(const FString& Parameters)
{
	// FLoreString owns a raw allocation, so its five special members are hand-written and
	// each of these is a way one of them can go wrong. None of it was reachable while the
	// bytes lived in a TArray and the compiler generated copy and move for us.
	const FString Text = TEXT("bytes we own and have to account for exactly once");

	// Self-assignment. The classic hand-written failure is to release the old buffer and
	// then read the source, which is now the same buffer.
	{
		FLoreString Subject(Text);

		// Through a reference, so Clang's -Wself-assign-overloaded does not reject what we
		// are deliberately testing.
		FLoreString& Alias = Subject;
		Subject = Alias;

		TestEqual(TEXT("Self-assignment leaves the text intact"),
			FLoreStringView(Subject).ToString(), Text);
		TestFalse(TEXT("Self-assignment does not empty the string"), Subject.IsEmpty());
	}

	// Self-move. Must not free the buffer and then adopt the pointer to it.
	{
		FLoreString  Subject(Text);
		FLoreString& Alias = Subject;
		Subject = MoveTemp(Alias);

		TestEqual(TEXT("Self-move leaves the text intact"),
			FLoreStringView(Subject).ToString(), Text);
	}

	// A moved-from object has to be empty rather than still holding the stolen pointer,
	// because its destructor runs too.
	{
		FLoreString Donor(Text);
		FLoreString Recipient = MoveTemp(Donor);

		const lore_string_t DonorSpan = Donor;
		TestTrue(TEXT("A moved-from string is empty"), Donor.IsEmpty());
		TestEqual(TEXT("A moved-from string has no bytes"), Donor.NumBytes(), 0);
		TestNull(TEXT("A moved-from string releases its pointer"), DonorSpan.string);
		TestEqual(TEXT("The move recipient holds the text"),
			FLoreStringView(Recipient).ToString(), Text);
	}

	// Two live objects from one copy, both destructors running in the same scope.
	{
		FLoreString First(Text);
		FLoreString Second = First;

		const lore_string_t FirstSpan  = First;
		const lore_string_t SecondSpan = Second;
		TestTrue(TEXT("Two copies never share one allocation"), FirstSpan.string != SecondSpan.string);

		// Assigning over one must not disturb the other's bytes.
		First = FLoreString(TEXT("replaced"));
		TestEqual(TEXT("Reassigning one copy leaves the other intact"),
			FLoreStringView(Second).ToString(), Text);
		TestEqual(TEXT("The reassigned copy holds its new text"),
			FLoreStringView(First).ToString(), FString(TEXT("replaced")));
	}

	// Assigning over a populated string has to release what was there first.
	{
		FLoreString Subject(Text);
		Subject = FLoreString(TEXT("shorter"));
		TestEqual(TEXT("Move-assignment replaces the text"),
			FLoreStringView(Subject).ToString(), FString(TEXT("shorter")));

		const FLoreString Empty;
		Subject = Empty;
		TestTrue(TEXT("Assigning an empty string empties the target"), Subject.IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreStringArrayTest,
	"LoreCore.LoreTypes.StringArray",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreStringArrayTest::RunTest(const FString& Parameters)
{
	// Empty hands LoreLib a null pointer, matching what it expects for an absent array.
	const FLoreStringArray Empty;
	TestEqual(TEXT("An empty array has no elements"), Empty.Num(), 0);

	const lore_string_array_t EmptyNative = Empty;
	TestNull(TEXT("An empty native array has a null pointer"), EmptyNative.ptr);
	TestEqual(TEXT("An empty native array has zero count"), StaticCast<int32>(EmptyNative.count), 0);

	// Order and content are preserved element by element.
	const TArray<FString> Source = { TEXT("a"), TEXT("bb"), FString(LoreTestCommon::MultiByteText) };
	const FLoreStringArray Three(Source);

	const lore_string_array_t ThreeNative = Three;

	TestEqual(TEXT("Carries every element"), Three.Num(), 3);
	TestNotNull(TEXT("A populated array has a pointer"), ThreeNative.ptr);
	TestEqual(TEXT("A populated native array carries its count"), StaticCast<int32>(ThreeNative.count), 3);
	TestTrue(TEXT("Round trips through the native array"),
		FLoreStringArrayView(Three).ToArray() == Source);

	TestEqual(TEXT("Element 0 has its own byte count"), StaticCast<int32>(ThreeNative.ptr[0].length), 1);
	TestEqual(TEXT("Element 1 has its own byte count"), StaticCast<int32>(ThreeNative.ptr[1].length), 2);
	TestEqual(TEXT("Element 2 has its own byte count"), StaticCast<int32>(ThreeNative.ptr[2].length), LoreTestCommon::MultiByteBytes);

	// operator lore_string_array_t() reinterpret_casts a TArray<FLoreString> straight to a
	// lore_string_t[].
	TArray<FLoreString> Elements;
	Elements.Emplace(TEXT("first"));
	Elements.Emplace(TEXT("second"));
	Elements.Emplace(TEXT("third"));

	const lore_string_t* Punned = reinterpret_cast<const lore_string_t*>(Elements.GetData());

	bool bElementsLineUp = true;
	for (int32 Index = 0; Index < Elements.Num(); ++Index)
	{
		const lore_string_t Direct = Elements[Index];
		bElementsLineUp &= Punned[Index].string == Direct.string
						&& Punned[Index].length == Direct.length;
	}
	TestTrue(TEXT("A TArray<FLoreString> is already a lore_string_t[]"), bElementsLineUp);

	// Copying the array copies every element, which means every element's bytes. Nothing
	// here is hand-written -- it all rides on FLoreString's copy constructor.
	const FLoreStringArray Copied = Three;
	const lore_string_array_t CopiedNative = Copied;

	bool bPointersAreDistinct = true;
	for (int32 Index = 0; Index < Copied.Num(); ++Index)
	{
		bPointersAreDistinct &= CopiedNative.ptr[Index].string != ThreeNative.ptr[Index].string;
	}
	TestTrue(TEXT("A copy points at its own buffers"), bPointersAreDistinct);
	TestTrue(TEXT("A copy carries the same content"), FLoreStringArrayView(Copied).ToArray() == Source);

	// And it has to survive the original.
	FLoreStringArray Survivor;
	{
		const FLoreStringArray Doomed(Source);
		Survivor = Doomed;
	}
	TestTrue(TEXT("A copy outlives the array it came from"), FLoreStringArrayView(Survivor).ToArray() == Source);

	// A move keeps the content resolvable and leaves the source empty and safe.
	FLoreStringArray MoveSource(Source);
	const FLoreStringArray Moved = MoveTemp(MoveSource);
	TestTrue(TEXT("A move carries the content across"), FLoreStringArrayView(Moved).ToArray() == Source);
	TestEqual(TEXT("A moved-from array reports no elements"), MoveSource.Num(), 0);

	const lore_string_array_t MovedFromNative = MoveSource;
	TestNull(TEXT("A moved-from array has a null pointer"), MovedFromNative.ptr);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreIdTest,
	"LoreCore.LoreTypes.Identifiers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreIdTest::RunTest(const FString& Parameters)
{
	// Sizes come from lore.h and are what the hex lengths below are derived from.
	TestEqual(TEXT("A hash is 32 bytes"), FLoreHash::NumBytes, 32);
	TestEqual(TEXT("A context is 16 bytes"), FLoreContext::NumBytes, 16);
	TestEqual(TEXT("A partition is 16 bytes"), FLorePartition::NumBytes, 16);

	// Zero.
	const FLoreHash ZeroHash;
	TestTrue(TEXT("A default-constructed hash is zero"), ZeroHash.IsZero());
	TestEqual(TEXT("A zero hash renders as 64 zeros"), ZeroHash.ToString(), FString::ChrN(64, TEXT('0')));

	const FLoreContext ZeroContext;
	TestTrue(TEXT("A default-constructed context is zero"), ZeroContext.IsZero());
	TestEqual(TEXT("A zero context renders as 32 zeros"), ZeroContext.ToString(), FString::ChrN(32, TEXT('0')));

	// Ascending bytes: catches a reversed or word-swapped rendering, which all-zero
	// and all-same values cannot.
	lore_hash_t NativeHash{};
	for (int32 Index = 0; Index < FLoreHash::NumBytes; ++Index)
	{
		NativeHash.data[Index] = StaticCast<uint8>(Index);
	}

	const FString ExpectedHashHex =
		TEXT("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");

	const FLoreHash Hash{ TConstArrayView<uint8>(NativeHash.data, FLoreHash::NumBytes) };
	TestFalse(TEXT("A populated hash is not zero"), Hash.IsZero());
	TestEqual(TEXT("A hash renders its bytes in order, lowercase"), Hash.ToString(), ExpectedHashHex);

	// A context value whose byte order is asymmetric in every 4-byte group.
	lore_context_t NativeContext{};
	const uint8 ContextBytes[16] = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,
									 0xfe, 0xdc, 0xba, 0x98, 0x76, 0x54, 0x32, 0x10 };
	FMemory::Memcpy(NativeContext.data, ContextBytes, sizeof(ContextBytes));

	const FString ExpectedContextHex = TEXT("0123456789abcdeffedcba9876543210");
	TestEqual(TEXT("A context renders its bytes in order, lowercase"),
		FLoreContext(TConstArrayView<uint8>(NativeContext.data, FLoreContext::NumBytes)).ToString(),
		ExpectedContextHex);

	// lore_partition_t is a separate struct, so it needs its own instantiation to exist.
	lore_partition_t NativePartition{};
	FMemory::Memcpy(NativePartition.data, ContextBytes, sizeof(ContextBytes));
	TestEqual(TEXT("A partition renders its bytes in order, lowercase"),
		FLorePartition(TConstArrayView<uint8>(NativePartition.data, FLorePartition::NumBytes)).ToString(),
		ExpectedContextHex);

	// The conversion operator hands the bytes back unchanged.
	const lore_hash_t RoundTripped = Hash;
	TestEqual(TEXT("Converting back to the native type preserves the bytes"),
		FMemory::Memcmp(RoundTripped.data, NativeHash.data, sizeof(NativeHash.data)), 0);
	TestEqual(TEXT("GetBytes exposes the whole identifier"), Hash.GetBytes().Num(), FLoreHash::NumBytes);

	// Parsing.
	FLoreHash Parsed;
	TestTrue(TEXT("Parses a full-length hex hash"), FLoreHash::FromHex(ExpectedHashHex, Parsed));
	TestEqual(TEXT("A parsed hash round trips to the same hex"), Parsed.ToString(), ExpectedHashHex);

	TestTrue(TEXT("Parsing accepts uppercase hex"),
		FLoreHash::FromHex(ExpectedHashHex.ToUpper(), Parsed));
	TestEqual(TEXT("Uppercase input still renders lowercase"), Parsed.ToString(), ExpectedHashHex);

	// Failures must leave the output alone rather than half-writing it.
	FLoreHash Untouched{ TConstArrayView<uint8>(NativeHash.data, FLoreHash::NumBytes) };
	TestFalse(TEXT("Rejects hex that is too short"),
		FLoreHash::FromHex(ExpectedHashHex.LeftChop(2), Untouched));
	TestFalse(TEXT("Rejects hex that is too long"),
		FLoreHash::FromHex(ExpectedHashHex + TEXT("00"), Untouched));
	TestFalse(TEXT("Rejects a non-hex digit"),
		FLoreHash::FromHex(ExpectedHashHex.LeftChop(1) + TEXT("z"), Untouched));
	TestFalse(TEXT("Rejects an empty string"), FLoreHash::FromHex(FStringView(), Untouched));
	TestEqual(TEXT("A rejected parse leaves the output untouched"), Untouched.ToString(), ExpectedHashHex);

	lore_branch_id_t NativeBranchId{};
	FMemory::Memcpy(NativeBranchId.data, ContextBytes, sizeof(ContextBytes));
	TestEqual(TEXT("A branch id renders through the context instantiation"),
		FLoreBranchId(TConstArrayView<uint8>(NativeBranchId.data, FLoreBranchId::NumBytes)).ToString(),
		ExpectedContextHex);

	// Equality compares every byte.
	lore_hash_t NativeHashLastByteDiffers = NativeHash;
	NativeHashLastByteDiffers.data[FLoreHash::NumBytes - 1] ^= 0xff;
	const FLoreHash HashLastByteDiffers{ TConstArrayView<uint8>(NativeHashLastByteDiffers.data, FLoreHash::NumBytes) };

	TestTrue(TEXT("Identical hashes compare equal"), Hash == FLoreHash(ExpectedHashHex));
	TestFalse(TEXT("Identical hashes do not compare unequal"), Hash != FLoreHash(ExpectedHashHex));
	TestTrue(TEXT("Hashes differing in the last byte compare unequal"), Hash != HashLastByteDiffers);
	TestFalse(TEXT("Hashes differing in the last byte do not compare equal"), Hash == HashLastByteDiffers);
	TestTrue(TEXT("Zero hashes compare equal"), ZeroHash == FLoreHash());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FLoreIdConstructionTest,
	"LoreCore.LoreTypes.IdentifierConstruction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoreIdConstructionTest::RunTest(const FString& Parameters)
{
	// Every rejected case below fires an ensure, and one ensure is not one error line. It emits
	// the condition, the formatted message, "=== Handled ensure: ===", "Stack:", blank
	// separators and one line per callstack frame, each as its own error. Anything left
	// undeclared fails the test, so the noise has to be declared alongside the message.
	//
	// Occurrences of -1 silently ignores any number of matches; 0 requires at least one. Only
	// "Ensure condition failed" is required, because it is the one line every ensure dump is
	// guaranteed to emit verbatim -- enough to prove the reject paths do report themselves,
	// without pinning the test to how the dump happens to split our message across lines.
	// Same shape as FSSAMRecoverMissedUnregisterPath in SSAMCoreTests.cpp.
	AddExpectedErrorPlain(TEXT("Ensure condition failed"), EAutomationExpectedErrorFlags::Contains, 0);
	AddExpectedErrorPlain(TEXT("from hex that does not parse"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("bytes; it is all zero"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Returning an all zero identifier"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("^\\s*$"), EAutomationExpectedErrorFlags::Contains, -1);

	// Asymmetric values, for the same reason FLoreIdTest uses them: an all-zero or all-same
	// identifier cannot tell a faithful copy apart from a reversed or word-swapped one.
	const FString HashHex    = TEXT("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
	const FString ContextHex = TEXT("0123456789abcdeffedcba9876543210");

	// Hex, for each of the three sizes.
	const FLoreHash Hash(HashHex);
	TestFalse(TEXT("A hash built from hex is not zero"), Hash.IsZero());
	TestEqual(TEXT("A hash built from hex round trips"), Hash.ToString(), HashHex);

	TestEqual(TEXT("A context built from hex round trips"),
		FLoreContext(ContextHex).ToString(), ContextHex);
	TestEqual(TEXT("A partition built from hex round trips"),
		FLorePartition(ContextHex).ToString(), ContextHex);

	// Case is accepted on the way in and normalised on the way out.
	TestEqual(TEXT("Uppercase hex builds the same hash"),
		FLoreHash(HashHex.ToUpper()).ToString(), HashHex);

	// What LoreLib would actually receive: the bytes the hex spells, in that order.
	const lore_hash_t Native = Hash;
	bool bBytesLineUp = true;
	for (int32 Index = 0; Index < FLoreHash::NumBytes; ++Index)
	{
		bBytesLineUp &= Native.data[Index] == StaticCast<uint8>(Index);
	}
	TestTrue(TEXT("A hash built from hex carries the bytes that hex spells"), bBytesLineUp);

	// Bytes. GetBytes() is this constructor's inverse, so the pair has to round trip.
	TestEqual(TEXT("A hash rebuilt from its own bytes is unchanged"),
		FLoreHash(Hash.GetBytes()).ToString(), HashHex);

	const uint8 RawContext[16] = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,
								   0xfe, 0xdc, 0xba, 0x98, 0x76, 0x54, 0x32, 0x10 };
	TestEqual(TEXT("A context built from bytes keeps them in order"),
		FLoreContext(MakeArrayView(RawContext)).ToString(), ContextHex);

	// Rejected hex leaves the identifier all zero rather than half-written. Zero is a value Lore
	// acts on -- it reads a zero revision as "open an empty tree" -- which is why each of these
	// also reports itself, and why the test declares those reports above.
	TestTrue(TEXT("Hex that is too short yields a zero hash"),
		FLoreHash(HashHex.LeftChop(2)).IsZero());
	TestTrue(TEXT("Hex that is too long yields a zero hash"),
		FLoreHash(HashHex + TEXT("00")).IsZero());
	TestTrue(TEXT("A non-hex digit yields a zero hash"),
		FLoreHash(HashHex.LeftChop(1) + TEXT("z")).IsZero());
	TestTrue(TEXT("An empty string yields a zero hash"),
		FLoreHash(FStringView()).IsZero());

	// A hash's worth of hex is not a context's, so the length check is per size rather than
	// "some hex will do".
	TestTrue(TEXT("Hash-length hex yields a zero context"), FLoreContext(HashHex).IsZero());

	// And the same for byte arrays of the wrong length. Named rather than temporaries, because
	// TArrayView's range constructor is lifetime-bound to what it views.
	TArray<uint8> TooFew;
	TooFew.Init(StaticCast<uint8>(0xAB), FLoreContext::NumBytes - 1);

	TArray<uint8> TooMany;
	TooMany.Init(StaticCast<uint8>(0xAB), FLoreContext::NumBytes + 1);

	const TArray<uint8> None;

	TestTrue(TEXT("Too few bytes yield a zero context"), FLoreContext(TooFew).IsZero());
	TestTrue(TEXT("Too many bytes yield a zero context"), FLoreContext(TooMany).IsZero());
	TestTrue(TEXT("No bytes at all yield a zero context"), FLoreContext(None).IsZero());

	// A context's bytes do not make a hash, even though both are valid identifiers.
	TestTrue(TEXT("Context-length bytes yield a zero hash"),
		FLoreHash(MakeArrayView(RawContext)).IsZero());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
