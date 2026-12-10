// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Text;
using System.Text.RegularExpressions;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using CommunityToolkit.Mvvm.ComponentModel;
using EpicGames.Core;

namespace UnrealToolbox
{
	enum ToolItemCategory
	{
		UpdateAvailable,
		Installed,
		Available
	}

	partial class ToolsWindowItemViewModel : ObservableObject, IDisposable
	{
		static readonly SolidColorBrush[] s_avatarPalette = new SolidColorBrush[]
		{
			new SolidColorBrush(Color.Parse("#0078D4")),
			new SolidColorBrush(Color.Parse("#107C10")),
			new SolidColorBrush(Color.Parse("#CA5010")),
			new SolidColorBrush(Color.Parse("#881798")),
			new SolidColorBrush(Color.Parse("#038387")),
			new SolidColorBrush(Color.Parse("#C239B3")),
			new SolidColorBrush(Color.Parse("#D13438")),
			new SolidColorBrush(Color.Parse("#4A6FA5")),
			new SolidColorBrush(Color.Parse("#8764B8")),
			new SolidColorBrush(Color.Parse("#00B7C3")),
			new SolidColorBrush(Color.Parse("#E3008C")),
			new SolidColorBrush(Color.Parse("#498205")),
			new SolidColorBrush(Color.Parse("#DA3B01")),
			new SolidColorBrush(Color.Parse("#0063B1")),
			new SolidColorBrush(Color.Parse("#B4009E")),
			new SolidColorBrush(Color.Parse("#E74856")),
			new SolidColorBrush(Color.Parse("#00CC6A")),
			new SolidColorBrush(Color.Parse("#F7630C")),
			new SolidColorBrush(Color.Parse("#2D7D9A")),
			new SolidColorBrush(Color.Parse("#9B0062")),
			new SolidColorBrush(Color.Parse("#567C73")),
			new SolidColorBrush(Color.Parse("#7A4F50")),
			new SolidColorBrush(Color.Parse("#0099BC")),
			new SolidColorBrush(Color.Parse("#7E735F")),
			new SolidColorBrush(Color.Parse("#2C5F2D")),
			new SolidColorBrush(Color.Parse("#BE4B48")),
			new SolidColorBrush(Color.Parse("#5B5EA6")),
			new SolidColorBrush(Color.Parse("#E07C24")),
			new SolidColorBrush(Color.Parse("#1B998B")),
			new SolidColorBrush(Color.Parse("#A23B72")),
			new SolidColorBrush(Color.Parse("#3C6E71")),
			new SolidColorBrush(Color.Parse("#C44536")),
			new SolidColorBrush(Color.Parse("#6B4C9A")),
			new SolidColorBrush(Color.Parse("#3D8B37")),
			new SolidColorBrush(Color.Parse("#D4526E")),
			new SolidColorBrush(Color.Parse("#2980B9")),
			new SolidColorBrush(Color.Parse("#8E44AD")),
			new SolidColorBrush(Color.Parse("#16A085")),
			new SolidColorBrush(Color.Parse("#D35400")),
			new SolidColorBrush(Color.Parse("#C0392B")),
			new SolidColorBrush(Color.Parse("#27AE60")),
			new SolidColorBrush(Color.Parse("#2C3E8C")),
			new SolidColorBrush(Color.Parse("#E67E22")),
			new SolidColorBrush(Color.Parse("#1ABC9C")),
			new SolidColorBrush(Color.Parse("#9B59B6")),
			new SolidColorBrush(Color.Parse("#E84393")),
			new SolidColorBrush(Color.Parse("#0984E3")),
			new SolidColorBrush(Color.Parse("#6C5CE7")),
			new SolidColorBrush(Color.Parse("#00B894")),
			new SolidColorBrush(Color.Parse("#E17055")),
			new SolidColorBrush(Color.Parse("#6F1E51")),
			new SolidColorBrush(Color.Parse("#0C7B93")),
			new SolidColorBrush(Color.Parse("#B53471")),
			new SolidColorBrush(Color.Parse("#1E6F5C")),
			new SolidColorBrush(Color.Parse("#A8334C")),
			new SolidColorBrush(Color.Parse("#3B7DD8")),
			new SolidColorBrush(Color.Parse("#7C3AED")),
			new SolidColorBrush(Color.Parse("#059669")),
			new SolidColorBrush(Color.Parse("#DC2626")),
			new SolidColorBrush(Color.Parse("#EA580C")),
			new SolidColorBrush(Color.Parse("#4338CA")),
			new SolidColorBrush(Color.Parse("#0D9488")),
			new SolidColorBrush(Color.Parse("#DB2777")),
			new SolidColorBrush(Color.Parse("#2563EB"))
		};

		static readonly SolidColorBrush s_installedBrush = new SolidColorBrush(Color.Parse("#107C10"));
		static readonly SolidColorBrush s_updateBrush = new SolidColorBrush(Color.Parse("#0078D4"));
		static readonly SolidColorBrush s_errorBrush = new SolidColorBrush(Color.Parse("#D13438"));
		static readonly SolidColorBrush s_busyBrush = new SolidColorBrush(Color.Parse("#CA5010"));
		static readonly SolidColorBrush s_installBrush = new SolidColorBrush(Color.Parse("#0078D4"));
		static readonly SolidColorBrush s_runBrush = new SolidColorBrush(Color.Parse("#038387"));
		static readonly SolidColorBrush s_transparentBrush = new SolidColorBrush(Colors.Transparent);
		// Source colors match the filter-dropdown dot colors in ToolsWindowViewModel for visual consistency.
		static readonly SolidColorBrush s_hordeSourceBrush = new SolidColorBrush(Color.Parse("#2DD4BF"));
		static readonly SolidColorBrush s_ugsSourceBrush = new SolidColorBrush(Color.Parse("#C4B5FD"));
		static readonly SolidColorBrush s_githubSourceBrush = new SolidColorBrush(Color.Parse("#FBBF24"));

		readonly IToolCatalogItem _item;
		readonly IToolCatalog _catalog;
		string? _iconImagePath;

		public ToolsWindowItemViewModel(IToolCatalogItem item, IToolCatalog catalog)
		{
			_item = item;
			_catalog = catalog;
			_item.OnItemChanged += UpdateFromModel;
			UpdateFromModel();
		}

		public void Dispose()
		{
			_item.OnItemChanged -= UpdateFromModel;
			Bitmap? oldIconImage = IconImage;
			IconImage = null;
			ShowIcon = false;
			ShowInitialsAvatar = true;
			_iconImagePath = null;
			oldIconImage?.Dispose();
		}

		[ObservableProperty]
		string _name = String.Empty;

		[ObservableProperty]
		string _description = String.Empty;

		[ObservableProperty]
		string _dependencyText = String.Empty;

		[ObservableProperty]
		bool _showDependencies;

		[ObservableProperty]
		string _requiredByText = String.Empty;

		[ObservableProperty]
		bool _showRequiredBy;

		[ObservableProperty]
		string _status = String.Empty;

		[ObservableProperty]
		bool _showStatusLink;

		[ObservableProperty]
		bool _showStatusText;

		[ObservableProperty]
		bool _showAdd;

		[ObservableProperty]
		bool _showUpdate;

		[ObservableProperty]
		bool _showRemove;

		[ObservableProperty]
		bool _canRemove = true;

		[ObservableProperty]
		string _removeTooltip = "Remove";

		[ObservableProperty]
		bool _showRun;

		[ObservableProperty]
		bool _isBusy;

		[ObservableProperty]
		bool _showSource;

		[ObservableProperty]
		string _sourceLabel = String.Empty;

		[ObservableProperty]
		string _sourceTooltip = String.Empty;

		[ObservableProperty]
		IBrush? _sourceBrush;

		[ObservableProperty]
		string _initials = String.Empty;

		[ObservableProperty]
		SolidColorBrush _avatarBackground = s_avatarPalette[0];

		[ObservableProperty]
		Bitmap? _iconImage;

		[ObservableProperty]
		bool _showIcon;

		[ObservableProperty]
		bool _showInitialsAvatar = true;

		[ObservableProperty]
		string _statusText = String.Empty;

		[ObservableProperty]
		SolidColorBrush _statusBrush = s_transparentBrush;

		[ObservableProperty]
		bool _showStatusBadge;

		[ObservableProperty]
		bool _isStatusBadgeClickable;

		[ObservableProperty]
		ToolItemCategory _category;

		[ObservableProperty]
		bool _isPinned;

		[ObservableProperty]
		bool _isNotPinned = true;

		[ObservableProperty]
		int _pinOrder;

		[ObservableProperty]
		string _pinBadgeText = "Pin";

		[ObservableProperty]
		string _versionText = String.Empty;

		[ObservableProperty]
		string _versionTooltip = String.Empty;

		[ObservableProperty]
		string _secondaryBadgeText = String.Empty;

		[ObservableProperty]
		SolidColorBrush _secondaryBadgeBrush = s_transparentBrush;

		[ObservableProperty]
		bool _showSecondaryBadge;

		[ObservableProperty]
		bool _showGridBadge;

		[ObservableProperty]
		string _gridTooltip = String.Empty;

		[ObservableProperty]
		bool _isTabDimmed;

		void UpdateFromModel()
		{
			Name = PreventHyphenBreak(SplitCamelCase(_item.Name));
			Description = PreventHyphenBreak(_item.Description);

			IReadOnlyList<string> depNames = _item.DependencyNames;
			if (depNames.Count > 0)
			{
				DependencyText = "Requires: " + String.Join(", ", depNames.Select(n => SplitCamelCase(n)));
				ShowDependencies = true;
			}
			else
			{
				DependencyText = String.Empty;
				ShowDependencies = false;
			}

			PendingToolDeploymentInfo? pending = _item.Pending;
			if (pending != null)
			{
				if (pending.Message != null)
				{
					Status = pending.Message;
				}
				else if (pending.Deployment == null)
				{
					Status = "Removing...";
				}
				else
				{
					Status = $"Updating to {pending.Deployment.Version}...";
				}
				IsBusy = !pending.Failed;
			}
			else
			{
				ToolDeploymentInfo? current = _item.Current;
				if (current != null)
				{
					Status = current.Version;
				}
				else
				{
					Status = String.Empty;
				}
				IsBusy = false;
			}

			ShowStatusLink = _item.Pending != null && _item.Pending.ShowLogLink;
			ShowStatusText = !String.IsNullOrEmpty(Status) && !ShowStatusLink;
			ShowAdd = _item.Latest != null && _item.Current == null;
			ShowUpdate = _item.Latest != null && _item.Current != null && _item.Latest.Id != _item.Current.Id;
			ShowRemove = _item.Current != null;
			IReadOnlyList<string> requiredBy = _item.RequiredByNames;
			CanRemove = requiredBy.Count == 0;
			RemoveTooltip = requiredBy.Count > 0
				? "Required by " + String.Join(", ", requiredBy.Select(n => SplitCamelCase(n)))
				: "Remove";
			if (requiredBy.Count > 0)
			{
				RequiredByText = "Required by: " + String.Join(", ", requiredBy.Select(n => SplitCamelCase(n)));
				ShowRequiredBy = true;
			}
			else
			{
				RequiredByText = String.Empty;
				ShowRequiredBy = false;
			}
			ShowRun = _item.Current != null && _item.Current.Config.RunCommand != null;

			ToolSourceInfo? source = _item.Source;
			ShowSource = source != null;

			if (source != null)
			{
				SourceTooltip = source.Detail;
				if (source.Kind == ToolSourceKind.Horde)
				{
					SourceLabel = "Horde";
					SourceBrush = s_hordeSourceBrush;
				}
				else if (source.Kind == ToolSourceKind.UnrealGameSync)
				{
					SourceLabel = "UGS";
					SourceBrush = s_ugsSourceBrush;
				}
				else
				{
					SourceLabel = "GitHub";
					SourceBrush = s_githubSourceBrush;
				}
			}

			Initials = ComputeInitials(Name);
			AvatarBackground = ComputeAvatarColor(Name);
			UpdateIconImage(_item.Current);

			IsStatusBadgeClickable = false;
			ShowSecondaryBadge = false;
			SecondaryBadgeText = String.Empty;
			SecondaryBadgeBrush = s_transparentBrush;

			bool hasUpdate = _item.Current != null && _item.Latest != null && _item.Latest.Id != _item.Current.Id;

			if (pending != null)
			{
				if (pending.Failed)
				{
					StatusText = "Failed";
					StatusBrush = s_errorBrush;
				}
				else
				{
					StatusText = pending.Message ?? "Working...";
					StatusBrush = s_busyBrush;
				}
				ShowStatusBadge = true;
			}
			else if (hasUpdate)
			{
				StatusText = "Update";
				StatusBrush = s_updateBrush;
				ShowStatusBadge = true;
				IsStatusBadgeClickable = true;
			}
			else if (_item.Current != null)
			{
				StatusText = "Installed";
				StatusBrush = s_installedBrush;
				ShowStatusBadge = true;
			}
			else if (_item.Latest != null)
			{
				StatusText = "Install";
				StatusBrush = s_installBrush;
				ShowStatusBadge = true;
				IsStatusBadgeClickable = true;
			}
			else
			{
				StatusText = String.Empty;
				StatusBrush = s_transparentBrush;
				ShowStatusBadge = false;
			}

			if (ShowRun && (pending == null || pending.Failed))
			{
				SecondaryBadgeText = "Run";
				SecondaryBadgeBrush = s_runBrush;
				ShowSecondaryBadge = true;
			}

			ShowGridBadge = ShowStatusBadge;

			if (pending != null)
			{
				Category = ToolItemCategory.Installed;
			}
			else if (hasUpdate)
			{
				Category = ToolItemCategory.UpdateAvailable;
			}
			else if (_item.Current != null)
			{
				Category = ToolItemCategory.Installed;
			}
			else
			{
				Category = ToolItemCategory.Available;
			}

			VersionTooltip = ComputeRawVersionText();
			VersionText = ComputeVersionText();

			IsPinned = _item.IsPinned;
			IsNotPinned = !_item.IsPinned;
			PinOrder = _item.PinOrder;
			PinBadgeText = _item.IsPinned ? "Unpin" : "Pin";

			// Build combined tooltip for grid tiles
			StringBuilder tipBuilder = new StringBuilder();
			tipBuilder.Append(Description);
			if (ShowDependencies)
			{
				tipBuilder.AppendLine();
				tipBuilder.Append(DependencyText);
			}
			if (ShowRequiredBy)
			{
				tipBuilder.AppendLine();
				tipBuilder.Append(RequiredByText);
			}
			GridTooltip = tipBuilder.ToString();
		}

		string ComputeRawVersionText()
		{
			string? currentVersion = _item.Current?.Version;
			string? latestVersion = _item.Latest?.Version;

			if (currentVersion != null && latestVersion != null && _item.Latest!.Id != _item.Current!.Id)
			{
				return $"{currentVersion} \u2192 {latestVersion}";
			}
			if (currentVersion != null)
			{
				return currentVersion;
			}
			if (latestVersion != null)
			{
				return latestVersion;
			}
			return String.Empty;
		}

		string ComputeVersionText()
		{
			string? currentVersion = _item.Current?.Version;
			string? latestVersion = _item.Latest?.Version;

			if (currentVersion != null && latestVersion != null && _item.Latest!.Id != _item.Current!.Id)
			{
				return $"{ShortenVersion(currentVersion)} \u2192 {ShortenVersion(latestVersion)}";
			}
			if (currentVersion != null)
			{
				return ShortenVersion(currentVersion);
			}
			if (latestVersion != null)
			{
				return ShortenVersion(latestVersion);
			}
			return String.Empty;
		}

		static string ShortenVersion(string version)
		{
			// GUID pattern: 8-4-4-4-12 hex chars
			if (Regex.IsMatch(version, @"^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"))
			{
				return version.Substring(0, 8);
			}

			// CL path pattern: ++Depot+Stream-CL-12345 -> CL-12345
			Match clMatch = Regex.Match(version, @"CL-\d+");
			if (clMatch.Success)
			{
				return clMatch.Value;
			}

			return version;
		}

		void UpdateIconImage(CurrentToolDeploymentInfo? current)
		{
			string? iconPath = ResolveIconPath(current);
			if (String.Equals(iconPath, _iconImagePath, StringComparison.OrdinalIgnoreCase))
			{
				ShowIcon = IconImage != null;
				ShowInitialsAvatar = IconImage == null;
				return;
			}

			_iconImagePath = iconPath;

			Bitmap? oldIconImage = IconImage;
			IconImage = null;
			oldIconImage?.Dispose();

			if (iconPath != null)
			{
				try
				{
					IconImage = new Bitmap(iconPath);
				}
				catch
				{
					IconImage = null;
				}
			}

			ShowIcon = IconImage != null;
			ShowInitialsAvatar = IconImage == null;
		}

		static string? ResolveIconPath(CurrentToolDeploymentInfo? current)
		{
			if (current == null || String.IsNullOrWhiteSpace(current.Config.Icon) || Path.IsPathRooted(current.Config.Icon))
			{
				return null;
			}

			FileReference iconFile = FileReference.Combine(current.Dir, current.Config.Icon);
			if (!iconFile.IsUnderDirectory(current.Dir) || !FileReference.Exists(iconFile))
			{
				return null;
			}

			return iconFile.FullName;
		}

		static string ComputeInitials(string name)
		{
			if (String.IsNullOrWhiteSpace(name))
			{
				return "?";
			}

			string[] words = name.Split(' ', StringSplitOptions.RemoveEmptyEntries);
			if (words.Length >= 2)
			{
				return $"{Char.ToUpperInvariant(words[0][0])}{Char.ToUpperInvariant(words[1][0])}";
			}
			if (words.Length == 1 && words[0].Length >= 2)
			{
				return $"{Char.ToUpperInvariant(words[0][0])}{Char.ToUpperInvariant(words[0][1])}";
			}
			return $"{Char.ToUpperInvariant(words[0][0])}";
		}

		static string SplitCamelCase(string name)
		{
			if (String.IsNullOrEmpty(name) || name.Contains(' ', StringComparison.OrdinalIgnoreCase))
			{
				return name;
			}

			StringBuilder sb = new StringBuilder(name.Length + 4);
			sb.Append(name[0]);
			for (int idx = 1; idx < name.Length; idx++)
			{
				char c = name[idx];
				if (Char.IsUpper(c) && !Char.IsUpper(name[idx - 1]))
				{
					sb.Append(' ');
				}
				else if (Char.IsUpper(c) && idx + 1 < name.Length && !Char.IsUpper(name[idx + 1]) && Char.IsLetter(name[idx + 1]))
				{
					sb.Append(' ');
				}
				sb.Append(c);
			}
			return sb.ToString();
		}

		static string PreventHyphenBreak(string text)
		{
			return text.Replace('-', '\u2011');
		}

		static SolidColorBrush ComputeAvatarColor(string name)
		{
			int hash = name.GetHashCode(StringComparison.Ordinal);
			int index = Math.Abs(hash) % s_avatarPalette.Length;
			return s_avatarPalette[index];
		}

		[SuppressMessage("Performance", "CA1822:Mark members as static", Justification = "Avalonia cannot call static methods as a binding")]
		public void ShowLog()
		{
			if (OperatingSystem.IsWindows() && Program.LogFile != null)
			{
				Process.Start(new ProcessStartInfo(Program.LogFile.FullName) { UseShellExecute = true });
			}
		}

		public void TogglePin()
			=> _catalog.SetPinned(_item.Id, !_item.IsPinned);

		public void Run()
			=> _item.Run();

		public void Add()
			=> _item.Install();

		public void Remove()
		{
			if (CanRemove)
			{
				_item.Uninstall();
			}
		}

		public void Update()
			=> _item.Install();

		public void StatusBadgeCommand()
		{
			if (String.Equals(StatusText, "Update", StringComparison.Ordinal))
			{
				Update();
			}
			else if (String.Equals(StatusText, "Install", StringComparison.Ordinal))
			{
				Add();
			}
		}

		public void SecondaryBadgeCommand()
		{
			if (String.Equals(SecondaryBadgeText, "Run", StringComparison.Ordinal))
			{
				Run();
			}
		}
	}
}
