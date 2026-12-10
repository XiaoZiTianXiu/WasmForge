// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.Threading.Tasks;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace EpicGames.Core.Tests.Logging;

[TestClass]
public class LogTests
{
	[TestMethod]
	public void TestLogScopeCollectionManagesScopesCorrectly()
	{
		LoggerScopeCollection scopeCollection = new();
		using (scopeCollection.BeginScope(new SortedDictionary<string, object?> { { "Greeting", "Hello" }, { "NumThings", 3 }, { "pi", 3.1415 } }))
		{
			// The collection does not recognize states that aren't of the type `IEnumerable<KeyValuePair<string, object?>>` but it should be possible
			// to use without introducing errors.
			using (scopeCollection.BeginScope("MyExcitingState"))
			{
				using (scopeCollection.BeginScope(new List<KeyValuePair<string, object?>> { new("Pi", 3.14), new("IsAScope", true), new("Null", null) }))
				{
					List<KeyValuePair<string, object?>> properties = [.. scopeCollection.GetProperties()];
					Assert.HasCount(6, properties);
					// Properties are kept in order as of this implementation.
					// Properties are case-sensitive as of this implementation.
					Assert.AreEqual("Greeting",  properties[0].Key);
					Assert.AreEqual("Hello",     properties[0].Value);
					Assert.AreEqual("NumThings", properties[1].Key);
					Assert.AreEqual(3,           properties[1].Value);
					Assert.AreEqual("pi",        properties[2].Key);
					Assert.AreEqual(3.1415,      properties[2].Value);
					Assert.AreEqual("Pi",        properties[3].Key);
					Assert.AreEqual(3.14,        properties[3].Value);
					Assert.AreEqual("IsAScope",  properties[4].Key);
					Assert.AreEqual(true,        properties[4].Value);
					Assert.AreEqual("Null",      properties[5].Key);
					Assert.AreEqual(null,        properties[5].Value);
				}
			}
		}
	}

	[TestMethod]
	public async Task TestLogScopeCollectionIsConcurrencySafeAsync()
	{
		LoggerScopeCollection scopeCollection = new();

		ParallelOptions options = new()
		{
			CancellationToken = TestContext.CancellationToken,
		};
		await Parallel.ForAsync(0, 4096, options, async (i, cancellationToken) =>
		{
			if (i % 2 == 0)
			{
				using (scopeCollection.BeginScope(new Dictionary<string, object?> { { $"Property{i}", i } }))
				{
					await Task.Delay(10, cancellationToken);
				}
			}
			else
			{
				List<KeyValuePair<string, object?>> properties = [.. scopeCollection.GetProperties()];
				Assert.IsNotNull(properties);
			}
		});
	}

	public TestContext TestContext { get; set; }
}
