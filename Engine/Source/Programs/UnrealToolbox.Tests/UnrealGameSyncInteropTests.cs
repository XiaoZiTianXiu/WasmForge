// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using Xunit;

namespace UnrealToolbox.Tests
{
	/// <summary>
	/// Covers the tab-delimited output parsers in <see cref="UnrealGameSyncInterop"/>.
	/// These are the wire contracts with the <c>ugs</c> CLI: a regression here silently
	/// breaks dependency discovery and update detection, so the parsers are pinned to a
	/// readable, comprehensive case table.
	///
	/// Both parsers are <c>internal static</c> on <see cref="UnrealGameSyncInterop"/>;
	/// access is granted via [InternalsVisibleTo("UnrealToolbox.Tests")] in
	/// UnrealToolbox/AssemblyInfo.cs.
	/// </summary>
	public class UnrealGameSyncInteropTests
	{
		static readonly Guid s_guid1 = new Guid("11111111-1111-1111-1111-111111111111");
		static readonly Guid s_guid2 = new Guid("22222222-2222-2222-2222-222222222222");
		static readonly Guid s_guid3 = new Guid("33333333-3333-3333-3333-333333333333");

		public class ParseToolsListOutputTests
		{
			[Fact]
			public void EmptyOutputReturnsEmpty()
			{
				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(String.Empty);

				Assert.Empty(result);
			}

			[Fact]
			public void HeaderAndSeparatorRowsAreSkipped()
			{
				// First column on header rows is non-Guid text, so Guid.TryParse fails -> skipped.
				string output = "  Id\tName\tEnabled\tDescription\n"
					+ "  ----\t----\t-------\t-----------\n";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				Assert.Empty(result);
			}

			[Fact]
			public void FourColumnRowLegacyFormatParsesWithEmptyDependencies()
			{
				// Pre-CL-A CLI output has only 4 columns; parser must remain backward-compatible
				// so a Toolbox running against an older UGS CLI doesn't crash.
				string output = $"  {s_guid1}\tMyTool\tTrue\tA useful tool";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				ParsedToolInfo info = Assert.Single(result);
				Assert.Equal(s_guid1, info.ToolGuid);
				Assert.Equal("MyTool", info.Name);
				Assert.Equal("A useful tool", info.Description);
				Assert.True(info.Enabled);
				Assert.Empty(info.DependencyNames);
			}

			[Fact]
			public void FiveColumnRowNewFormatParsesDependencies()
			{
				string output = $"  {s_guid1}\tMyTool\tFalse\tSome desc\tOtherTool";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				ParsedToolInfo info = Assert.Single(result);
				Assert.Equal(new[] { "OtherTool" }, info.DependencyNames);
				Assert.False(info.Enabled);
			}

			[Fact]
			public void FiveColumnRowMultipleCommaSeparatedDependenciesAllParsed()
			{
				string output = $"  {s_guid1}\tMyTool\tTrue\tdesc\tDepA, DepB";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				ParsedToolInfo info = Assert.Single(result);
				Assert.Equal(2, info.DependencyNames.Count);
				Assert.Contains("DepA", info.DependencyNames);
				Assert.Contains("DepB", info.DependencyNames);
			}

			[Fact]
			public void FiveColumnRowEmptyDepsColumnIsHandled()
			{
				string output = $"  {s_guid1}\tMyTool\tTrue\tdesc\t";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				Assert.Empty(Assert.Single(result).DependencyNames);
			}

			[Fact]
			public void FiveColumnRowWhitespaceInDepsColumnIsTreatedAsEmpty()
			{
				string output = $"  {s_guid1}\tMyTool\tTrue\tdesc\t   ";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				Assert.Empty(Assert.Single(result).DependencyNames);
			}

			[Fact]
			public void FiveColumnRowTrailingCommaSkipsEmptyDep()
			{
				// Trailing-comma in the deps column should not produce a blank dep entry.
				string output = $"  {s_guid1}\tMyTool\tTrue\tdesc\tDepA,";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				ParsedToolInfo info = Assert.Single(result);
				Assert.Equal(new[] { "DepA" }, info.DependencyNames);
			}

			[Fact]
			public void DescriptionContainingPipePreservesColumns()
			{
				// '|' inside a Description must not shift the Dependencies column. Tab-delimited
				// wire format makes this safe; '|' is just a literal character inside one field.
				string output = $"  {s_guid1}\tMyTool\tTrue\tFoo | bar\tRealDep";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				ParsedToolInfo info = Assert.Single(result);
				Assert.Equal(s_guid1, info.ToolGuid);
				Assert.Equal("MyTool", info.Name);
				Assert.Equal("Foo | bar", info.Description);
				Assert.Equal(new[] { "RealDep" }, info.DependencyNames);
			}

			[Fact]
			public void TooFewColumnsRowIsSkipped()
			{
				// First line has only 3 columns (no description); should be skipped while the
				// well-formed second line is still parsed. Guards against single-bad-row aborting
				// the whole batch.
				string output = $"  {s_guid1}\tMyTool\tTrue\n"
					+ $"  {s_guid2}\tOtherTool\tFalse\tdesc";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				ParsedToolInfo info = Assert.Single(result);
				Assert.Equal(s_guid2, info.ToolGuid);
			}

			[Fact]
			public void MalformedGuidInIdColumnRowSkipped()
			{
				string output = "  not-a-guid\tMyTool\tTrue\tdesc";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				Assert.Empty(result);
			}

			[Fact]
			public void EmptyNameRowSkipped()
			{
				// Empty name => StringId.Sanitize yields empty => no ToolId => row skipped.
				string output = $"  {s_guid1}\t      \tTrue\tdesc";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				Assert.Empty(result);
			}

			[Fact]
			public void EnabledColumnIsCaseInsensitive()
			{
				string output = $"  {s_guid1}\tA\ttrue\tdesc\n"
					+ $"  {s_guid2}\tB\tTRUE\tdesc\n"
					+ $"  {s_guid3}\tC\tFalse\tdesc";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				Assert.Equal(3, result.Count);
				Assert.True(result.Single(t => t.ToolGuid == s_guid1).Enabled);
				Assert.True(result.Single(t => t.ToolGuid == s_guid2).Enabled);
				Assert.False(result.Single(t => t.ToolGuid == s_guid3).Enabled);
			}

			[Fact]
			public void RealisticOutputBlockHeaderAndDataMixParsesOnlyData()
			{
				// Approximates what the CLI actually emits: a heading line, blank line, header
				// row, separator row, then data rows. The parser should skip everything except
				// the well-formed Guid-prefixed rows.
				string output = "Available Tools:\n"
					+ "\n"
					+ "  Id\tName\tEnabled\tDescription\tDependencies\n"
					+ "  ----\t----\t-------\t-----------\t------------\n"
					+ $"  {s_guid1}\tA\tTrue\tFirst\tB\n"
					+ $"  {s_guid2}\tB\tTrue\tSecond\t\n";

				List<ParsedToolInfo> result = UnrealGameSyncInterop.ParseToolsListOutput(output);

				Assert.Equal(2, result.Count);
				Assert.Contains(result, t => t.ToolGuid == s_guid1 && t.DependencyNames.SequenceEqual(new[] { "B" }));
				Assert.Contains(result, t => t.ToolGuid == s_guid2 && t.DependencyNames.Count == 0);
			}
		}

		public class ParseCheckUpdatesOutputTests
		{
			[Fact]
			public void EmptyOutputReturnsEmpty()
			{
				List<ParsedToolUpdateInfo> result = UnrealGameSyncInterop.ParseCheckUpdatesOutput(String.Empty);

				Assert.Empty(result);
			}

			// Status text -> IsNewInstall classification table. Only the exact (case-insensitive)
			// "Not installed" string maps to IsNewInstall=true; any other text -- including future
			// status values the CLI might emit ("Pinned", "Pending", etc.) -- defaults to false.
			[Theory]
			[InlineData("Not installed",        true)]
			[InlineData("not installed",        true)]   // case-insensitive
			[InlineData("NOT INSTALLED",        true)]   // case-insensitive
			[InlineData("Update available",     false)]
			[InlineData("Some unknown status",  false)]  // defensive: unknown -> not new install
			[InlineData("",                     false)]  // empty status field -> not new install
			public void StatusTextClassifiedAsIsNewInstall(string statusText, bool expectedIsNewInstall)
			{
				string output = $"  {s_guid1}\tMyTool\t{statusText}";

				List<ParsedToolUpdateInfo> result = UnrealGameSyncInterop.ParseCheckUpdatesOutput(output);

				ParsedToolUpdateInfo info = Assert.Single(result);
				Assert.Equal(s_guid1, info.ToolGuid);
				Assert.Equal("MyTool", info.Name);
				Assert.Equal(expectedIsNewInstall, info.IsNewInstall);
			}

			[Fact]
			public void TooFewColumnsRowSkipped()
			{
				string output = $"  {s_guid1}\tMyTool"; // only 2 columns; needs >=3

				List<ParsedToolUpdateInfo> result = UnrealGameSyncInterop.ParseCheckUpdatesOutput(output);

				Assert.Empty(result);
			}

			[Fact]
			public void MalformedGuidInIdColumnRowSkipped()
			{
				string output = "  not-a-guid\tMyTool\tNot installed";

				List<ParsedToolUpdateInfo> result = UnrealGameSyncInterop.ParseCheckUpdatesOutput(output);

				Assert.Empty(result);
			}

			[Fact]
			public void HeaderRowsAreSkippedDataRowParsed()
			{
				string output = "  Id\tName\tStatus\n"
					+ $"  {s_guid1}\tMyTool\tNot installed";

				List<ParsedToolUpdateInfo> result = UnrealGameSyncInterop.ParseCheckUpdatesOutput(output);

				Assert.Single(result);
			}

			[Fact]
			public void MixedNewInstallAndUpdateClassifiedSeparately()
			{
				string output = $"  {s_guid1}\tA\tNot installed\n"
					+ $"  {s_guid2}\tB\tUpdate available";

				List<ParsedToolUpdateInfo> result = UnrealGameSyncInterop.ParseCheckUpdatesOutput(output);

				Assert.Equal(2, result.Count);
				Assert.True(result.Single(r => r.ToolGuid == s_guid1).IsNewInstall);
				Assert.False(result.Single(r => r.ToolGuid == s_guid2).IsNewInstall);
			}
		}
	}
}
