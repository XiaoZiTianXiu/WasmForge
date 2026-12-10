// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma warning disable CS8618

using System;
using System.Windows.Input;
using Timing_Data_Investigator.Models;

namespace Timing_Data_Investigator.Commands
{
	public class OpenTimingDataCommand : ICommand
	{
		private TimingDataViewModel ViewModelToOpen;

#pragma warning disable CS0067
		public event EventHandler? CanExecuteChanged;
#pragma warning restore CS0067

		public OpenTimingDataCommand(TimingDataViewModel TimingData)
		{
			ViewModelToOpen = TimingData;
		}

		public Action<TimingDataViewModel> OpenAction { get; set; }

		public bool CanExecute(object? parameter)
		{
			return true;
		}

		public void Execute(object? parameter)
		{
			OpenAction?.Invoke(ViewModelToOpen);
		}
	}
}
