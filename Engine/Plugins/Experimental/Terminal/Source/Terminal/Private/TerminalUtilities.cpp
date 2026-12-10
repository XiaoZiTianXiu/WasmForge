// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TerminalUtilities.h"

#include "ITerminalSession.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/Paths.h"

bool TerminalUtilities::IsMonospaceSafe(uint32 Character)
{
	return Character >= 0x20 && Character <= 0x7E;
}

bool TerminalUtilities::IsWideCodepoint(uint32 Codepoint)
{
	// Approximation of Unicode East Asian Width = Wide/Fullwidth, plus emoji. Good enough to
	// keep the terminal grid aligned with the shell's 2-column advance for CJK and emoji.
	//
	// NOTE: this is one of three hand-maintained Unicode-range tables in the Terminal plugin, each
	// answering a DIFFERENT question. When editing any of them, review the others - they overlap only
	// partially and intentionally differ at the edges (e.g. emoji are wide but render from the emoji
	// sub-font, not the CJK one; several symbol ranges are narrow):
	//   - IsWideCodepoint (here)                         : display width, 1 vs 2 cells.
	//   - FVTParser::IsZeroWidthCodepoint (VTParser.cpp) : combining marks / zero-width (0 advance).
	//   - fallback sub-typeface CharacterRanges (STerminal.cpp font setup) : which font renders a codepoint.
	return (Codepoint >= 0x1100 && Codepoint <= 0x115F)   // Hangul Jamo
		|| (Codepoint >= 0x2329 && Codepoint <= 0x232A)   // angle brackets
		|| (Codepoint >= 0x2E80 && Codepoint <= 0x303E)   // CJK radicals .. CJK symbols/punct
		|| (Codepoint >= 0x3041 && Codepoint <= 0x33FF)   // Hiragana/Katakana .. CJK compat
		|| (Codepoint >= 0x3400 && Codepoint <= 0x4DBF)   // CJK Ext-A
		|| (Codepoint >= 0x4E00 && Codepoint <= 0x9FFF)   // CJK Unified Ideographs
		|| (Codepoint >= 0xA000 && Codepoint <= 0xA4CF)   // Yi
		|| (Codepoint >= 0xAC00 && Codepoint <= 0xD7A3)   // Hangul Syllables
		|| (Codepoint >= 0xF900 && Codepoint <= 0xFAFF)   // CJK compat ideographs
		|| (Codepoint >= 0xFE10 && Codepoint <= 0xFE19)   // vertical forms
		|| (Codepoint >= 0xFE30 && Codepoint <= 0xFE6F)   // CJK compat / small forms
		|| (Codepoint >= 0xFF00 && Codepoint <= 0xFF60)   // fullwidth forms
		|| (Codepoint >= 0xFFE0 && Codepoint <= 0xFFE6)   // fullwidth signs
		|| (Codepoint >= 0x1F000 && Codepoint <= 0x1FAFF) // Mahjong/Dominoes/Cards .. emoji & pictographs
		|| (Codepoint >= 0x20000 && Codepoint <= 0x3FFFD);// CJK Ext-B and beyond
}

FString TerminalUtilities::ResolveSystemFontPath(const FString& FontFamily)
{
	// Reject font family names that contain path separators or relative path
	// components to prevent path traversal when constructing candidate paths.
	if (FontFamily.IsEmpty()
		|| FontFamily.Contains(TEXT("/"))
		|| FontFamily.Contains(TEXT("\\"))
		|| FontFamily.Contains(TEXT(".."))
		|| FontFamily.Contains(TEXT(":")))
	{
		UE_LOGF(LogTerminal, Warning, "Rejecting font family name with invalid characters: '%ls'", *FontFamily);
		return FString();
	}

#if PLATFORM_WINDOWS
	const FString WindowsFontsDirectory = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")) / TEXT("Fonts");
	const FString TtfPath = WindowsFontsDirectory / (FontFamily + TEXT(".ttf"));
	if (FPaths::FileExists(TtfPath))
	{
		return TtfPath;
	}
	// Many Windows CJK fonts (msyh, simsun, msjh) ship only as TrueType Collections (.ttc).
	const FString TtcPath = WindowsFontsDirectory / (FontFamily + TEXT(".ttc"));
	return FPaths::FileExists(TtcPath) ? TtcPath : FString();
#elif PLATFORM_MAC
	static const TCHAR* SearchDirectories[] = {
		TEXT("/System/Library/Fonts"),
		TEXT("/Library/Fonts"),
	};

	// Also search ~/Library/Fonts.
	const FString HomeDirectory = FPlatformMisc::GetEnvironmentVariable(TEXT("HOME"));
	const FString UserFontsDirectory = HomeDirectory / TEXT("Library/Fonts");

	TArray<const TCHAR*, TFixedAllocator<3>> AllDirectories;
	for (const TCHAR* Directory : SearchDirectories)
	{
		AllDirectories.Add(Directory);
	}
	if (!HomeDirectory.IsEmpty())
	{
		AllDirectories.Add(*UserFontsDirectory);
	}

	for (const TCHAR* Directory : AllDirectories)
	{
		const FString FilePath = FString(Directory) / (FontFamily + TEXT(".ttf"));
		if (FPaths::FileExists(FilePath))
		{
			return FilePath;
		}
		// macOS also uses .ttc (TrueType Collection) files.
		const FString CollectionPath = FString(Directory) / (FontFamily + TEXT(".ttc"));
		if (FPaths::FileExists(CollectionPath))
		{
			return CollectionPath;
		}
	}
	return FString();
#elif PLATFORM_LINUX
	// Search common Linux font directories. Some fonts live in subdirectories
	// (e.g. /usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf), so we try
	// both flat and one level of common subdirectory structures.
	const FString HomeDirectory = FPlatformMisc::GetEnvironmentVariable(TEXT("HOME"));

	TArray<FString> SearchDirectories;
	SearchDirectories.Add(TEXT("/usr/share/fonts"));
	SearchDirectories.Add(TEXT("/usr/share/fonts/truetype"));
	SearchDirectories.Add(TEXT("/usr/local/share/fonts"));
	if (!HomeDirectory.IsEmpty())
	{
		SearchDirectories.Add(HomeDirectory / TEXT(".local/share/fonts"));
	}

	const FString FamilyLower = FontFamily.ToLower();

	for (const FString& Directory : SearchDirectories)
	{
		const FString FilePath = Directory / (FontFamily + TEXT(".ttf"));
		if (FPaths::FileExists(FilePath))
		{
			return FilePath;
		}

		// Many distros organize fonts into subdirectories named after the family.
		// Try common patterns: truetype/<family>/, <family>/, TTF/.
		static const TCHAR* SubDirectoryPatterns[] = { TEXT("truetype"), TEXT("TTF") };
		for (const TCHAR* SubDirectory : SubDirectoryPatterns)
		{
			const FString SubPath = Directory / SubDirectory / (FontFamily + TEXT(".ttf"));
			if (FPaths::FileExists(SubPath))
			{
				return SubPath;
			}
		}

		// Also try: <directory>/<familyLower>/<FontFamily>.ttf (e.g. dejavu/DejaVuSansMono.ttf).
		const FString FamilySubPath = Directory / FamilyLower / (FontFamily + TEXT(".ttf"));
		if (FPaths::FileExists(FamilySubPath))
		{
			return FamilySubPath;
		}
	}
	return FString();
#else
	return FString();
#endif
}

TArrayView<const TCHAR* const> TerminalUtilities::GetFallbackFontNames()
{
#if PLATFORM_WINDOWS
	static const TCHAR* Names[] = { TEXT("CascadiaMono"), TEXT("CascadiaCode"), TEXT("consola"), TEXT("cour") };
#elif PLATFORM_MAC
	static const TCHAR* Names[] = { TEXT("SFMono-Regular"), TEXT("Menlo-Regular"), TEXT("Monaco") };
#else
	static const TCHAR* Names[] = { TEXT("DejaVuSansMono"), TEXT("LiberationMono"), TEXT("UbuntuMono"), TEXT("DroidSansMono") };
#endif
	return MakeArrayView(Names);
}

TArrayView<const TCHAR* const> TerminalUtilities::GetSymbolFontNames()
{
#if PLATFORM_WINDOWS
	static const TCHAR* Names[] = { TEXT("seguisym") };
#elif PLATFORM_MAC
	static const TCHAR* Names[] = { TEXT("Apple Symbols") };
#else
	static const TCHAR* Names[] = { TEXT("DejaVuSans"), TEXT("NotoSansSymbols2-Regular") };
#endif
	return MakeArrayView(Names);
}

TArrayView<const TCHAR* const> TerminalUtilities::GetEmojiFontNames()
{
#if PLATFORM_WINDOWS
	static const TCHAR* Names[] = { TEXT("seguiemj") };
#elif PLATFORM_MAC
	static const TCHAR* Names[] = { TEXT("Apple Color Emoji") };
#else
	static const TCHAR* Names[] = { TEXT("NotoColorEmoji") };
#endif
	return MakeArrayView(Names);
}

TArrayView<const TCHAR* const> TerminalUtilities::GetCJKFontNames()
{
	// CJK ideographs are Han-unified: the same code points serve Chinese/Japanese/Korean but with
	// different regional glyph shapes. With no per-character language info, bias the shared range
	// toward the editor's current language so ideographs look right for the user's locale.
	const FString Lang = FInternationalization::Get().GetCurrentCulture()->GetTwoLetterISOLanguageName();
#if PLATFORM_WINDOWS
	if (Lang == TEXT("ja"))
	{
		// Yu Gothic / MS Gothic (Japanese), then Chinese as a last resort.
		static const TCHAR* Ja[] = { TEXT("YuGothM"), TEXT("YuGothR"), TEXT("msgothic"), TEXT("msyh") };
		return MakeArrayView(Ja);
	}
	if (Lang == TEXT("ko"))
	{
		// Malgun/Batang (Korean, also contain Hanja), then Chinese.
		static const TCHAR* Ko[] = { TEXT("malgun"), TEXT("batang"), TEXT("msyh") };
		return MakeArrayView(Ko);
	}
	// Chinese default. msyh = Microsoft YaHei (SC), msjh = Microsoft JhengHei (TC), simsun/simhei = classic. All .ttc/.ttf.
	static const TCHAR* Zh[] = { TEXT("msyh"), TEXT("simsun"), TEXT("msjh"), TEXT("simhei") };
	return MakeArrayView(Zh);
#elif PLATFORM_MAC
	if (Lang == TEXT("ja"))
	{
		static const TCHAR* Ja[] = { TEXT("Hiragino Sans"), TEXT("YuGothic") };
		return MakeArrayView(Ja);
	}
	if (Lang == TEXT("ko"))
	{
		static const TCHAR* Ko[] = { TEXT("AppleSDGothicNeo"), TEXT("AppleGothic") };
		return MakeArrayView(Ko);
	}
	static const TCHAR* Zh[] = { TEXT("PingFang"), TEXT("STHeiti Medium"), TEXT("Hiragino Sans GB") };
	return MakeArrayView(Zh);
#else
	// Linux: Noto CJK is pan-CJK; a language suffix would pick regional glyphs if installed.
	if (Lang == TEXT("ja"))
	{
		static const TCHAR* Ja[] = { TEXT("NotoSansCJKjp-Regular"), TEXT("NotoSansCJK-Regular") };
		return MakeArrayView(Ja);
	}
	if (Lang == TEXT("ko"))
	{
		static const TCHAR* Ko[] = { TEXT("NotoSansCJKkr-Regular"), TEXT("NotoSansCJK-Regular") };
		return MakeArrayView(Ko);
	}
	static const TCHAR* Names[] = { TEXT("NotoSansCJKsc-Regular"), TEXT("NotoSansCJK-Regular"), TEXT("DroidSansFallbackFull"), TEXT("DroidSansFallback") };
	return MakeArrayView(Names);
#endif
}

TArrayView<const TCHAR* const> TerminalUtilities::GetKoreanFontNames()
{
#if PLATFORM_WINDOWS
	// malgun = Malgun Gothic (default), gulim/batang = classic Korean. The CJK (Chinese) fonts do not contain Hangul.
	static const TCHAR* Names[] = { TEXT("malgun"), TEXT("gulim"), TEXT("batang") };
#elif PLATFORM_MAC
	static const TCHAR* Names[] = { TEXT("AppleSDGothicNeo"), TEXT("AppleGothic") };
#else
	static const TCHAR* Names[] = { TEXT("NotoSansCJKkr-Regular"), TEXT("NotoSansKR-Regular"), TEXT("NanumGothic") };
#endif
	return MakeArrayView(Names);
}

TArrayView<const TCHAR* const> TerminalUtilities::GetCatchAllFontNames()
{
	// General-purpose UI fonts with wide script coverage. Unlike the sub-typeface lists above these
	// are not tied to a script - they back the composite font's FallbackTypeface, which Slate uses
	// for any codepoint no other typeface could render.
#if PLATFORM_WINDOWS
	// segoeui covers Latin Extended-A/B (pinyin tone marks such as U+01D0), Greek and Cyrillic;
	// msyh adds the same plus CJK if Segoe is unavailable.
	static const TCHAR* Names[] = { TEXT("segoeui"), TEXT("arial"), TEXT("msyh"), TEXT("seguisym") };
#elif PLATFORM_MAC
	static const TCHAR* Names[] = { TEXT("Helvetica"), TEXT("Arial Unicode"), TEXT("LucidaGrande") };
#else
	static const TCHAR* Names[] = { TEXT("DejaVuSans"), TEXT("NotoSans-Regular"), TEXT("LiberationSans") };
#endif
	return MakeArrayView(Names);
}

FString TerminalUtilities::GetEngineFallbackFontPath()
{
	return FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansMono.ttf");
}

FLinearColor TerminalUtilities::ParseHexColor(const FString& HexString)
{
	FColor Color = FColor::White;
	if (HexString.StartsWith(TEXT("#")) && HexString.Len() == 7)
	{
		Color = FColor::FromHex(HexString);
	}
	else if (HexString.Len() == 6)
	{
		Color = FColor::FromHex(HexString);
	}
	return FLinearColor(Color);
}
