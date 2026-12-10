// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;

namespace EpicGames.Core
{
	/// <summary>
	/// UE 5.9: finds command-line arguments that a shell mangled before they reached the tool. Git Bash (MSYS) rewrites
	/// "/Game/..." into "C:/Program Files/Git/Game/...", some tools see "D:\x" as "/d/x", and an unquoted Windows path loses its
	/// backslashes ("C:Foo"). The same rules as the engine's agent-mode check (Core Misc/AgentMode.cpp).
	/// </summary>
	public static class MangledArguments
	{
		static readonly System.Text.RegularExpressions.Regex s_gitRewrite = new(
			@"^[A-Za-z]:/Program Files/Git/(?!(bin|cmd|usr|etc|dev|tmp|share|lib|libexec|mingw32|mingw64|clangarm64)(/|$))", System.Text.RegularExpressions.RegexOptions.IgnoreCase);

		/// <summary>
		/// Returns the first suspicious argument and the reason, or null. Values after '=' are checked as well as whole arguments.
		/// </summary>
		/// <param name="arguments">The arguments as the process received them</param>
		public static (string Argument, string Reason)? Find(IEnumerable<string> arguments)
		{
			foreach (string argument in arguments)
			{
				int equals = argument.IndexOf('=', StringComparison.Ordinal);
				string value = (equals >= 0 ? argument.Substring(equals + 1) : argument).Trim('"');
				// Only the shape MSYS produces ("C:/Program Files/Git/Game/...": forward slashes, a segment that is not one of
				// Git's own folders) and only when nothing exists at that path; "C:\Program Files\Git\cmd\git.exe" is a real path
				if (OperatingSystem.IsWindows() && s_gitRewrite.IsMatch(value) && !System.IO.File.Exists(value) && !System.IO.Directory.Exists(value))
				{
					return (argument, "Git Bash rewrote a /-prefixed argument into a path under Program Files/Git (quote it, or set MSYS_NO_PATHCONV=1)");
				}
				if (OperatingSystem.IsWindows() && value.Length >= 3 && value[0] == '/' && Char.IsAsciiLetter(value[1]) && value[2] == '/') // An ordinary path on Linux and Mac
				{
					return (argument, "a POSIX drive path (/d/...): pass a Windows path (D:/... or D:\\...)");
				}
				if (OperatingSystem.IsWindows() && value.Length >= 3 && Char.IsAsciiLetter(value[0]) && value[1] == ':' && Char.IsAsciiLetterOrDigit(value[2]) && (equals >= 0 || argument[0] != '-'))
				{
					return (argument, "a drive path without separators (C:Foo...): the shell ate the backslashes; quote the path or use forward slashes");
				}
			}
			return null;
		}

		/// <summary>
		/// True when the process runs in the engine's agent mode (UE_AGENT_MODE=1): a mangled argument is then an error, not a warning.
		/// </summary>
		public static bool IsAgentMode()
		{
			// A UBT or UAT started by an agent-mode editor (hot reload, Live Coding, a cook) only inherited the variable
			// (UE_AGENT_MODE_PARENT is set): it warns instead of failing
			return Environment.GetEnvironmentVariable("UE_AGENT_MODE") == "1" && String.IsNullOrEmpty(Environment.GetEnvironmentVariable("UE_AGENT_MODE_PARENT"));
		}
	}
}
