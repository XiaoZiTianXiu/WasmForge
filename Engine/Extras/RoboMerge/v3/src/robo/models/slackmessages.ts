// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

var mongoose = require('mongoose');

/**
 * Bot schema
 */
var slackMessagesSchema = new mongoose.Schema({
  botname: { type: String, index: true },
  cl: { type: Number, index: true },
  branchName: { type: String, index: true},
  channel: { type: String, index: true },
  timestamp: { type: String },
  timestamp_forSunset: { type: Number },
  permalink: { type: String },
  message: {  },
  buttonReplyTimestamp: { type: String }
});

module.exports = mongoose.model('SlackMessages', slackMessagesSchema);
