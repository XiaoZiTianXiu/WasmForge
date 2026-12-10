// Copyright Epic Games, Inc. All Rights Reserved.

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;

namespace PerfReportTool.Tests.Integration
{
	[Trait("Category", "Integration")]
	[Collection("EndToEnd")]
	public class FrameJsonExportTests : IClassFixture<TestDataFixture>, IDisposable
	{
		private readonly TestDataFixture _fixture;
		private readonly string _outputDir;
		private readonly string _toolPath;

		public FrameJsonExportTests(TestDataFixture fixture)
		{
			_fixture = fixture;
			_outputDir = Path.Combine(Path.GetTempPath(), "FrameJsonExportTests_" + Path.GetRandomFileName());
			Directory.CreateDirectory(_outputDir);

			string assemblyDir = Path.GetDirectoryName(typeof(PerfReportTool.Version).Assembly.Location);
			_toolPath = Path.Combine(assemblyDir, "PerfreportTool.dll");
		}

		public void Dispose()
		{
			if (Directory.Exists(_outputDir))
			{
				try { Directory.Delete(_outputDir, true); } catch { }
			}
		}

		private (int exitCode, string output) RunTool(string arguments, int timeoutMs = 120000)
		{
			var psi = new ProcessStartInfo
			{
				FileName = "dotnet",
				Arguments = $"\"{_toolPath}\" {arguments}",
				RedirectStandardOutput = true,
				RedirectStandardError = true,
				UseShellExecute = false,
				CreateNoWindow = true
			};

			using var process = Process.Start(psi);
			string stdout = process.StandardOutput.ReadToEnd();
			string stderr = process.StandardError.ReadToEnd();
			if (!process.WaitForExit(timeoutMs))
			{
				try { process.Kill(); } catch { }
				return (-1, stdout + stderr + "\n[ERROR] Process timed out");
			}

			return (process.ExitCode, stdout + stderr);
		}

		/// <summary>
		/// Locate a single Perf_*.csv.bin test file to run the export against.
		/// </summary>
		private string FindFirstPerfCsv()
		{
			string csvDir = _fixture.GetPerfCsvDir();
			string[] candidates = Directory.GetFiles(csvDir, "Perf_*.csv.bin");
			Assert.True(candidates.Length > 0, $"No Perf_*.csv.bin test data in {csvDir}");
			return candidates[0];
		}

		/// <summary>
		/// Run -frameJsonExport against the first Perf CSV and return the parsed JSON root.
		/// </summary>
		private (JsonElement root, string output, string jsonPath) RunExport(string outFilename = "frames.json", string extraArgs = "")
		{
			_fixture.RequireTestData();
			string csv = FindFirstPerfCsv();
			string outPath = Path.Combine(_outputDir, outFilename);

			var (exitCode, output) = RunTool(
				$"-csv \"{csv}\" -frameJsonExport \"{outPath}\" -nowatermarks {extraArgs}");

			Assert.DoesNotContain("[ERROR]", output);
			Assert.True(File.Exists(outPath), $"frameJsonExport did not produce {outPath}. Output: {output.Substring(0, Math.Min(500, output.Length))}");

			using var stream = File.OpenRead(outPath);
			var doc = JsonDocument.Parse(stream);
			return (doc.RootElement.Clone(), output, outPath);
		}

		[Fact]
		public void FrameJsonExport_ProducesFile()
		{
			var (root, _, _) = RunExport();
			Assert.Equal(JsonValueKind.Object, root.ValueKind);
		}

		[Fact]
		public void FrameJsonExport_TopLevelShape()
		{
			var (root, _, _) = RunExport();

			Assert.True(root.TryGetProperty("prtVersion", out var version));
			Assert.Equal(JsonValueKind.String, version.ValueKind);

			Assert.True(root.TryGetProperty("csvid", out var csvId));
			Assert.Equal(JsonValueKind.String, csvId.ValueKind);

			Assert.True(root.TryGetProperty("frameCount", out var frameCount));
			Assert.True(frameCount.GetInt32() > 0, "frameCount should be positive for the test CSV");

			Assert.True(root.TryGetProperty("metadata", out var metadata));
			Assert.Equal(JsonValueKind.Object, metadata.ValueKind);

			Assert.True(root.TryGetProperty("events", out var events));
			Assert.Equal(JsonValueKind.Array, events.ValueKind);

			Assert.True(root.TryGetProperty("stats", out var stats));
			Assert.Equal(JsonValueKind.Object, stats.ValueKind);
		}

		[Fact]
		public void FrameJsonExport_HasFormatVersion()
		{
			// The frame-JSON schema version. Consumers (e.g. live-csv-ingest Lambda)
			// gate ingest on the major. Must be a string of the form "MAJOR.MINOR"
			// where both parts parse as non-negative integers.
			var (root, _, _) = RunExport();

			Assert.True(root.TryGetProperty("formatVersion", out var formatVersion),
				"formatVersion must be present in -frameJsonExport output");
			Assert.Equal(JsonValueKind.String, formatVersion.ValueKind);

			string value = formatVersion.GetString();
			Assert.Matches(@"^\d+\.\d+$", value);
		}

		[Fact]
		public void FrameJsonExport_FrameCountConsistentAcrossStatArrays()
		{
			var (root, _, _) = RunExport();

			int frameCount = root.GetProperty("frameCount").GetInt32();
			var stats = root.GetProperty("stats");

			int statColumns = 0;
			foreach (var statProperty in stats.EnumerateObject())
			{
				Assert.Equal(JsonValueKind.Array, statProperty.Value.ValueKind);
				int len = statProperty.Value.GetArrayLength();
				Assert.True(len == frameCount,
					$"Stat '{statProperty.Name}' has {len} samples but frameCount={frameCount}");
				statColumns++;
			}
			Assert.True(statColumns > 1, "Expected more than just the 'stripped' stat in a real CSV");
		}

		[Fact]
		public void FrameJsonExport_HasStrippedStat()
		{
			var (root, _, _) = RunExport();

			var stats = root.GetProperty("stats");
			Assert.True(stats.TryGetProperty("stripped", out var stripped),
				"stats must include a 'stripped' array");
			Assert.Equal(JsonValueKind.Array, stripped.ValueKind);

			int frameCount = root.GetProperty("frameCount").GetInt32();
			Assert.Equal(frameCount, stripped.GetArrayLength());

			// Every value should be 0 or 1
			foreach (var v in stripped.EnumerateArray())
			{
				Assert.Equal(JsonValueKind.Number, v.ValueKind);
				double d = v.GetDouble();
				Assert.True(d == 0.0 || d == 1.0,
					$"stripped values must be 0 or 1, got {d}");
			}
		}

		[Fact]
		public void FrameJsonExport_MetadataIsKeyValueObject()
		{
			var (root, _, _) = RunExport();

			var metadata = root.GetProperty("metadata");
			Assert.Equal(JsonValueKind.Object, metadata.ValueKind);

			// Every value should be a string (CsvMetadata is Dictionary<string,string>)
			int kvCount = 0;
			foreach (var kv in metadata.EnumerateObject())
			{
				Assert.Equal(JsonValueKind.String, kv.Value.ValueKind);
				kvCount++;
			}
			Assert.True(kvCount > 0, "Expected at least one metadata key from the test CSV");
		}

		[Fact]
		public void FrameJsonExport_EventsAreStructured()
		{
			var (root, _, _) = RunExport();

			var events = root.GetProperty("events");
			Assert.Equal(JsonValueKind.Array, events.ValueKind);

			foreach (var ev in events.EnumerateArray())
			{
				Assert.Equal(JsonValueKind.Object, ev.ValueKind);
				Assert.True(ev.TryGetProperty("name", out var name));
				Assert.Equal(JsonValueKind.String, name.ValueKind);
				Assert.True(ev.TryGetProperty("frame", out var frame));
				Assert.Equal(JsonValueKind.Number, frame.ValueKind);
				Assert.True(ev.TryGetProperty("timestamp", out var ts));
				// timestamp is either Number or Null (when the event has no timestamp)
				Assert.True(ts.ValueKind == JsonValueKind.Number || ts.ValueKind == JsonValueKind.Null,
					$"timestamp should be Number or Null, got {ts.ValueKind}");
			}
		}

		[Fact]
		public void FrameJsonExport_PrtVersionMatchesToolVersion()
		{
			var (root, _, _) = RunExport();
			string version = root.GetProperty("prtVersion").GetString();
			Assert.Equal(PerfReportTool.Version.Get(), version);
		}

		[Fact]
		public void FrameJsonExport_BulkModeRejected()
		{
			_fixture.RequireTestData();
			string outPath = Path.Combine(_outputDir, "bulk.json");

			var (exitCode, output) = RunTool(
				$"-csvdir \"{_fixture.GetPerfCsvDir()}\" -recurse -searchpattern Perf_*.csv.bin " +
				$"-frameJsonExport \"{outPath}\" -nowatermarks -o \"{_outputDir}\"");

			// The tool should error out — bulk + frameJsonExport is rejected
			Assert.Contains("frameJsonExport is not compatible with bulk mode", output);
			Assert.False(File.Exists(outPath),
				"No export file should be written when bulk mode is rejected");
		}

		[Fact]
		public void FrameJsonExport_OverwriteRejected()
		{
			_fixture.RequireTestData();
			string csv = FindFirstPerfCsv();
			string outPath = Path.Combine(_outputDir, "overwrite.json");

			// First run — should succeed
			var (_, output1) = RunTool($"-csv \"{csv}\" -frameJsonExport \"{outPath}\" -nowatermarks");
			Assert.True(File.Exists(outPath));

			// Second run — should error since file exists (matches WriteCleanCsv behavior)
			var (_, output2) = RunTool($"-csv \"{csv}\" -frameJsonExport \"{outPath}\" -nowatermarks");
			Assert.Contains("already exists", output2);
		}

		[Fact]
		public void FrameJsonExport_StatsAreNumeric()
		{
			var (root, _, _) = RunExport();

			var stats = root.GetProperty("stats");
			int sampledStats = 0;
			foreach (var statProperty in stats.EnumerateObject())
			{
				// Sample only the first few stats to avoid 18k * 200 iterations
				if (sampledStats >= 5)
				{
					break;
				}
				int sampled = 0;
				foreach (var v in statProperty.Value.EnumerateArray())
				{
					Assert.Equal(JsonValueKind.Number, v.ValueKind);
					if (++sampled >= 10)
					{
						break;
					}
				}
				sampledStats++;
			}
			Assert.True(sampledStats > 0);
		}

		[Fact]
		public void FrameJsonExport_SummaryMetricsBlockPresent()
		{
			// summaryMetrics is always emitted when a reportType resolves for the CSV.
			// Shape: top-level object of name→number entries; non-numeric SummaryTableMetric
			// entries (e.g. link strings) are filtered out.
			var (root, output, _) = RunExport(outFilename: "frames_with_summary.json");

			Assert.True(root.TryGetProperty("summaryMetrics", out var summaryMetrics),
				"summaryMetrics must be present in the JSON export");
			Assert.Equal(JsonValueKind.Object, summaryMetrics.ValueKind);

			int kvCount = 0;
			foreach (var kv in summaryMetrics.EnumerateObject())
			{
				Assert.Equal(JsonValueKind.Number, kv.Value.ValueKind);
				kvCount++;
			}
			// The Perf test CSV resolves to a reporttype with summaries, so the block should
			// be non-empty. If a future test fixture changes that, drop this count check but
			// keep the shape + numeric-only assertions above.
			Assert.True(kvCount > 0,
				$"Expected at least one summary metric from the test CSV's reporttype. Tool output:\n{output.Substring(0, Math.Min(2000, output.Length))}");
		}
	}
}
