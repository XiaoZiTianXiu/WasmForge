// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.Json;
using EpicGames.Core;
using OpenTelemetry;
using OpenTelemetry.Resources;
using OpenTelemetry.Trace;

namespace EpicGames.OpenTelemetry.Exporters.Tests
{
	[TestClass]
	public class JsonExporterTests
	{
		private DirectoryReference TestDirectory { get; set; } = null!;
		private JsonExporter Exporter { get; set; } = null!;
		private TracerProvider TestTracerProvider { get; set; } = null!;
		private Tracer TestTracer { get; set; } = null!;

		[TestInitialize]
		public void Initialize()
		{
			TestDirectory = DirectoryReference.Combine(new(Path.GetTempPath()), Guid.NewGuid().ToString());
			DirectoryReference.CreateDirectory(TestDirectory);
			Exporter = new(TestDirectory);
			TestTracerProvider = Sdk.CreateTracerProviderBuilder()
				.AddSource("EpicGames.Core.Tests.JsonExporterTests")
				.ConfigureResource(resource =>
					resource.AddService(
						serviceName: "EpicGames.Core.Tests.JsonExporterTests",
						serviceVersion: "1.0.0"))
#pragma warning disable CA2000 // Tracer provider manages lifetimes
				.AddProcessor(new SimpleActivityExportProcessor(Exporter))
#pragma warning restore CA2000
				.Build();
			TestTracer = TestTracerProvider.GetTracer("EpicGames.Core.Tests.JsonExporterTests");
		}

		[TestCleanup]
		public void Cleanup()
		{
			TestTracerProvider.Dispose();
			DirectoryReference.Delete(TestDirectory, bRecursive: true);
		}

		[TestMethod]
		public void SerializeToJson()
		{
			using (TestTracer.StartActiveSpan("bogusOp1").SetAttribute("age", 94).SetAttribute("foo", "bar"))
			{
			}
			using (TestTracer.StartActiveSpan("bogusOp2").SetAttribute("Service", "myService").SetAttribute("Resource", "myResource"))
			{
			}

			TestTracerProvider.ForceFlush();

			FileReference jsonReference = DirectoryReference.EnumerateFiles(TestDirectory, "*.json").Single();
			string json = FileReference.ReadAllText(jsonReference);

			using (JsonDocument document = JsonDocument.Parse(json))
			{
				JsonElement root = document.RootElement;
				JsonElement spansElement = root.GetProperty("Spans");
				List<JsonElement> spansList = [.. spansElement.EnumerateArray()];
				Console.WriteLine(spansList[0]);
				Assert.AreEqual("bogusOp1", spansList[0].GetProperty("Name").GetString());
				Assert.IsNotNull(spansList[0].GetProperty("StartTime").GetDateTime());
				Assert.IsNotNull(spansList[0].GetProperty("FinishTime").GetDateTime());
				Assert.AreEqual("myService", spansList[1].GetProperty("Service").GetString());
				Assert.AreEqual("myResource", spansList[1].GetProperty("Resource").GetString());
			}
		}
	}
}
