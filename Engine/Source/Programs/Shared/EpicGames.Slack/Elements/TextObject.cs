// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.Json.Serialization;

namespace EpicGames.Slack.Elements
{
	/// <summary>
	/// A text object
	/// </summary>
	public class TextObject : Element
	{
		/// <summary>
		/// Text to render
		/// </summary>
		[JsonPropertyName("text"), JsonPropertyOrder(1)]
		public string Text { get; set; }

		/// <summary>
		/// Whether to show emojis in the text
		/// </summary>
		[JsonPropertyName("emoji"), JsonPropertyOrder(2)]
		public bool? Emoji { get; set; }

		/// <summary>
		/// Constructor
		/// </summary>
		/// <param name="text"></param>
		public TextObject(string text) : this("mrkdwn", text, null)
		{
		}

		/// <summary>
		/// Constructor
		/// </summary>
		protected TextObject(string type, string text, bool? emoji) : base(type)
		{
			Text = text;
			Emoji = emoji;
		}

		/// <summary>
		/// Implicit conversion from a regular string
		/// </summary>
		public static implicit operator TextObject(string text) => new(text);
	}

	/// <summary>
	/// Plain text object
	/// </summary>
	public class PlainTextObject : TextObject
	{
		/// <summary>
		/// Constructor
		/// </summary>
		public PlainTextObject(string text, bool? emoji = null) : base("plain_text", text, emoji)
		{
		}

		/// <summary>
		/// Implicit conversion from a regular string
		/// </summary>
		public static implicit operator PlainTextObject(string text) => new(text);
	}
}
