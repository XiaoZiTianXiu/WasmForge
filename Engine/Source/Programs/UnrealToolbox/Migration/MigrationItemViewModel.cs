// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using CommunityToolkit.Mvvm.ComponentModel;

namespace UnrealToolbox
{
	enum MigrationItemState
	{
		Ready,
		Uninstalling,
		Installing,
		Completed,
		Failed,
		AlreadyMigrated,
		MissingSource,
		MissingTarget
	}

	partial class MigrationItemViewModel : ObservableObject, IDisposable
	{
		readonly ToolMigrationEntry _entry;
		IToolCatalogItem? _ugsItem;
		IToolCatalogItem? _hordeItem;
		MigrationItemState _pendingTransition;

		public ToolMigrationEntry Entry => _entry;

		public string DisplayName => _entry.DisplayName;

		[ObservableProperty]
		string _statusText = String.Empty;

		[ObservableProperty]
		bool _isBusy;

		[ObservableProperty]
		bool _canMigrate;

		[ObservableProperty]
		MigrationItemState _state;

		public MigrationItemViewModel(ToolMigrationEntry entry, IToolCatalogItem? ugsItem, IToolCatalogItem? hordeItem)
		{
			_entry = entry;
			_ugsItem = ugsItem;
			_hordeItem = hordeItem;

			if (_ugsItem != null)
			{
				_ugsItem.OnItemChanged += OnItemChanged;
			}
			if (_hordeItem != null)
			{
				_hordeItem.OnItemChanged += OnItemChanged;
			}

			ComputeState();
		}

		public void Dispose()
		{
			if (_ugsItem != null)
			{
				_ugsItem.OnItemChanged -= OnItemChanged;
			}
			if (_hordeItem != null)
			{
				_hordeItem.OnItemChanged -= OnItemChanged;
			}
		}

		public void UpdateCatalogItems(IToolCatalogItem? ugsItem, IToolCatalogItem? hordeItem)
		{
			if (_ugsItem != null)
			{
				_ugsItem.OnItemChanged -= OnItemChanged;
			}
			if (_hordeItem != null)
			{
				_hordeItem.OnItemChanged -= OnItemChanged;
			}

			_ugsItem = ugsItem;
			_hordeItem = hordeItem;

			if (_ugsItem != null)
			{
				_ugsItem.OnItemChanged += OnItemChanged;
			}
			if (_hordeItem != null)
			{
				_hordeItem.OnItemChanged += OnItemChanged;
			}

			// Only recompute if we're not in the middle of a migration
			if (State != MigrationItemState.Uninstalling && State != MigrationItemState.Installing)
			{
				ComputeState();
			}
		}

		public void Migrate()
		{
			if (!CanMigrate)
			{
				return;
			}

			State = MigrationItemState.Uninstalling;
			_pendingTransition = MigrationItemState.Uninstalling;
			UpdateVisuals();

			_ugsItem!.Uninstall();
		}

		void OnItemChanged()
		{
			if (_pendingTransition == MigrationItemState.Uninstalling)
			{
				HandleUninstallProgress();
			}
			else if (_pendingTransition == MigrationItemState.Installing)
			{
				HandleInstallProgress();
			}
			else
			{
				ComputeState();
			}
		}

		void HandleUninstallProgress()
		{
			if (_ugsItem == null)
			{
				return;
			}

			PendingToolDeploymentInfo? pending = _ugsItem.Pending;
			if (pending != null && pending.Failed)
			{
				_pendingTransition = 0;
				State = MigrationItemState.Failed;
				UpdateVisuals();
				return;
			}

			// Uninstall is done when Current is null and there's no pending operation
			if (_ugsItem.Current == null && _ugsItem.Pending == null)
			{
				State = MigrationItemState.Installing;
				_pendingTransition = MigrationItemState.Installing;
				UpdateVisuals();

				_hordeItem!.Install();
			}
		}

		void HandleInstallProgress()
		{
			if (_hordeItem == null)
			{
				return;
			}

			PendingToolDeploymentInfo? pending = _hordeItem.Pending;
			if (pending != null && pending.Failed)
			{
				_pendingTransition = 0;
				State = MigrationItemState.Failed;
				UpdateVisuals();
				return;
			}

			// Install is done when Current is set and there's no pending operation
			if (_hordeItem.Current != null && _hordeItem.Pending == null)
			{
				_pendingTransition = 0;
				State = MigrationItemState.Completed;
				UpdateVisuals();
			}
		}

		void ComputeState()
		{
			bool ugsInstalled = _ugsItem != null && _ugsItem.Current != null;
			bool hordeInstalled = _hordeItem != null && _hordeItem.Current != null;
			bool hordeAvailable = _hordeItem != null && _hordeItem.Latest != null;

			if (hordeInstalled && !ugsInstalled)
			{
				State = MigrationItemState.AlreadyMigrated;
			}
			else if (!ugsInstalled)
			{
				State = MigrationItemState.MissingSource;
			}
			else if (!hordeAvailable)
			{
				State = MigrationItemState.MissingTarget;
			}
			else
			{
				State = MigrationItemState.Ready;
			}

			UpdateVisuals();
		}

		void UpdateVisuals()
		{
			switch (State)
			{
				case MigrationItemState.Ready:
					StatusText = "Ready";
					IsBusy = false;
					CanMigrate = true;
					break;
				case MigrationItemState.Uninstalling:
					StatusText = "Removing UGS version...";
					IsBusy = true;
					CanMigrate = false;
					break;
				case MigrationItemState.Installing:
					StatusText = "Installing Horde version...";
					IsBusy = true;
					CanMigrate = false;
					break;
				case MigrationItemState.Completed:
					StatusText = "Migrated";
					IsBusy = false;
					CanMigrate = false;
					break;
				case MigrationItemState.Failed:
					StatusText = "Failed";
					IsBusy = false;
					CanMigrate = true;
					break;
				case MigrationItemState.AlreadyMigrated:
					StatusText = "Already on Horde";
					IsBusy = false;
					CanMigrate = false;
					break;
				case MigrationItemState.MissingSource:
					StatusText = "UGS version not installed";
					IsBusy = false;
					CanMigrate = false;
					break;
				case MigrationItemState.MissingTarget:
					StatusText = "Horde version unavailable";
					IsBusy = false;
					CanMigrate = false;
					break;
			}
		}
	}
}
