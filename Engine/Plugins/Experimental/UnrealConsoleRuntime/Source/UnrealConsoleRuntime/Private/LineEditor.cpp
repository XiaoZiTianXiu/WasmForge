// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LineEditor.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

#include <cstdio>

namespace UE::LineEditor
{
	// ---------------- shared utilities ----------------

	static void WriteStdout(const FString& Str)
	{
		FTCHARToUTF8 Utf8(*Str);
		std::fwrite(Utf8.Get(), 1, (size_t)Utf8.Length(), stdout);
		std::fflush(stdout);
	}

	// direct fgetc-loop reading method - used when piping stdin, or what on a platform doesn't
	// support RawMode input (for cursor control, tab completion, etc).
	// stdin is UTF-8 (mirroring WriteStdout); buffer raw bytes and decode the line via FUTF8ToTCHAR.
	static bool ReadLineDirect(FString& OutLine)
	{
		OutLine.Reset();
		TArray<uint8> Utf8Bytes;
		bool bAnyByte = false;
		while (true)
		{
			int Ch = std::fgetc(stdin);
			if (Ch == EOF)
			{
				if (!bAnyByte)
				{
					return false;
				}
				break;
			}
			bAnyByte = true;
			if (Ch == '\n')
			{
				break;
			}
			if (Ch == '\r')
			{
				continue;
			}
			Utf8Bytes.Add((uint8)Ch);
		}
		if (Utf8Bytes.Num() > 0)
		{
			FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Utf8Bytes.GetData()), Utf8Bytes.Num());
			OutLine.AppendChars(Converter.Get(), Converter.Length());
		}
		return true;
	}

	// finds the longest string shared by all items, for tab completion to complets
	// as much as it can before printing possible completions
	static FString LongestCommonPrefix(const TArray<FString>& Items)
	{
		if (Items.Num() == 0) return FString();
		FString Prefix = Items[0];
		for (int32 i = 1; i < Items.Num(); ++i)
		{
			const FString& S = Items[i];
			int32 N = FMath::Min(Prefix.Len(), S.Len());
			int32 K = 0;
			while (K < N && FChar::ToLower(Prefix[K]) == FChar::ToLower(S[K])) ++K;
			Prefix = Prefix.Left(K);
			if (Prefix.IsEmpty()) break;
		}
		return Prefix;
	}

	// ---------------- FHistory ----------------

	void FHistory::Append(const FString& Line)
	{
		if (Line.IsEmpty()) return;
		if (Entries.Num() > 0 && Entries.Last() == Line) return;
		Entries.Add(Line);
		if (Entries.Num() > MaxEntries)
		{
			Entries.RemoveAt(0, Entries.Num() - MaxEntries);
		}
	}

	void FHistory::Load(const FString& IniPath)
	{
		Entries.Empty();
		FConfigFile Cfg;
		Cfg.Read(IniPath);
		Cfg.GetArray(TEXT("History"), TEXT("Entry"), Entries);
		if (Entries.Num() > MaxEntries)
		{
			Entries.RemoveAt(0, Entries.Num() - MaxEntries);
		}
	}

	void FHistory::Save(const FString& IniPath) const
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(IniPath), /*Tree*/ true);
		FConfigFile Cfg;
		Cfg.Read(IniPath);  // preserve any unrelated content the user added by hand
		Cfg.SetArray(TEXT("History"), TEXT("Entry"), Entries);
		Cfg.Dirty = true;
		Cfg.Write(IniPath);
	}
}

#if PLATFORM_WINDOWS
// must be outside of the namespace
#include "Windows/AllowWindowsPlatformTypes.h"

namespace UE::LineEditor
{
	bool IsInteractiveConsole()
	{
		HANDLE H = ::GetStdHandle(STD_INPUT_HANDLE);
		DWORD Mode = 0;
		return H != INVALID_HANDLE_VALUE && ::GetConsoleMode(H, &Mode) != 0;
	}

	FRawModeScope::FRawModeScope()
	{
		HANDLE InputHandle = ::GetStdHandle(STD_INPUT_HANDLE);
		HANDLE OutputHandle = ::GetStdHandle(STD_OUTPUT_HANDLE);
		InHandle = (void*)InputHandle;
		OutHandle = (void*)OutputHandle;

		DWORD InMode = 0;
		if (InputHandle != INVALID_HANDLE_VALUE && ::GetConsoleMode(InputHandle, &InMode))
		{
			bConsole = true;
			OriginalInMode = (uint32)InMode;
			
			// disable line/echo on stdin so Tab, Backspace, arrow keys arrive as raw events. ENABLE_PROCESSED_INPUT 
			// stays on, which means Ctrl-C will still terminate the process
			DWORD NewInMode = InMode & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
			::SetConsoleMode(InputHandle, NewInMode);

			// enable VT processing on stdout so the ANSI escape codes used (cursor movement, erase-to-EOL) actually take effect
			constexpr DWORD VtOutputFlag = 0x0004;  // ENABLE_VIRTUAL_TERMINAL_PROCESSING
			DWORD OutMode = 0;
			if (OutputHandle != INVALID_HANDLE_VALUE && ::GetConsoleMode(OutputHandle, &OutMode))
			{
				OriginalOutMode = (uint32)OutMode;
				if (::SetConsoleMode(OutputHandle, OutMode | VtOutputFlag))
				{
					bOutModeChanged = true;
				}
			}
		}
	}

	FRawModeScope::~FRawModeScope()
	{
		if (bConsole)
		{
			::SetConsoleMode((HANDLE)InHandle, (DWORD)OriginalInMode);
		}
		if (bOutModeChanged)
		{
			::SetConsoleMode((HANDLE)OutHandle, (DWORD)OriginalOutMode);
		}
	}

	static bool ReadLineRaw(FString& Out, const FString& Prompt, FHistory& History, FCompletionCallback CompleteFn)
	{
		Out.Reset();
		HANDLE In = ::GetStdHandle(STD_INPUT_HANDLE);
		if (In == INVALID_HANDLE_VALUE) return false;

		// cursor pos can be [0, Out.Len()], this will match the visible location
		int32 Cursor = 0;

		int32 HistoryCursor = History.Num();
		FString DraftSnapshot;

		// raw windows code support:
		//   ESC [ N D  → move cursor left N cols  (wraps to prev row)
		//   ESC [ N C  → move cursor right N cols (wraps to next row)
		//   ESC [ K    → erase from cursor to end of line
		// NOTE: per-cell left/right wraps correctly on modern conhost, but erase-to-EOL only clears 
		// the current row. For buffers that fit in one row (the common case) everything works, may be ugly
		// for multi-line
		auto MoveLeft = [](int32 N)
		{
			if (N <= 0)
			{
				return;
			}
			if (N == 1)
			{
				WriteStdout(TEXT("\b"));
			}
			else
			{
				WriteStdout(FString::Printf(TEXT("\033[%dD"), N));
			}
		};
		auto MoveRight = [](int32 N)
		{
			if (N <= 0)
			{
				return;
			}
			WriteStdout(FString::Printf(TEXT("\033[%dC"), N));
		};
		auto EraseToEol = []()
		{
			WriteStdout(TEXT("\033[K"));
		};

		auto InsertAtCursor = [&](const FString& Text)
		{
			const FString Tail = Out.Mid(Cursor);
			Out = Out.Left(Cursor) + Text + Tail;
			WriteStdout(Text + Tail);
			MoveLeft(Tail.Len());
			Cursor += Text.Len();
		};
		auto Backspace = [&]()
		{
			if (Cursor == 0) return;
			const FString Tail = Out.Mid(Cursor);
			Out = Out.Left(Cursor - 1) + Tail;
			WriteStdout(TEXT("\b"));
			EraseToEol();
			WriteStdout(Tail);
			MoveLeft(Tail.Len());
			--Cursor;
		};
		auto DeleteAtCursor = [&]()
		{
			if (Cursor >= Out.Len())
			{
				return;
			}
			const FString Tail = Out.Mid(Cursor + 1);
			Out = Out.Left(Cursor) + Tail;
			EraseToEol();
			WriteStdout(Tail);
			MoveLeft(Tail.Len());
		};
		// Replace [Start, Start+Len) with Replacement. Caller guarantees
		// Cursor == Start + Len on entry (true for all Tab-completion flows
		// which operate on the token whose end is the cursor).
		auto ReplaceRange = [&](int32 Start, int32 Len, const FString& Replacement)
		{
			MoveLeft(Cursor - Start);
			const FString Tail = Out.Mid(Start + Len);
			Out = Out.Left(Start) + Replacement + Tail;
			EraseToEol();
			WriteStdout(Replacement + Tail);
			MoveLeft(Tail.Len());
			Cursor = Start + Replacement.Len();
		};
		auto ReplaceBuffer = [&](const FString& NewContent)
		{
			MoveLeft(Cursor);
			EraseToEol();
			WriteStdout(NewContent);
			Out = NewContent;
			Cursor = NewContent.Len();
		};

		while (true)
		{
			INPUT_RECORD Rec;
			DWORD ReadCount = 0;
			if (!::ReadConsoleInputW(In, &Rec, 1, &ReadCount) || ReadCount != 1)
			{
				return false;
			}
			if (Rec.EventType != KEY_EVENT || !Rec.Event.KeyEvent.bKeyDown)
			{
				continue;
			}
			const WORD VK = Rec.Event.KeyEvent.wVirtualKeyCode;
			const WCHAR Ch = Rec.Event.KeyEvent.uChar.UnicodeChar;

			if (VK == VK_RETURN)
			{
				WriteStdout(TEXT("\n"));
				return true;
			}
			if (VK == VK_BACK)   { Backspace(); continue; }
			if (VK == VK_DELETE) { DeleteAtCursor(); continue; }
			if (VK == VK_LEFT)   { if (Cursor > 0) { MoveLeft(1); --Cursor; } continue; }
			if (VK == VK_RIGHT)  { if (Cursor < Out.Len()) { MoveRight(1); ++Cursor; } continue; }
			if (VK == VK_HOME)   { MoveLeft(Cursor); Cursor = 0; continue; }
			if (VK == VK_END)    { MoveRight(Out.Len() - Cursor); Cursor = Out.Len(); continue; }

			if (VK == VK_UP)
			{
				if (HistoryCursor > 0)
				{
					if (HistoryCursor == History.Num())
					{
						DraftSnapshot = Out;
					}
					--HistoryCursor;
					ReplaceBuffer(History.Get(HistoryCursor));
				}
				continue;
			}
			if (VK == VK_DOWN)
			{
				if (HistoryCursor < History.Num())
				{
					++HistoryCursor;
					ReplaceBuffer(HistoryCursor == History.Num()
						? DraftSnapshot
						: History.Get(HistoryCursor));
				}
				continue;
			}
			if (VK == VK_TAB)
			{
				int32 TokenStart = Cursor;
				while (TokenStart > 0 && !FChar::IsWhitespace(Out[TokenStart - 1])) --TokenStart;
				const int32 PrefixLen = Cursor - TokenStart;

				TArray<FString> Candidates = CompleteFn(Out.Left(Cursor));
				if (Candidates.Num() == 0)
				{
					continue;
				}

				// checking for first token are all chars before TokenStart whitespace?
				// Used below to append a trailing space on a single-candidate
				// command completion so the user can type args immediately.
				bool bIsFirstToken = true;
				for (int32 j = 0; j < TokenStart; ++j)
				{
					if (!FChar::IsWhitespace(Out[j]))
					{
						bIsFirstToken = false;
						break;
					}
				}

				if (Candidates.Num() == 1)
				{
					FString Replacement = Candidates[0];
					if (bIsFirstToken && !Replacement.EndsWith(TEXT("/")))
					{
						Replacement += TEXT(' ');
					}
					ReplaceRange(TokenStart, PrefixLen, Replacement);
				}
				else
				{
					const FString Common = LongestCommonPrefix(Candidates);
					const FString Prefix = Out.Mid(TokenStart, PrefixLen);
					if (Common.Len() > Prefix.Len())
					{
						ReplaceRange(TokenStart, PrefixLen, Common);
					}
					else
					{
						MoveRight(Out.Len() - Cursor);
						WriteStdout(TEXT("\n"));
						for (const FString& C : Candidates)
						{
							WriteStdout(C + TEXT("\n"));
						}
						WriteStdout(TEXT("\n"));
						WriteStdout(Prompt + Out);
						Cursor = Out.Len();
					}
				}
				continue;
			}

			if (Ch >= 0x20)
			{
				FString S; S.AppendChar((TCHAR)Ch);
				InsertAtCursor(S);
			}
		}
	}


	// either do fancy raw mode, or plain stdin mode when not interactive
	bool ReadLine(FString& Out, const FString& Prompt, FHistory& History, FCompletionCallback CompleteFn)
	{
		if (IsInteractiveConsole())
		{
			return ReadLineRaw(Out, Prompt, History, CompleteFn);
		}
		return ReadLineDirect(Out);
	}
}

#include "Windows/HideWindowsPlatformTypes.h"

#else // !PLATFORM_WINDOWS

namespace UE::LineEditor
{
	bool IsInteractiveConsole() 
	{
		return false; 
	}

	FRawModeScope::FRawModeScope()  {}
	FRawModeScope::~FRawModeScope() {}

	bool ReadLine(FString& Out, const FString& Prompt, FHistory& History, FCompletionCallback CompleteFn)
	{
		// standard read a line a character at a time until EOL
		return ReadLineDirect(Out);
	}
}

#endif
