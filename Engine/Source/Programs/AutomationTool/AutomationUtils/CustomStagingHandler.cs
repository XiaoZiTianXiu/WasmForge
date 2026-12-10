// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using AutomationTool;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using static AutomationTool.CommandUtils;

/// <summary>
/// Support for generating custom packages, for example when targeting a specific game store
/// </summary>
public abstract class CustomStagingHandler
{
	/// <summary>
	/// Determines whether this custom packaging handler should be used in the given deployment context
	/// </summary>
	protected abstract bool TryInitialize(ProjectParams Params, DeploymentContext SC);

	/// <summary>
	/// Hook for adding additional files for staging.
	/// </summary>
	public virtual void GetFilesToStage(ProjectParams Params, DeploymentContext SC) { }

	/// <summary>
	/// Hook for adding additional files for staging when packaging a DLC plugin
	/// </summary>
	public virtual void GetFilesToStageForDLC(ProjectParams Params, DeploymentContext SC) { }

	/// <summary>
	/// Hook for when the build has been staged and the list of staged files is available
	/// </summary>
	public virtual void PostStagingFileCopy(ProjectParams Params, DeploymentContext SC) { }

	/// <summary>
	/// Hook for package generation
	/// </summary>
	public virtual void Package(ProjectParams Params, DeploymentContext SC, int WorkingCL) { }

	/// <summary>
	/// Hook for adding additional files for archiving.
	/// </summary>
	public virtual void GetFilesToArchive(ProjectParams Params, DeploymentContext SC ) { }

	/// <summary>
	/// Hook to augment the platform metadata dictionary staged during BuildCookRun.
	/// </summary>
	public virtual void OnEmitPlatformMetadata(IDictionary<string, object> Metadata, ProjectParams Params, DeploymentContext SC) { }

	/// <summary>
	/// If any active handler returns true, BuildCookRun skips the default per-DLC staging step
	/// (Platform.GetFilesToStageForDLC).
	/// </summary>
	public virtual bool ShouldSkipDefaultDLCStaging(ProjectParams Params, DeploymentContext SC) => false;

	/// <summary>
	/// If any active handler returns true, BuildCookRun skips the default packaging step
	/// (Platform.Package).
	/// </summary>
	public virtual bool ShouldSkipDefaultPackaging(ProjectParams Params, DeploymentContext SC) => false;

	/// <summary>
	/// Hook for deploying a package we have created
	/// </summary>
	public virtual bool TryDeploy(ProjectParams Params, DeploymentContext SC) => false;

	/// <summary>
	/// Hook for launching a package we have created
	/// </summary>
	public virtual IProcessResult TryRunClient(ERunOptions ClientRunFlags, string ClientApp, string ClientCmdLine, ProjectParams Params, DeploymentContext SC) => null;



	#region Private/boilerplate

	/// <summary>
	/// Validate and instantiate the given custom staging handlers for the current project. (Note this is returning a List not an IEnumerable to allow the caller to .ForEach() on the handlers)
	/// </summary>
	public static List<CustomStagingHandler> GetCustomStagingHandlers( ProjectParams Params, DeploymentContext SC)
	{
		// one-time static init. NB. Can't use the partial struct convention because automation classes are all in different assemblies
		if (HandlerRegistry == null)
		{
			HandlerRegistry = new();

			foreach (Assembly LoadedAssembly in ScriptManager.AllScriptAssemblies)
			{
				try
				{
					IEnumerable<Type> HandlerTypes = LoadedAssembly.GetTypes().Where(X => !X.IsAbstract && X.IsSubclassOf(typeof(CustomStagingHandler)));
					foreach (Type HandlerType in HandlerTypes)
					{
						HandlerRegistry.Add(HandlerType);
					}
				}
				catch(ReflectionTypeLoadException)
				{
				}
			}
		}

		// collect all handlers that are valid for the current project. Instances are cached per type
		// so reflection cost is paid once across multiple call sites in a single BuildCookRun.
		List<CustomStagingHandler> AvailableHandlers = [];
		foreach (Type HandlerType in HandlerRegistry)
		{
			if (!HandlerInstanceCache.TryGetValue(HandlerType, out CustomStagingHandler Handler))
			{
				try
				{
					Handler = (CustomStagingHandler)Activator.CreateInstance(HandlerType);
				}
				catch (Exception)
				{
					Handler = null;
				}
				HandlerInstanceCache[HandlerType] = Handler;
			}

			if (Handler != null && Handler.TryInitialize(Params, SC))
			{
				AvailableHandlers.Add(Handler);
			}
		}

		return AvailableHandlers;
	}

	private static List<Type> HandlerRegistry = null;
	private static readonly Dictionary<Type, CustomStagingHandler> HandlerInstanceCache = new();

	#endregion
}


