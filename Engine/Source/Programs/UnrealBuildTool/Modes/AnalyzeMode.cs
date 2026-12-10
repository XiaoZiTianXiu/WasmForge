// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Collections.Immutable;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
using OpenTelemetry.Trace;
using UnrealBuildTool.DependencyGraphs;

using static UnrealBuildTool.DependencyGraphs.DependencyGraphAlgorithms;

namespace UnrealBuildTool.Modes
{
	/// <summary>
	/// Outputs information about the given target, including a module dependecy graph (in .gefx format and list of module references)
	/// </summary>
	internal sealed class AnalyzeMode : IToolMode<AnalyzeMode>
	{
		public static string Name => "Analyze";
		public static ToolModeOptions Options => ToolModeOptions.XmlConfig | ToolModeOptions.BuildPlatforms | ToolModeOptions.SingleInstance | ToolModeOptions.StartPrefetchingEngine | ToolModeOptions.ShowExecutionTime;
		public static string BaseLogName => "Log_Analyze";

		/// <inheritdoc/>
		public async Task<int> ExecuteAsync(CommandLineArguments arguments, ILogger logger)
		{
			arguments.ApplyTo(this);

			// Create the build configuration object, and read the settings
			BuildConfiguration buildConfiguration = new();
			XmlConfig.ApplyTo(buildConfiguration);
			arguments.ApplyTo(buildConfiguration);

			// Parse all the target descriptors
			List<TargetDescriptor> targetDescriptors = TargetDescriptor.ParseCommandLine(arguments, buildConfiguration, logger);

			// Generate the compile DB for each target
			using (ISourceFileWorkingSet workingSet = new EmptySourceFileWorkingSet())
			{
				// Find the compile commands for each file in the target
				Dictionary<FileReference, string> fileToCommand = [];
				foreach (TargetDescriptor targetDescriptor in targetDescriptors)
				{
					using TelemetrySpan scope = UbtTracer.StartActiveSpan($"Analyze Target {targetDescriptor.Name} {targetDescriptor.Platform} {targetDescriptor.Configuration}");
					await AnalyzeTarget(targetDescriptor, buildConfiguration, logger);
				}
			}

			return 0;
		}

		private static async Task AnalyzeTarget(TargetDescriptor targetDescriptor, BuildConfiguration buildConfiguration, ILogger logger)
		{
			UEBuildTarget target;
			using (UbtTracer.StartActiveSpan("Create Target"))
			{
				// Create a makefile for the target
				target = UEBuildTarget.Create(targetDescriptor, buildConfiguration, logger);
				DirectoryReference.CreateDirectory(target.ReceiptFileName.Directory);
			}

			DependencyGraph<UEBuildPlugin, PluginDependencyGraphNode> pluginGraph = await AnalyzePluginsAsync(target, logger);
			DependencyGraph<UEBuildModule, ModuleDependencyGraphNode> moduleGraph = await AnalyzeModulesAsync(target, pluginGraph, logger);

			EstimateObjectFiles(moduleGraph.Nodes);
			FindMissingModules(target, moduleGraph.ObjectToNode, logger);

			ImmutableArray<ModuleDependencyGraphNode> externalModules = AnalyzeExternalModules(target, moduleGraph.Nodes, logger);

			List<KeyValuePair<FileReference, BuildProductType>> analyzeProducts = await WriteInfoAsync(target, moduleGraph.Nodes, pluginGraph.Nodes, externalModules, logger);

			using (UbtTracer.StartActiveSpan("Generate Manifests"))
			{
				foreach (FileReference manifestFileName in target.Rules.ManifestFileNames)
				{
					target.GenerateManifest(manifestFileName, analyzeProducts, logger);
				}
			}
		}

		private static async Task<DependencyGraph<UEBuildModule, ModuleDependencyGraphNode>> AnalyzeModulesAsync(
			UEBuildTarget target,
			DependencyGraph<UEBuildPlugin, PluginDependencyGraphNode> pluginGraph,
			ILogger logger)
		{
			using TelemetrySpan _ = UbtTracer.StartActiveSpan("Analyze Modules");
			logger.LogInformation("Analyzing modules...");

			PartialDependencyGraph<UEBuildModule, ModuleDependencyGraphNode> moduleGraph = ModuleDependencyGraphNode.GetPartialDependencyGraph();

			TextDependencyGraphNode targetNode = new("target");

			using (UbtTracer.StartActiveSpan("Analyze Launch Module Chains"))
			{
				if (target.Rules.LaunchModuleName is not null)
				{
					UEBuildModule module = target.GetModuleByName(target.Rules.LaunchModuleName);
					await FillDirectInwardRefsAsync(module, targetNode, moduleGraph, logger);
				}
			}

			using (UbtTracer.StartActiveSpan("Analyze Extra Module Chains"))
			{
				IEnumerable<UEBuildModule> extraModules = target.Rules.ExtraModuleNames
					.Select(target.GetModuleByName)
					.Except(moduleGraph.ObjectToNode.Keys);
				await Parallel.ForEachAsync(extraModules, (module, cancellationToken) =>
					FillDirectInwardRefsAsync(module, targetNode, moduleGraph, logger));
			}

			using (UbtTracer.StartActiveSpan("Analyze Plugin Module Chains"))
			{
				// Also enable all the plugin modules
				await Parallel.ForEachAsync(target.BuildPlugins!, async (plugin, cancellationToken) =>
				{
					// We can just use the pre-calculated plugin node ref chain here, as we know that's the shortest path so far!
					DependencyGraphNode pluginNode = pluginGraph.ObjectToNode[plugin].Chain[^1];

					IEnumerable<UEBuildModule> modules = plugin.Modules.Except(moduleGraph.ObjectToNode.Keys);
					await Parallel.ForEachAsync(modules, async (module, cancellationToken) =>
					{
						await FillDirectInwardRefsAsync(module, pluginNode, moduleGraph, logger);
					});
				});
			}

			using (UbtTracer.StartActiveSpan("Analyze AllModules Chains"))
			{
				if (target.Rules.bBuildAllModules)
				{
					// quick hack to make allmodules always worse (empty entries are ignored when writing)
					TextDependencyGraphNode rootNode = targetNode;
					for (int i = 0; i < 1000; ++i)
					{
						TextDependencyGraphNode parent = rootNode;
						rootNode = new("");
						rootNode.DirectInwardRefs.Add(parent);
					}

					TextDependencyGraphNode allModulesNode = new TextDependencyGraphNode("allmodules option");
					allModulesNode.DirectInwardRefs.Add(rootNode);

					IEnumerable<UEBuildModule> modules = target.Binaries
						.SelectMany(x => x.Modules)
						.Distinct()
						.Except(moduleGraph.ObjectToNode.Keys);
					await Parallel.ForEachAsync(modules, async (module, cancellationToken) =>
					{
						TextDependencyGraphNode nodeToUse = allModulesNode;
						if (module.Rules.Plugin != null)
						{
							TextDependencyGraphNode pluginNode = new(module.Rules.Plugin.File.GetFileName());
							pluginNode.DirectInwardRefs.Add(nodeToUse);
							nodeToUse = pluginNode;
						}
						await FillDirectInwardRefsAsync(module, nodeToUse, moduleGraph, logger);
					});
				}
			}

			using (UbtTracer.StartActiveSpan("Finalize Module Dependency Graph"))
			{
				DependencyGraph<UEBuildModule, ModuleDependencyGraphNode> dependencyGraph = await FinalizePartialDependencyGraphAsync(moduleGraph);
				dependencyGraph = dependencyGraph with
				{
					Nodes = [.. dependencyGraph.Nodes.OrderByDescending(static x => x.RecursiveInwardRefs.Count).ThenBy(static x => x.Name)]
				};
				return dependencyGraph;
			}
		}

		private static async Task<DependencyGraph<UEBuildPlugin, PluginDependencyGraphNode>> AnalyzePluginsAsync(
			UEBuildTarget target,
			ILogger logger)
		{
			using TelemetrySpan _ = UbtTracer.StartActiveSpan("Analyze Plugins");
			logger.LogInformation("Analyzing plugins...");

			PartialDependencyGraph<UEBuildPlugin, PluginDependencyGraphNode> pluginGraph = PluginDependencyGraphNode.GetPartialDependencyGraph();

			using (UbtTracer.StartActiveSpan("Analyze Plugin Chains"))
			{
				await Parallel.ForEachAsync(target.BuildPlugins!, async (plugin, cancellationToken) =>
				{
					// TODO: The source data is still inconsistent/wrong, this needs fixing.
					// Pull out the dependency graph - shortest paths bit and use it for plugin makefile logic.
					DependencyGraphNode? toUse = null;
					foreach (DependencyGraphNode source in plugin.ReferenceChain)
					{
						DependencyGraphNode? parent = toUse;
						toUse = new TextDependencyGraphNode(source.Name);
						if (parent is not null)
						{
							toUse.DirectInwardRefs.Add(parent);
						}
					}
					toUse ??= new TextDependencyGraphNode($"{plugin.Name}.uplugin (missing reference chain)");

					await FillDirectInwardRefsAsync(plugin, toUse, pluginGraph, logger);
				});
			}

			using (UbtTracer.StartActiveSpan("Finalize Plugin Dependency Graph"))
			{
				DependencyGraph<UEBuildPlugin, PluginDependencyGraphNode> dependencyGraph = await FinalizePartialDependencyGraphAsync(pluginGraph);
				dependencyGraph = dependencyGraph with
				{
					Nodes = [.. dependencyGraph.Nodes.OrderByDescending(static x => x.RecursiveInwardRefs.Count).ThenBy(static x => x.Name)]
				};
				return dependencyGraph;
			}
		}

		private static GraphNode MakeModuleNode(UEBuildTarget target, ModuleDependencyGraphNode moduleNode)
		{
			GraphNode node = new(moduleNode.Name);
			long size = target.ShouldCompileMonolithic() ? moduleNode.ObjSize : moduleNode.BinSize;
			node.Size = 1.0f + (size / (50.0f * 1024.0f * 1024.0f));
			return node;
		}

		private static GraphNode MakePluginNode(UEBuildTarget target, PluginDependencyGraphNode pluginNode)
		{
			GraphNode node = new(pluginNode.Name);
			node.Size = 1.0f;
			return node;
		}

		private static void EstimateObjectFiles(ImmutableArray<ModuleDependencyGraphNode> moduleNodes)
		{
			using TelemetrySpan _ = UbtTracer.StartActiveSpan("Estimate Object Files");

			// Estimate the size of object files for each module
			foreach (ModuleDependencyGraphNode sourceModuleNode in moduleNodes)
			{
				UEBuildModule sourceModule = sourceModuleNode.Module;
				if (DirectoryReference.Exists(sourceModule.IntermediateDirectory))
				{
					foreach (FileReference intermediateFile in DirectoryReference.EnumerateFiles(sourceModule.IntermediateDirectory, "*", SearchOption.AllDirectories))
					{
						if (intermediateFile.HasExtension(".obj") || intermediateFile.HasExtension(".o"))
						{
							sourceModuleNode.ObjectFiles.Add(intermediateFile);
							sourceModuleNode.ObjSize += intermediateFile.ToFileInfo().Length;
						}
					}
				}
			}
		}

		private static void FindMissingModules(UEBuildTarget target, IDictionary<UEBuildModule, ModuleDependencyGraphNode> moduleToNode, ILogger logger)
		{
			using TelemetrySpan _ = UbtTracer.StartActiveSpan("Find Missing Modules");

			HashSet<UEBuildModule> missingModules = [];
			foreach (UEBuildBinary binary in target.Binaries)
			{
				long binSize = 0;
				foreach (FileReference outputFilePath in binary.OutputFilePaths)
				{
					FileInfo outputFileInfo = outputFilePath.ToFileInfo();
					if (outputFileInfo.Exists)
					{
						binSize += outputFileInfo.Length;
					}
				}
				foreach (UEBuildModule module in binary.Modules)
				{
					if (!moduleToNode.TryGetValue(module, out ModuleDependencyGraphNode? moduleNode))
					{
						missingModules.Add(module);
						continue;
					}

					moduleNode.BinaryFiles.AddRange(binary.OutputFilePaths);
					moduleNode.BinSize += binSize;
				}
			}

			// Warn about any missing modules
			foreach (UEBuildModule missingModule in missingModules.OrderBy(static x => x.Name))
			{
				logger.LogInformation("Missing module '{MissingModuleName}'", missingModule.Name);
			}
		}

		private static ImmutableArray<ModuleDependencyGraphNode> AnalyzeExternalModules(
			UEBuildTarget target,
			ImmutableArray<ModuleDependencyGraphNode> moduleNodes,
			ILogger logger)
		{
			using TelemetrySpan _ = UbtTracer.StartActiveSpan("Analyze External Modules");

			Dictionary<string, string> variables = target.GetTargetVariables(null);
			ImmutableArray<ModuleDependencyGraphNode> externalModules = [.. moduleNodes
			.Where(static x => x.Module.Rules.Type == ModuleRules.ModuleType.External)
			.OrderBy(static x => x.Module.Name)
			];
			foreach (ModuleDependencyGraphNode moduleNode in externalModules)
			{
				try
				{
					moduleNode.ExternalMetadata = ProcessExternalModuleMetadata(moduleNode, variables);
				}
				catch (Exception ex)
				{
					logger.LogInformation(ex, "Failed to process external module metadata for module '{ModuleName}'.", moduleNode.Module.Name);
				}
				if (moduleNode.ExternalMetadata is null)
				{
					logger.LogInformation("Module '{ModuleName}' is external but has no ExternalMetadata set.", moduleNode.Module.Name);
					continue;
				}

				if (String.Equals(moduleNode.ExternalMetadata.TpsFilePath.GetFileName(), ExternalModuleMetadata.TpsMissing, StringComparison.OrdinalIgnoreCase))
				{
					logger.LogInformation("Module '{ModuleName}' is missing a TPS file.", moduleNode.Module.Name);
				}
				else if (String.Equals(moduleNode.ExternalMetadata.TpsFilePath.GetFileName(), ExternalModuleMetadata.TpsNotRequired, StringComparison.OrdinalIgnoreCase))
				{
					// Nothing to log here, it's declared as not required and that's fine.
				}
				else if (!FileReference.Exists(moduleNode.ExternalMetadata.TpsFilePath))
				{
					logger.LogInformation("Module '{ModuleName}' points to TPS file '{TpsFile}' that does not exist.", moduleNode.Module.Name, moduleNode.ExternalMetadata.TpsFilePath);
				}
			}

			return externalModules;
		}

		private static ProcessedExternalModuleMetadata? ProcessExternalModuleMetadata(ModuleDependencyGraphNode moduleNode, Dictionary<string, string> variables)
		{
			if (moduleNode.Module.Rules.ExternalMetadata is not ExternalModuleMetadata metadata)
			{
				return null;
			}

			string tpsPath = Utils.ExpandVariables(metadata.TpsFilePath, variables, true);
			FileReference tpsReference = FileReference.Combine(moduleNode.Module.ModuleDirectory, tpsPath);
			return new(metadata.Uri, metadata.Version, tpsReference);
		}

		private static async Task<List<KeyValuePair<FileReference, BuildProductType>>> WriteInfoAsync(
			UEBuildTarget target,
			ImmutableArray<ModuleDependencyGraphNode> moduleNodes,
			ImmutableArray<PluginDependencyGraphNode> pluginNodes,
			ImmutableArray<ModuleDependencyGraphNode> externalModules,
			ILogger logger)
		{
			using TelemetrySpan writeInfoSpan = UbtTracer.StartActiveSpan("Write Info");
			List<Task> tasks = [];
			ConcurrentBag<KeyValuePair<FileReference, BuildProductType>> analyzeProducts = [];

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write Module Dependency Graph");
				FileReference moduleDependencyGraphFile = target.ReceiptFileName.ChangeExtension(".Module.Dependencies.gexf");
				logger.LogInformation("Writing module dependency graph to {DependencyGraphFile}", moduleDependencyGraphFile);
				WriteDependencyGraph(target, moduleNodes, MakeModuleNode, moduleDependencyGraphFile);
				analyzeProducts.Add(new(moduleDependencyGraphFile, BuildProductType.BuildResource));
			}));

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write Module Shortest Path Graph");
				FileReference moduleShortestPathGraphFile = target.ReceiptFileName.ChangeExtension(".Module.ShortestPath.gexf");
				logger.LogInformation("Writing module shortest-path graph to {ShortestPathGraphFile}", moduleShortestPathGraphFile);
				WriteShortestPathGraph(target, moduleNodes, moduleShortestPathGraphFile);
				analyzeProducts.Add(new(moduleShortestPathGraphFile, BuildProductType.BuildResource));
			}));

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write Plugin Dependency Graph");
				FileReference pluginDependencyGraphFile = target.ReceiptFileName.ChangeExtension(".Plugin.Dependencies.gexf");
				logger.LogInformation("Writing plugin dependency graph to {DependencyGraphFile}", pluginDependencyGraphFile);
				WriteDependencyGraph(target, pluginNodes, MakePluginNode, pluginDependencyGraphFile);
				analyzeProducts.Add(new(pluginDependencyGraphFile, BuildProductType.BuildResource));
			}));

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write Plugin Shortest Path Graph");
				FileReference pluginShortestPathGraphFile = target.ReceiptFileName.ChangeExtension(".Plugin.ShortestPath.gexf");
				logger.LogInformation("Writing plugin shortest-path graph to {ShortestPathGraphFile}", pluginShortestPathGraphFile);
				WriteShortestPathGraph(target, pluginNodes, pluginShortestPathGraphFile);
				analyzeProducts.Add(new(pluginShortestPathGraphFile, BuildProductType.BuildResource));
			}));

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write Module Text Output");
				FileReference textFile = target.ReceiptFileName.ChangeExtension(".Module.txt");
				logger.LogInformation("Writing module information to {TextFile}", textFile);
				WriteModuleInformationTxt(target, moduleNodes, textFile);
				analyzeProducts.Add(new(textFile, BuildProductType.BuildResource));
			}));

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write Module CSV Output");
				FileReference csvFile = target.ReceiptFileName.ChangeExtension(".Module.csv");
				logger.LogInformation("Writing module information to {CsvFile}", csvFile);
				WriteModuleInformationCsv(moduleNodes, csvFile);
				analyzeProducts.Add(new(csvFile, BuildProductType.BuildResource));
			}));

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write Plugin Text Output");
				FileReference textFile = target.ReceiptFileName.ChangeExtension(".Plugin.txt");
				logger.LogInformation("Writing plugin information to {TextFile}", textFile);
				WritePluginInformationTxt(target, pluginNodes, textFile);
				analyzeProducts.Add(new(textFile, BuildProductType.BuildResource));
			}));

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write Plugin CSV Output");
				FileReference csvFile = target.ReceiptFileName.ChangeExtension(".Plugin.csv");
				logger.LogInformation("Writing plugin information to {CsvFile}", csvFile);
				WritePluginInformationCsv(pluginNodes, csvFile);
				analyzeProducts.Add(new(csvFile, BuildProductType.BuildResource));
			}));

			tasks.Add(Task.Run(() =>
			{
				using TelemetrySpan _ = UbtTracer.StartActiveSpan("Write External CSV Output");
				// Write all the external module dependencies as a CSV file.
				FileReference externalCsvFile = target.ReceiptFileName.ChangeExtension(".External.csv");
				logger.LogInformation("Writing external dependencies information to {CsvFile}", externalCsvFile);
				WriteExternalCsv(externalModules, externalCsvFile);
				analyzeProducts.Add(new(externalCsvFile, BuildProductType.BuildResource));
			}));

			await Task.WhenAll(tasks);

			return [.. analyzeProducts];
		}

		private static void WriteDependencyList(TextWriter writer, string prefix, HashSet<DependencyGraphNode> nodes)
		{
			if (nodes.Count == 0)
			{
				writer.WriteLine("{0} 0", prefix);
			}
			else
			{
				writer.WriteLine("{0} {1} ({2})", prefix, nodes.Count, String.Join(", ", nodes.Select(static x => x.Name).OrderBy(static x => x)));
			}
		}

		private static void WriteDependencyGraph<TNode>(
			UEBuildTarget target,
			ImmutableArray<TNode> infos,
			Func<UEBuildTarget, TNode, GraphNode> makeNode,
			FileReference fileName)
			where TNode : DependencyGraphNode
		{
			List<GraphNode> nodes = [];

			Dictionary<DependencyGraphNode, GraphNode> infoToNode = [];
			foreach (TNode info in infos)
			{
				GraphNode node = makeNode(target, info);
				nodes.Add(node);
				infoToNode[info] = node;
			}

			List<GraphEdge> edges = [];
			foreach (TNode sourceInfo in infos)
			{
				GraphNode sourceNode = infoToNode[sourceInfo];
				foreach (DependencyGraphNode targetInfo in sourceInfo.UniqueOutwardRefs)
				{
					if (infoToNode.TryGetValue(targetInfo, out GraphNode? targetNode))
					{
						edges.Add(new(sourceNode, targetNode)
						{
							Thickness = targetInfo.RecursiveInwardRefs.Count
						});
					}
				}
			}

			GraphVisualization.WriteGraphFile(fileName, $"Module dependency graph for {target.TargetName}", nodes, edges);
		}

		private static void WriteShortestPathGraph<TNode>(UEBuildTarget target, ImmutableArray<TNode> infos, FileReference fileName)
			where TNode : DependencyGraphNode
		{
			Dictionary<string, GraphNode> nameToNode = new(StringComparer.Ordinal);

			HashSet<(GraphNode, GraphNode)> edgesSet = [];
			List<GraphEdge> edges = [];

			foreach (TNode info in infos)
			{
				GraphNode? prevNode = null;
				foreach (string part in info.Chain.AsNames())
				{
					if (!nameToNode.TryGetValue(part, out GraphNode? nextNode))
					{
						nextNode = new GraphNode(part);
						nameToNode[part] = nextNode;
					}
					if (prevNode != null && edgesSet.Add((prevNode, nextNode)))
					{
						edges.Add(new(prevNode, nextNode));
					}
					prevNode = nextNode;
				}
			}

			GraphVisualization.WriteGraphFile(fileName, $"Module dependency graph for {target.TargetName}", [.. nameToNode.Values.OrderBy(static x => x.Label)], edges);
		}

		private static void WriteModuleInformationTxt(UEBuildTarget target, ImmutableArray<ModuleDependencyGraphNode> moduleNodes, FileReference textFile)
		{
			using (StreamWriter writer = new(textFile.FullName))
			{
				writer.WriteLine("All modules in {0}, ordered by number of recursive references", target.TargetName);

				foreach (ModuleDependencyGraphNode moduleNode in moduleNodes)
				{
					writer.WriteLine("");
					writer.WriteLine(          $"Module:                  \"{moduleNode.Name}\"");
					writer.WriteLine(          $"Shortest path:           {moduleNode.Chain.Format()}");
					WriteDependencyList(writer, "Unique inward refs:     ", moduleNode.UniqueInwardRefs);
					WriteDependencyList(writer, "Unique outward refs:    ", moduleNode.UniqueOutwardRefs);
					WriteDependencyList(writer, "Direct inward refs:     ", moduleNode.DirectInwardRefs);
					WriteDependencyList(writer, "Direct outward refs:    ", moduleNode.DirectOutwardRefs);
					WriteDependencyList(writer, "Recursive inward refs:  ", moduleNode.RecursiveInwardRefs);
					WriteDependencyList(writer, "Recursive outward refs: ", moduleNode.RecursiveOutwardRefs);
					writer.WriteLine(          $"Object size:             {(moduleNode.ObjSize + 1023) / 1024:n0}kb");
					writer.WriteLine(          $"Object files:            {String.Join(", ", moduleNode.ObjectFiles.Select(static x => x.GetFileName()))}");
					writer.WriteLine(          $"Binary size:             {(moduleNode.BinSize + 1023) / 1024:n0}kb");
					writer.WriteLine(          $"Binary files:            {String.Join(", ", moduleNode.BinaryFiles.Select(static x => x.GetFileName()))}");
				}
			}
		}

		private static void WritePluginInformationTxt(UEBuildTarget target, ImmutableArray<PluginDependencyGraphNode> pluginNodes, FileReference textFile)
		{
			using (StreamWriter writer = new(textFile.FullName))
			{
				writer.WriteLine("All modules in {0}, ordered by number of recursive references", target.TargetName);

				foreach (PluginDependencyGraphNode pluginNode in pluginNodes)
				{
					writer.WriteLine("");
					writer.WriteLine(          $"Plugin:                  \"{pluginNode.Name}\"");
					writer.WriteLine(          $"Shortest path:           {pluginNode.Chain.Format()}");
					WriteDependencyList(writer, "Unique inward refs:     ", pluginNode.UniqueInwardRefs);
					WriteDependencyList(writer, "Unique outward refs:    ", pluginNode.UniqueOutwardRefs);
					WriteDependencyList(writer, "Direct inward refs:     ", pluginNode.DirectInwardRefs);
					WriteDependencyList(writer, "Direct outward refs:    ", pluginNode.DirectOutwardRefs);
					WriteDependencyList(writer, "Recursive inward refs:  ", pluginNode.RecursiveInwardRefs);
					WriteDependencyList(writer, "Recursive outward refs: ", pluginNode.RecursiveOutwardRefs);
					writer.WriteLine(          $"Module count:            {pluginNode.Plugin.Modules.Count}");
				}
			}
		}

		private static void WriteModuleInformationCsv(ImmutableArray<ModuleDependencyGraphNode> moduleNodes, FileReference csvFile)
		{
			using (StreamWriter writer = new(csvFile.FullName))
			{
				List<string> columns =
				[
					"Module",
					"ShortestPath",
					"NumUniqueInwardRefs",
					"UniqueInwardRefs",
					"NumDirectInwardRefs",
					"DirectInwardRefs",
					"NumRecursiveInwardRefs",
					"RecursiveInwardRefs",
					"NumUniqueOutwardRefs",
					"UniqueOutwardRefs",
					"NumDirectOutwardRefs",
					"DirectOutwardRefs",
					"NumRecursiveOutwardRefs",
					"RecursiveOutwardRefs",
					"ObjSize",
					"ObjFiles",
					"BinSize",
					"BinFiles",
				];
				writer.WriteLine(String.Join(",", columns));

				foreach (ModuleDependencyGraphNode moduleNode in moduleNodes)
				{
					columns.Clear();
					columns.Add(moduleNode.Module.Name);
					columns.Add(moduleNode.Chain.Format());
					columns.Add($"{moduleNode.UniqueInwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", moduleNode.UniqueInwardRefs.Select(static x => x.Name).OrderBy(static x => x))}\"");
					columns.Add($"{moduleNode.DirectInwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", moduleNode.DirectInwardRefs.Select(static x => x.Name))}\"");
					columns.Add($"{moduleNode.RecursiveInwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", moduleNode.RecursiveInwardRefs.Select(static x => x.Name).OrderBy(static x => x))}\"");
					columns.Add($"{moduleNode.UniqueOutwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", moduleNode.UniqueOutwardRefs.Select(static x => x.Name).OrderBy(static x => x))}\"");
					columns.Add($"{moduleNode.DirectOutwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", moduleNode.DirectOutwardRefs.Select(static x => x.Name))}\"");
					columns.Add($"{moduleNode.RecursiveOutwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", moduleNode.RecursiveOutwardRefs.Select(static x => x.Name).OrderBy(static x => x))}\"");
					columns.Add($"{moduleNode.ObjSize}");
					columns.Add($"\"{String.Join(", ", moduleNode.ObjectFiles.Select(static x => x.GetFileName()).OrderBy(static x => x))}\"");
					columns.Add($"{moduleNode.BinSize}");
					columns.Add($"\"{String.Join(", ", moduleNode.BinaryFiles.Select(static x => x.GetFileName()).OrderBy(static x => x))}\"");
					writer.WriteLine(String.Join(",", columns));
				}
			}
		}

		private static void WritePluginInformationCsv(ImmutableArray<PluginDependencyGraphNode> pluginNodes, FileReference csvFile)
		{
			using (StreamWriter writer = new(csvFile.FullName))
			{
				List<string> columns =
				[
					"Plugin",
					"ShortestPath",
					"NumUniqueInwardRefs",
					"UniqueInwardRefs",
					"NumDirectInwardRefs",
					"DirectInwardRefs",
					"NumRecursiveInwardRefs",
					"RecursiveInwardRefs",
					"NumUniqueOutwardRefs",
					"UniqueOutwardRefs",
					"NumDirectOutwardRefs",
					"DirectOutwardRefs",
					"NumRecursiveOutwardRefs",
					"RecursiveOutwardRefs",
				];
				writer.WriteLine(String.Join(",", columns));

				foreach (PluginDependencyGraphNode pluginNode in pluginNodes)
				{
					columns.Clear();
					columns.Add(pluginNode.Name);
					columns.Add(pluginNode.Chain.Format());
					columns.Add($"{pluginNode.UniqueInwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", pluginNode.UniqueInwardRefs.Select(static x => x.Name).OrderBy(static x => x))}\"");
					columns.Add($"{pluginNode.DirectInwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", pluginNode.DirectInwardRefs.Select(static x => x.Name))}\"");
					columns.Add($"{pluginNode.RecursiveInwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", pluginNode.RecursiveInwardRefs.Select(static x => x.Name).OrderBy(static x => x))}\"");
					columns.Add($"{pluginNode.UniqueOutwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", pluginNode.UniqueOutwardRefs.Select(static x => x.Name).OrderBy(static x => x))}\"");
					columns.Add($"{pluginNode.DirectOutwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", pluginNode.DirectOutwardRefs.Select(static x => x.Name))}\"");
					columns.Add($"{pluginNode.RecursiveOutwardRefs.Count}");
					columns.Add($"\"{String.Join(", ", pluginNode.RecursiveOutwardRefs.Select(static x => x.Name).OrderBy(static x => x))}\"");
					writer.WriteLine(String.Join(",", columns));
				}
			}
		}

		private static void WriteExternalCsv(ImmutableArray<ModuleDependencyGraphNode> externalModules, FileReference csvFile)
		{
			using (StreamWriter writer = new(csvFile.FullName))
			{
				List<string> columns =
				[
					"Module",
					"Uri",
					"Version",
					"TpsFile",
				];
				writer.WriteLine(String.Join(",", columns));

				foreach (ModuleDependencyGraphNode moduleNode in externalModules)
				{
					columns.Clear();
					columns.Add(moduleNode.Module.Name);
					columns.Add(moduleNode.ExternalMetadata?.Uri.ToString() ?? "<unavailable>");
					columns.Add(moduleNode.ExternalMetadata?.Version ?? "<unavailable>");
					columns.Add(moduleNode.ExternalMetadata?.TpsFilePath.ToString() ?? "<unavailable>");
					writer.WriteLine(String.Join(",", columns));
				}
			}
		}

		private class ModuleDependencyGraphNode(UEBuildModule module) : DependencyGraphNode
		{
			public UEBuildModule Module { get; } = module;

			public List<FileReference> ObjectFiles = [];
			public long ObjSize = 0;
			public List<FileReference> BinaryFiles = [];
			public long BinSize = 0;
			public ProcessedExternalModuleMetadata? ExternalMetadata = null;

			public override string Name => Module.Name;

			public static PartialDependencyGraph<UEBuildModule, ModuleDependencyGraphNode> GetPartialDependencyGraph() =>
				new PartialDependencyGraph<UEBuildModule, ModuleDependencyGraphNode>(MakeNode, GetDirectDependencies);

			private static ModuleDependencyGraphNode MakeNode(UEBuildModule module) => new(module);
			private static IEnumerable<UEBuildModule> GetDirectDependencies(UEBuildModule module)
			{
				List<UEBuildModule> directDependencies = [];
				module.GetAllDependencyModules(directDependencies, [], bIncludeDynamicallyLoaded: true, bForceCircular: true, bOnlyDirectDependencies: true);
				return directDependencies;
			}
		}

		private class PluginDependencyGraphNode(UEBuildPlugin plugin) : DependencyGraphNode
		{
			public UEBuildPlugin Plugin { get; } = plugin;

			public override string Name => Plugin.File.GetFileName();

			public static PartialDependencyGraph<UEBuildPlugin, PluginDependencyGraphNode> GetPartialDependencyGraph() =>
				new PartialDependencyGraph<UEBuildPlugin, PluginDependencyGraphNode>(MakeNode, GetDirectDependencies);

			private static PluginDependencyGraphNode MakeNode(UEBuildPlugin plugin) => new(plugin);
			private static IEnumerable<UEBuildPlugin> GetDirectDependencies(UEBuildPlugin plugin) =>
				plugin.Dependencies?.OrderBy(static x => x.Name) ?? Enumerable.Empty<UEBuildPlugin>();
		}
	}
}
