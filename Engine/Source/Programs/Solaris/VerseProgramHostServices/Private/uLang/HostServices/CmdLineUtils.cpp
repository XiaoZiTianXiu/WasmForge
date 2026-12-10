// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/HostServices/CmdLineUtils.h"
#include "uLang/Common/Text/Unicode.h"

namespace uLang
{
namespace CmdLineUtils
{

void ParseCommandLine(int ArgC, char* ArgV[], TArray<CUTF8String>& OutTokens, TArray<CUTF8String>& OutSwitches)
{
	OutTokens.Reserve(ArgC - 1);
	OutSwitches.Reserve(ArgC - 1);

	// First argument is the path to the running executable (we skip it)
	for (int i = 1; i < ArgC; ++i)
	{
		const char* Arg = ArgV[i];
		if (Arg && (*Arg == '-' || *Arg == '/'))
		{
			OutSwitches.Add(Arg + 1);
		}
		else
		{
			OutTokens.Add(Arg);
		}
	}
}

bool ParseSwitchValue(const CUTF8StringView& Switch, const CUTF8StringView& Match, CUTF8StringView& OutValue, bool bCaseSensitive)
{
	if (Match.ByteLen() <= Switch.ByteLen())
	{
		const UTF8Char* Visitor = Switch._Begin;
		const UTF8Char* CmpPtr = Match._Begin;

		if (bCaseSensitive)
		{
			if (memcmp(Visitor, CmpPtr, Match.ByteLen()))
			{
				return false;
			}
            Visitor += Match.ByteLen();
		}
		else
		{
			const UTF8Char* VisitorEnd = Switch._Begin + Match.ByteLen();

			while (Visitor != VisitorEnd)
			{
				if (CUnicode::ToLower_ASCII(*Visitor) != CUnicode::ToLower_ASCII(*CmpPtr))
				{
					return false;
				}
				++Visitor;
				++CmpPtr;
			}
		}		

		if (Visitor == Switch._End)
		{
			OutValue.Reset();
			return true;
		}
		else if (*Visitor != '=')
		{
			return false;
		}

		OutValue._Begin = Visitor + 1;
		OutValue._End = Switch._End;
		return true;
	}

	return false;
}

void SplitListValue(const CUTF8StringView& SwitchValue, TArray<CUTF8StringView>& OutList, const bool bTrim, const bool bIgnoreEmpty, UTF8Char Delim)
{
	const UTF8Char* Visitor = SwitchValue._Begin;

	CUTF8StringView ListItem;
	bool bStartingItem = true;
	
	while (Visitor != SwitchValue._End)
	{
		if (bTrim && bStartingItem && CUnicode::IsWhitespaceASCII(*Visitor))
		{
			++Visitor;
			continue;
		}
		if (bStartingItem)
		{
			ListItem._Begin = Visitor;
			ListItem._End   = Visitor;
            bStartingItem = false;
        }

		if (*Visitor == Delim)
		{
			if (!bIgnoreEmpty || ListItem.ByteLen() > 0)
			{
				OutList.Add(ListItem);
			}

			++Visitor;
			bStartingItem = true;
		}
        else
        {
            ++Visitor;
            if (!bTrim || !CUnicode::IsWhitespaceASCII(*ListItem._End))
            {
                ListItem._End = Visitor;
            }
		}
	}

	if (!bIgnoreEmpty || ListItem.ByteLen() > 0)
	{
		OutList.Add(ListItem);
	}
}

} // namespace CmdLineUtils
} // namespace uLang
