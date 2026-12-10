// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Xml;
using AutomationUtils;
using EpicGames.Core;
using EpicGames.Horde.Artifacts;
using EpicGames.Horde.Commits;
using EpicGames.Horde.Storage;
using EpicGames.Horde.Streams;
using EpicGames.Horde.Utilities;
using EpicGames.ProjectStore;
using EpicGames.Serialization;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;

#nullable enable

namespace AutomationTool.Tasks
{
	/// <summary>
	/// Parameters for a <see cref="CloneCloudArtifactTask"/>.
	/// </summary>
	public class CloneCloudArtifactTaskParameters
	{
		/// <summary>
		/// Stream containing the artifact
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? StreamId { get; set; } = null!;

		/// <summary>
		/// Change number for the artifact
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? Commit { get; set; }

		/// <summary>
		/// Name of the artifact
		/// </summary>
		[TaskParameter(Optional = true)]
		public string Name { get; set; } = null!;

		/// <summary>
		/// Optional filter to require the artifact to be in build group
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? BuildGroup { get; set; } = null!;

		/// <summary>
		/// The artifact type. Determines the permissions and expiration policy for the artifact.
		/// </summary>
		[TaskParameter]
		public string Type { get; set; } = null!;

		/// <summary>
		/// The platform the artifact is created for
		/// </summary>
		[TaskParameter]
		public string Platform { get; set; } = null!;

		/// <summary>
		/// The path to the uproject this artifact is created for, this is optional if UAT is run with the -project option
		/// </summary>
		[TaskParameter(Optional = true)]
		public FileReference? Project { get; set; } = null!;

		/// <summary>
		/// Optional override for the hostname to use to connect to cloud storage
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? Host { get; set; }

		/// <summary>
		/// Optional override for the namespace to use, can also be set via environment variables and is defaulted from the BuildNamespace in the StorageServers ini
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? Namespace { get; set; }

		/// <summary>
		/// The access token to use
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? AccessToken { get; set; }

		/// <summary>
		/// Set the explicit http version to use. None to use http handshaking.
		/// </summary>
		[TaskParameter(Optional = true)]
		public string HttpVersion { get; set; } = "None";

		/// <summary>
		/// The namespace that the new build should be, optional - will use the same namespace as the build is in if omitted
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? NewBuildNamespace { get; set; }

		/// <summary>
		/// The bucket used by the new build, optional - will use the same bucket as the build is in if omitted
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? NewBuildBucket { get; set; }

		/// <summary>
		/// The project name used by the build, retains the value of the old build if not specified. Note that you need to also update the bucket explicitly to match your conventions.
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? NewProject { get; set; }

		/// <summary>
		/// The platform used by the build, retains the value of the old build if not specified. Note that you need to also update the bucket explicitly to match your conventions.
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? NewPlatform { get; set; }

		/// <summary>
		/// The branch name used by the build, retains the value of the old build if not specified. Note that you need to also update the bucket explicitly to match your conventions.
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? NewBranch { get; set; }

		/// <summary>
		/// The type used by the build, retains the value of the old build if not specified. Note that you need to also update the bucket explicitly to match your conventions.
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? NewType { get; set; }

		/// <summary>
		/// Optional semicolon separated list of build parts which will be cloned, if omitted all parts are cloned.
		/// </summary>
		[TaskParameter(Optional = true)]
		public string? BuildParts { get; set; }
	}

	/// <summary>
	/// Copies an artifact from Cloud DDC into a new artifact
	/// </summary>
	[TaskElement("CloneCloudArtifact", typeof(CloneCloudArtifactTaskParameters))]
	public class CloneCloudArtifactTask : BgTaskImpl
	{
		private readonly CloneCloudArtifactTaskParameters _parameters;

		/// <summary>
		/// Parameters for the task.
		/// </summary>
		protected CloneCloudArtifactTaskParameters Parameters => _parameters;

		/// <summary>
		/// Constructor.
		/// </summary>
		/// <param name="parameters">Parameters for this task.</param>
		public CloneCloudArtifactTask(CloneCloudArtifactTaskParameters parameters)
			=> _parameters = parameters;

		/// <summary>
		/// ExecuteAsync the task.
		/// </summary>
		/// <param name="job">Information about the current job.</param>
		/// <param name="buildProducts">Set of build products produced by this node.</param>
		/// <param name="tagNameToFileSet">Mapping from tag names to the set of files they include.</param>
		public override async Task ExecuteAsync(JobContext job, HashSet<FileReference> buildProducts, Dictionary<string, HashSet<FileReference>> tagNameToFileSet)
		{
			string? defaultProject = job.OwnerCommand?.ParseParamValue("Project");
			FileReference? defaultProjectFile = null;
			if (defaultProject != null && File.Exists(defaultProject))
			{
				defaultProjectFile = new FileReference(defaultProject);
			}

			FileReference? projectPath = _parameters.Project != null ? _parameters.Project : defaultProjectFile;
			string? project = projectPath != null ? projectPath.GetFileNameWithoutExtension() : null;
			if (projectPath == null || !File.Exists(projectPath.FullName))
			{
				// if the project is not an uproject that exists we can not scan for inis
				projectPath = null;
				Logger.LogInformation("\'{Project}\' is not a valid file. Not parsing ini files, config needs to be explicitly provided.", project);
			}

			if (project == null)
			{
				Logger.LogError("Project is null and no ProjectFile set for build graph. Unable to determine project for this upload.");
				return;
			}
			string platform = _parameters.Platform;

			ICloudStorage? cloudStorage = CommandUtils.ServiceScope.ServiceProvider.GetService<ICloudStorage>();
			CloudBuildOptionsOverride optionsOverride = new CloudBuildOptionsOverride();

			if (cloudStorage == null)
			{
				// TODO: If this actually happens we could likely initialize cloud storage ourselves
				throw new NotImplementedException("Failed to retrieve ICloudStorage from service provider, unable to continue");
			}

			// Figure out the current change and stream id
			StreamId streamId;
			if (!String.IsNullOrEmpty(_parameters.StreamId))
			{
				streamId = new StreamId(_parameters.StreamId);
			}
			else
			{
				string? streamIdEnvVar = HordeEnvVars.StreamId;
				if (!String.IsNullOrEmpty(streamIdEnvVar))
				{
					streamId = new StreamId(streamIdEnvVar);
				}
				else
				{
					throw new AutomationException($"Missing {HordeEnvKeys.StreamId} environment variable; unable to determine current stream.");
				}
			}

			string? cloudHostEnvVar = ZenEnvVars.CloudPublishHost;
			
			if (!String.IsNullOrEmpty(_parameters.Host))
			{
				optionsOverride.OverrideHost = _parameters.Host;
			}
			else if (!String.IsNullOrEmpty(cloudHostEnvVar))
			{
				optionsOverride.OverrideHost = cloudHostEnvVar;
			}

			string? cloudDefaultNamespaceEnv = ZenEnvVars.CloudPublishNamespace;
				
			if (!String.IsNullOrEmpty(_parameters.Namespace))
			{
				optionsOverride.NamespaceId = new NamespaceId(_parameters.Namespace);
			}
			else if (!String.IsNullOrEmpty(cloudDefaultNamespaceEnv))
			{
				optionsOverride.NamespaceId = new NamespaceId(cloudDefaultNamespaceEnv);
			}

			string httpVersion = _parameters.HttpVersion;
			if (String.IsNullOrEmpty(httpVersion) || httpVersion == "None")
			{
				string? httpVersionEnvironmentVariable = ZenEnvVars.CloudPublishHttpVersion;
				if (!String.IsNullOrEmpty(httpVersionEnvironmentVariable))
				{
					httpVersion = httpVersionEnvironmentVariable;
				}
			}

			if (!String.IsNullOrEmpty(_parameters.AccessToken))
			{
				optionsOverride.AccessToken = _parameters.AccessToken;
			}
			else
			{
				string? cloudAccessTokenEnvVar = ZenEnvVars.CloudDataCacheAccessToken;
				if (!String.IsNullOrEmpty(cloudAccessTokenEnvVar))
				{
					optionsOverride.AccessToken = cloudAccessTokenEnvVar;
				}
			}

			await cloudStorage.Reconfigure(options =>
			{
				if (projectPath != null && File.Exists(projectPath.FullName))
				{
					// initialize from the explicitly defined project name property for backwards compatibility reasons, this is usually read by the -ProjectFile argument to UAT
					options.ReadFromIni(projectPath);
				}
			});

			await cloudStorage.LoginAsync(unattended: true, optionsOverride);

			string? name = null;
			if (!String.IsNullOrEmpty(_parameters.Name))
			{
				name = _parameters.Name;
			}

			if (String.IsNullOrEmpty(_parameters.NewBuildNamespace) && String.IsNullOrEmpty(_parameters.NewBuildBucket))
			{
				throw new AutomationException("You need to specify at least one of NewBuildNamespace or NewBuildBucket to copy a build");
			}

			ArtifactType type = new ArtifactType(_parameters.Type);

			CloudStorageQueryBuilder queryBuilder = new();

			string branch = ICloudStorage.SanitizeBucketValue(streamId.ToString());
			queryBuilder.Equals("platform", ICloudStorage.SanitizeBucketValue(platform));
			
			if (name != null)
			{
				queryBuilder.Equals("name", name);
			}

			if (!String.IsNullOrEmpty(_parameters.BuildGroup))
			{
				queryBuilder.Equals("buildgroup", _parameters.BuildGroup);
			}

			queryBuilder.Equals("type", type.ToString());
			
			FindBuildResponse foundBuild;
			
			{
				CbObject queryObject = queryBuilder.Done();
				List<FindBuildResponse> matchingBuilds = await cloudStorage.FindBuildsAsync(project.ToLower(), type: type.ToString(), branch: branch, queryObject, searchOptions: new CloudBuildSearchOptions {Limit  = 2}, optionsOverride: optionsOverride, cancellationToken: CancellationToken.None).ToListAsync();

				if (matchingBuilds.Count == 0)
				{
					throw new AutomationException($"Unable to find any artifact matching given criteria in namespace {cloudStorage.GetCurrentNamespace(optionsOverride)} for project \"{project}\" and type \"{type}\" using criteria: {queryObject.ToJson()}");
				}

				if (matchingBuilds.Count != 1)
				{
					Logger.LogWarning("More then one matching artifact given criteria, using the latest build which is {BuildId}", matchingBuilds.First().BuildId);
				}

				foundBuild = matchingBuilds.First();
			}
			Logger.LogInformation("Copy artifact {BuildId} from bucket {BucketId}", foundBuild.BuildId, foundBuild.BucketId);
			await cloudStorage.CloneBuildAsync(foundBuild.BucketId, foundBuild.BuildId, new CloudBuildCloneBuildOptions
			{
				NewBuildNamespace = _parameters.NewBuildNamespace,
				NewBuildBucket = _parameters.NewBuildBucket,
				NewProject = _parameters.NewProject,
				NewPlatform = _parameters.NewPlatform,
				NewBranch = _parameters.NewBranch,
				NewType	= _parameters.NewType,
				IncludedBuildParts = _parameters.BuildParts != null ? SplitDelimitedList(_parameters.BuildParts) : null,
				AssumeHttp2 = String.Equals(httpVersion, "http2-only", StringComparison.OrdinalIgnoreCase)
			}, optionsOverride: optionsOverride);
		}

		/// <inheritdoc/>
		public override void Write(XmlWriter writer)
			=> Write(writer, _parameters);

		/// <inheritdoc/>
		public override IEnumerable<string> FindConsumedTagNames()
			=> Enumerable.Empty<string>();

		/// <inheritdoc/>
		public override IEnumerable<string> FindProducedTagNames()
			=> Enumerable.Empty<string>();
	}
}
