// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Gauntlet;
using System.Linq;

namespace UE
{
	/// <summary>
	/// Implements the functionality of testing the cooking process with the possibility of restarting the cooking in a new editor
	/// </summary>
	public class CookByTheBookEditors : CookByTheBookEditor
	{
		protected int CookRunIndex;

		protected override CookRunConfig CurrentCookRun => CookRuns.ElementAtOrDefault(CookRunIndex);

		public CookByTheBookEditors(UnrealTestContext InContext) : base(InContext)
		{
			// Do nothing
		}

		public override void CleanupTest()
		{
			CookRunIndex = 0;
			base.CleanupTest();
		}

		public override UnrealTestConfiguration GetConfiguration()
		{
			UnrealTestConfiguration Config = base.GetConfiguration();

			foreach (CookRunConfig RunConfig in CookRuns.Skip(1))
			{
				SetEditorRole(Config, true, RunConfig);
			}

			return Config;
		}

		protected void RestartEditorRole()
		{
			if (CookRunIndex >= CookRuns.Length - 1)
			{
				ReportError("No more editor runs available");
				CompleteTest(TestResult.Failed);
				return;
			}

			ReportInfo("Restart the editor");

			StopRunningRoles();
			MarkTestStarted(); // to prevent the test from being marked as completed and continue to run

			if (!CookHelpers.TryLaunchDeferredRole(UnrealApp.SessionInstance, UnrealTargetRole.Editor))
			{
				ReportError($"Couldn't launch the deferred role {UnrealTargetRole.Editor}");
				CompleteTest(TestResult.Failed);
				return;
			}

			CookRunIndex++;
			InitTest();
		}

		private void StopRunningRoles()
		{
			IAppInstance[] RunningInstances = CookHelpers.GetRunningInstances(UnrealApp);

			if (!RunningInstances.Any())
			{
				ReportError("Couldn't stop the running roles");
				CompleteTest(TestResult.Failed);
				return;
			}

			ReportInfo("Shutting down the running roles");

			foreach (IAppInstance RunningInstance in RunningInstances)
			{
				RunningInstance.Kill();
			}
		}
	}
}
