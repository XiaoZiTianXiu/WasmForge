// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using EpicGames.Core;
using EpicGames.Horde.Compute;
using Microsoft.Extensions.Logging;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace EpicGames.Horde.Tests.Compute;

[TestClass]
public class AgentMessageHandlerTests
{
	const string ReservedKey = "AGENT_MESSAGE_HANDLER_TEST_RESERVED";
	const string OtherReservedKey = "AGENT_MESSAGE_HANDLER_TEST_RESERVED_OTHER";
	const string ClientOnlyKey = "AGENT_MESSAGE_HANDLER_TEST_CLIENT_ONLY";

	sealed class CapturingLogger : ILogger
	{
		public List<(LogLevel Level, string Message)> Entries { get; } = [];

		public IDisposable? BeginScope<TState>(TState state) where TState : notnull => null;

		public bool IsEnabled(LogLevel logLevel) => true;

		public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter)
		{
			Entries.Add((logLevel, formatter(state, exception)));
		}
	}

	static AgentMessageHandler CreateHandler(Dictionary<string, string?>? envVars, ILogger logger)
	{
		DirectoryReference sandboxDir = new(Path.Combine(Path.GetTempPath(), "AgentMessageHandlerTests"));
		return new AgentMessageHandler(sandboxDir, envVars, executeInProcess: false, wineExecutablePath: null, containerEngineExecutable: null, logger);
	}

	[TestMethod]
	public void ClientCannotOverrideReservedKey()
	{
		CapturingLogger logger = new();
		AgentMessageHandler handler = CreateHandler(new Dictionary<string, string?> { [ReservedKey] = "agent-value" }, logger);

		Dictionary<string, string> resolved = handler.ResolveEnvVars(new Dictionary<string, string?> { [ReservedKey] = "client-value" });

		Assert.AreEqual("agent-value", resolved[ReservedKey]);
	}

	[TestMethod]
	public void ClientCannotDeleteReservedKeyWithNull()
	{
		CapturingLogger logger = new();
		AgentMessageHandler handler = CreateHandler(new Dictionary<string, string?> { [ReservedKey] = "agent-value" }, logger);

		Dictionary<string, string> resolved = handler.ResolveEnvVars(new Dictionary<string, string?> { [ReservedKey] = null });

		Assert.IsTrue(resolved.ContainsKey(ReservedKey));
		Assert.AreEqual("agent-value", resolved[ReservedKey]);
	}

	[TestMethod]
	public void ClientOnlyKeyFlowsThrough()
	{
		CapturingLogger logger = new();
		AgentMessageHandler handler = CreateHandler(new Dictionary<string, string?> { [ReservedKey] = "agent-value" }, logger);

		Dictionary<string, string> resolved = handler.ResolveEnvVars(new Dictionary<string, string?> { [ClientOnlyKey] = "client-value" });

		Assert.AreEqual("client-value", resolved[ClientOnlyKey]);
	}

	[TestMethod]
	public void ClientNullForNonReservedKeyRemovesIt()
	{
		// NOTE: this test mutates process-wide environment state (ResolveEnvVars seeds from
		// ManagedProcess.GetCurrentEnvVars) and is therefore not parallelism-safe across test
		// classes. ClientOnlyKey is namespaced enough that collisions are very unlikely in practice,
		// but future tests added to this class should not rely on or disturb process env.
		CapturingLogger logger = new();
		AgentMessageHandler handler = CreateHandler(envVars: null, logger);
		Environment.SetEnvironmentVariable(ClientOnlyKey, "from-current-env");
		try
		{
			Dictionary<string, string> resolved = handler.ResolveEnvVars(new Dictionary<string, string?> { [ClientOnlyKey] = null });

			Assert.IsFalse(resolved.ContainsKey(ClientOnlyKey));
		}
		finally
		{
			Environment.SetEnvironmentVariable(ClientOnlyKey, null);
		}
	}

	[TestMethod]
	public void CollisionLogsAtInformationWithKeyOnly()
	{
		CapturingLogger logger = new();
		AgentMessageHandler handler = CreateHandler(new Dictionary<string, string?> { [ReservedKey] = "agent-value" }, logger);

		handler.ResolveEnvVars(new Dictionary<string, string?> { [ReservedKey] = "super-secret-client-value" });

		List<(LogLevel Level, string Message)> collisionEntries = logger.Entries.FindAll(e => e.Message.Contains(ReservedKey, StringComparison.Ordinal));
		Assert.AreEqual(1, collisionEntries.Count);
		Assert.AreEqual(LogLevel.Information, collisionEntries[0].Level);
		Assert.IsFalse(collisionEntries[0].Message.Contains("super-secret-client-value", StringComparison.Ordinal));
		Assert.IsFalse(collisionEntries[0].Message.Contains("agent-value", StringComparison.Ordinal));
	}

	[TestMethod]
	public void MultipleCollisionsLogOncePerKey()
	{
		CapturingLogger logger = new();
		Dictionary<string, string?> agentVars = new()
		{
			[ReservedKey] = "agent-value-1",
			[OtherReservedKey] = "agent-value-2",
		};
		AgentMessageHandler handler = CreateHandler(agentVars, logger);

		Dictionary<string, string?> clientVars = new()
		{
			[ReservedKey] = "client-attempt-1",
			[OtherReservedKey] = "client-attempt-2",
			[ClientOnlyKey] = "client-legitimate",
		};
		Dictionary<string, string> resolved = handler.ResolveEnvVars(clientVars);

		Assert.AreEqual("agent-value-1", resolved[ReservedKey]);
		Assert.AreEqual("agent-value-2", resolved[OtherReservedKey]);
		Assert.AreEqual("client-legitimate", resolved[ClientOnlyKey]);

		int reservedHits = logger.Entries.FindAll(e => e.Message.Contains(ReservedKey, StringComparison.Ordinal) && !e.Message.Contains(OtherReservedKey, StringComparison.Ordinal)).Count;
		int otherHits = logger.Entries.FindAll(e => e.Message.Contains(OtherReservedKey, StringComparison.Ordinal)).Count;
		Assert.AreEqual(1, reservedHits);
		Assert.AreEqual(1, otherHits);
	}
}
