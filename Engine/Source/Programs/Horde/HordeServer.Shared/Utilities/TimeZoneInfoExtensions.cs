// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Utilities
{
	/// <summary>
	/// Extension methods for <see cref="TimeZoneInfo"/>
	/// </summary>
	public static class TimeZoneInfoExtensions
	{
		/// <summary>
		/// Gets the start of the day for the given datetime in UTC, respecting the configured timezone.
		/// </summary>
		/// <param name="timeZone">Time zone to adjust for</param>
		/// <param name="time">Time to convert</param>
		/// <returns>UTC datetime for the start of the day</returns>
		public static DateTime GetStartOfDayUtc(this TimeZoneInfo timeZone, DateTime time)
		{
			DateTime currentTimeLocal = TimeZoneInfo.ConvertTime(time, timeZone);
			DateTime startOfDayLocal = currentTimeLocal - currentTimeLocal.TimeOfDay;
			return TimeZoneInfo.ConvertTime(startOfDayLocal, timeZone, TimeZoneInfo.Utc);
		}
	}
}
