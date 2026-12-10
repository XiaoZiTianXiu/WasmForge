// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Agents.Pools;
using EpicGames.Horde.Common;
using EpicGames.Horde.Streams;
using HordeServer.Artifacts;
using HordeServer.Projects;
using HordeServer.Streams;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;

namespace HordeServer.Tests.Streams
{
	[TestClass]
	public class StreamConfigAgentConditionTests
	{
		static readonly ILogger s_logger = NullLogger.Instance;

		static StreamConfig CreateStreamConfig(List<StreamTag> tags, Dictionary<string, AgentConfig> agentTypes)
		{
			StreamConfig stream = new StreamConfig();
			stream.StreamTags = tags;
			stream.AgentTypes = agentTypes;
			return stream;
		}

		static void RunPostLoad(StreamConfig stream)
		{
			stream.PostLoad(new StreamId("test-stream"), new ProjectConfig(), Array.Empty<ArtifactTypeConfig>(), s_logger);
		}

		[TestMethod]
		public void AgentTypeRemovedWhenConditionIsFalse()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = false } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Condition = Condition.Parse("tagA == true")
					}
				});

			RunPostLoad(stream);

			Assert.IsFalse(stream.AgentTypes.ContainsKey("TestAgent"));
		}

		[TestMethod]
		public void AgentTypeKeptWhenConditionIsTrue()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Condition = Condition.Parse("tagA == true")
					}
				});

			RunPostLoad(stream);

			Assert.IsTrue(stream.AgentTypes.ContainsKey("TestAgent"));
			Assert.AreEqual(new PoolId("default-pool"), stream.AgentTypes["TestAgent"].Pool);
		}

		[TestMethod]
		public void AgentTypeKeptWhenNoCondition()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool")
					}
				});

			RunPostLoad(stream);

			Assert.IsTrue(stream.AgentTypes.ContainsKey("TestAgent"));
		}

		[TestMethod]
		public void OverrideChangesPoolAndWorkspace()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("base-pool"),
						Workspace = "BaseWorkspace",
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagA == true"),
								Pool = new PoolId("override-pool"),
								Workspace = "OverrideWorkspace"
							}
						}
					}
				});

			RunPostLoad(stream);

			Assert.IsTrue(stream.AgentTypes.ContainsKey("TestAgent"));
			Assert.AreEqual(new PoolId("override-pool"), stream.AgentTypes["TestAgent"].Pool);
			Assert.AreEqual("OverrideWorkspace", stream.AgentTypes["TestAgent"].Workspace);
		}

		[TestMethod]
		public void OverrideDoesNotApplyWhenConditionIsFalse()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = false } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("base-pool"),
						Workspace = "BaseWorkspace",
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagA == true"),
								Pool = new PoolId("override-pool"),
								Workspace = "OverrideWorkspace"
							}
						}
					}
				});

			RunPostLoad(stream);

			Assert.IsTrue(stream.AgentTypes.ContainsKey("TestAgent"));
			Assert.AreEqual(new PoolId("base-pool"), stream.AgentTypes["TestAgent"].Pool);
			Assert.AreEqual("BaseWorkspace", stream.AgentTypes["TestAgent"].Workspace);
		}

		[TestMethod]
		public void FirstOverrideWinsWhenMultipleMatch()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag>
				{
					new StreamTag { Name = "tagA", Enabled = true },
					new StreamTag { Name = "tagB", Enabled = true }
				},
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagA == true"),
								Pool = new PoolId("first-pool")
							},
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagB == true"),
								Pool = new PoolId("second-pool")
							}
						}
					}
				});

			RunPostLoad(stream);

			Assert.AreEqual(new PoolId("first-pool"), stream.AgentTypes["TestAgent"].Pool);
		}

		[TestMethod]
		public void OverrideOnlyReplacesNonNullProperties()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("base-pool"),
						Workspace = "BaseWorkspace",
						TempStorageDir = "/tmp/original",
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagA == true"),
								Pool = new PoolId("override-pool")
								// Workspace and TempStorageDir are null -- should not be replaced
							}
						}
					}
				});

			RunPostLoad(stream);

			Assert.AreEqual(new PoolId("override-pool"), stream.AgentTypes["TestAgent"].Pool);
			Assert.AreEqual("BaseWorkspace", stream.AgentTypes["TestAgent"].Workspace);
			Assert.AreEqual("/tmp/original", stream.AgentTypes["TestAgent"].TempStorageDir);
		}

		[TestMethod]
		public void EnvironmentVariablesMergedFromOverride()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Environment = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
						{
							["EXISTING_VAR"] = "keep",
							["OVERWRITE_VAR"] = "old"
						},
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagA == true"),
								Environment = new Dictionary<string, string>
								{
									["OVERWRITE_VAR"] = "new",
									["NEW_VAR"] = "added"
								}
							}
						}
					}
				});

			RunPostLoad(stream);

			Dictionary<string, string> env = stream.AgentTypes["TestAgent"].Environment!;
			Assert.AreEqual("keep", env["EXISTING_VAR"]);
			Assert.AreEqual("new", env["OVERWRITE_VAR"]);
			Assert.AreEqual("added", env["NEW_VAR"]);
		}

		[TestMethod]
		public void EnvironmentCreatedWhenBaseIsNull()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						// Environment is null by default
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagA == true"),
								Environment = new Dictionary<string, string>
								{
									["NEW_VAR"] = "value"
								}
							}
						}
					}
				});

			RunPostLoad(stream);

			Assert.IsNotNull(stream.AgentTypes["TestAgent"].Environment);
			Assert.AreEqual("value", stream.AgentTypes["TestAgent"].Environment!["NEW_VAR"]);
		}

		[TestMethod]
		public void UnknownPropertyInConditionThrowsConditionException()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Condition = Condition.Parse("unknownTag == true")
					}
				});

			Assert.ThrowsExactly<ConditionException>(() => RunPostLoad(stream));
		}

		[TestMethod]
		public void UnknownPropertyInOverrideConditionThrowsConditionException()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("unknownTag == true"),
								Pool = new PoolId("other-pool")
							}
						}
					}
				});

			Assert.ThrowsExactly<ConditionException>(() => RunPostLoad(stream));
		}

		[TestMethod]
		public void ConditionAndOverrideTogether()
		{
			// Agent type is valid (condition passes) and override applies
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag>
				{
					new StreamTag { Name = "tagA", Enabled = false },
					new StreamTag { Name = "tagB", Enabled = true }
				},
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("base-pool"),
						Workspace = "BaseWorkspace",
						Condition = Condition.Parse("tagA == false"),
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagB == true"),
								Pool = new PoolId("override-pool"),
								Workspace = "OverrideWorkspace"
							}
						}
					}
				});

			RunPostLoad(stream);

			Assert.IsTrue(stream.AgentTypes.ContainsKey("TestAgent"));
			Assert.AreEqual(new PoolId("override-pool"), stream.AgentTypes["TestAgent"].Pool);
			Assert.AreEqual("OverrideWorkspace", stream.AgentTypes["TestAgent"].Workspace);
		}

		[TestMethod]
		public void ConditionFalseSkipsOverrideEvaluation()
		{
			// Agent type removed by condition -- overrides should not matter
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag>
				{
					new StreamTag { Name = "tagA", Enabled = true },
					new StreamTag { Name = "tagB", Enabled = true }
				},
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("base-pool"),
						Condition = Condition.Parse("tagA == false"),
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagB == true"),
								Pool = new PoolId("override-pool")
							}
						}
					}
				});

			RunPostLoad(stream);

			Assert.IsFalse(stream.AgentTypes.ContainsKey("TestAgent"));
		}

		[TestMethod]
		public void MultipleAgentTypesEvaluatedIndependently()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["Kept"] = new AgentConfig
					{
						Pool = new PoolId("pool-a"),
						Condition = Condition.Parse("tagA == true")
					},
					["Removed"] = new AgentConfig
					{
						Pool = new PoolId("pool-b"),
						Condition = Condition.Parse("tagA == false")
					},
					["NoCondition"] = new AgentConfig
					{
						Pool = new PoolId("pool-c")
					}
				});

			RunPostLoad(stream);

			Assert.IsTrue(stream.AgentTypes.ContainsKey("Kept"));
			Assert.IsFalse(stream.AgentTypes.ContainsKey("Removed"));
			Assert.IsTrue(stream.AgentTypes.ContainsKey("NoCondition"));
		}

		[TestMethod]
		public void TempStorageDirOverridden()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag> { new StreamTag { Name = "tagA", Enabled = true } },
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						TempStorageDir = "/tmp/original",
						Overrides = new List<AgentConfigOverride>
						{
							new AgentConfigOverride
							{
								Condition = Condition.Parse("tagA == true"),
								TempStorageDir = "/tmp/override"
							}
						}
					}
				});

			RunPostLoad(stream);

			Assert.AreEqual("/tmp/override", stream.AgentTypes["TestAgent"].TempStorageDir);
			Assert.AreEqual(new PoolId("default-pool"), stream.AgentTypes["TestAgent"].Pool);
		}

		[TestMethod]
		public void CompoundConditionExpression()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag>
				{
					new StreamTag { Name = "tagA", Enabled = true },
					new StreamTag { Name = "tagB", Enabled = false }
				},
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Condition = Condition.Parse("(tagA == true) && (tagB == false)")
					}
				});

			RunPostLoad(stream);

			Assert.IsTrue(stream.AgentTypes.ContainsKey("TestAgent"));
		}

		[TestMethod]
		public void CompoundConditionExpressionPartialFail()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag>
				{
					new StreamTag { Name = "tagA", Enabled = true },
					new StreamTag { Name = "tagB", Enabled = true }
				},
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Condition = Condition.Parse("(tagA == true) && (tagB == false)")
					}
				});

			RunPostLoad(stream);

			Assert.IsFalse(stream.AgentTypes.ContainsKey("TestAgent"));
		}

		[TestMethod]
		public void UndefinedTagInConditionThrowsConditionException()
		{
			StreamConfig stream = CreateStreamConfig(
				new List<StreamTag>(), // No tags defined
				new Dictionary<string, AgentConfig>
				{
					["TestAgent"] = new AgentConfig
					{
						Pool = new PoolId("default-pool"),
						Condition = Condition.Parse("tagA == true")
					}
				});

			Assert.ThrowsExactly<ConditionException>(() => RunPostLoad(stream));
		}
	}
}
