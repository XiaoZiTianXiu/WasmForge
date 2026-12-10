// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger } from '../common/logger';
import * as request from '../common/request';
import { Slack, SlackInteractivePayload } from './slack';
import { BlockageNodeOpParams } from './roboserver';

export interface SlackDispatchContext {
	sendMessage: (msg: string, args?: any[]) => any
	botToken: string | undefined
	slackDomain: string | undefined
	logger: ContextualLogger
}

export function extractHostFromSlackPayload(payload: SlackInteractivePayload): string | undefined {
	try {
		if (payload.type === 'block_actions' && payload.actions && payload.actions[0]) {
			return JSON.parse(payload.actions[0].value).host
		}
		if (payload.type === 'view_submission' && payload.view) {
			return JSON.parse(payload.view.private_metadata).host
		}
	}
	catch { /* ignore parse errors */ }
	return undefined
}

async function _resolveSlackUserEmail(userId: string | undefined, who: string, dispatchContext: SlackDispatchContext): Promise<string | undefined> {
	if (!userId || !dispatchContext.botToken || !dispatchContext.slackDomain) {
		return undefined
	}
	try {
		const slack = new Slack({ id: '', botToken: dispatchContext.botToken, userToken: '' }, dispatchContext.slackDomain, dispatchContext.logger)
		const info = await slack.getUserInfo(userId)
		const email = (info && info.ok && info.user && info.user.profile && info.user.profile.email) || undefined
		if (!email) {
			dispatchContext.logger.warn(`No Slack profile email for ${who} (${userId}); falling back to the Slack handle as a P4 user`)
		}
		return email
	}
	catch (err: any) {
		dispatchContext.logger.warn(`Could not resolve Slack user email for ${who}: ${err}`)
		return undefined
	}
}

export async function dispatchSlackInteractivePayload(payload: SlackInteractivePayload, dispatchContext: SlackDispatchContext) {
	if (payload.type === 'block_actions') {
		return _handleSlackBlockAction(payload, dispatchContext)
	}
	if (payload.type === 'view_submission') {
		return _handleSlackViewSubmission(payload, dispatchContext)
	}
	return { statusCode: 400, message: `Unsupported payload type: ${payload.type}` }
}

async function _handleSlackBlockAction(payload: SlackInteractivePayload, dispatchContext: SlackDispatchContext) {
	const action = payload.actions && payload.actions[0]
	if (!action) {
		return { statusCode: 400, message: 'No actions in payload' }
	}

	let params: any
	try {
		params = JSON.parse(action.value)
	}
	catch {
		return { statusCode: 400, message: 'Invalid action value JSON' }
	}

	const { bot, branch, cl, edge, target, targetStream } = params
	const who = payload.user.name

	if (!bot || !branch || !cl) {
		dispatchContext.logger.warn(`_handleSlackBlockAction: missing required params — bot=${bot}, branch=${branch}, cl=${cl}`)
		return { statusCode: 400, message: 'Missing required params (bot, branch, cl)' }
	}

	const clStr = String(cl)
	dispatchContext.logger.info(`_handleSlackBlockAction: action='${action.action_id}' bot='${bot}' branch='${branch}' cl=${cl} edge='${edge ?? 'none'}' user='${who}'`)

	switch (action.action_id) {
		case 'acknowledge': {
			const result = edge
				? await dispatchContext.sendMessage('doEdgeOp', [bot, branch, edge, 'acknowledge', { who, cl: clStr }])
				: await dispatchContext.sendMessage('doNodeOp', [bot, branch, 'acknowledge', { who, cl: clStr }])
			if (result && result.statusCode !== 200) {
				dispatchContext.logger.warn(`Acknowledge failed (CL ${cl}): ${result.message}`)
			}
			return { statusCode: 200, message: '' }
		}

		case 'skip': {
			if (!edge) {
				return { statusCode: 400, message: 'skip requires edge param' }
			}
			if (!payload.trigger_id) {
				return { statusCode: 400, message: 'Missing trigger_id for modal' }
			}
			return _openSkipReasonModal(payload.trigger_id, params, dispatchContext)
		}

		case 'stompchanges': {
			if (!target) {
				return { statusCode: 400, message: 'stompchanges requires target param' }
			}
			if (!payload.trigger_id) {
				return { statusCode: 400, message: 'Missing trigger_id for modal' }
			}
			return _openStompConfirmModal(payload.trigger_id, params, dispatchContext, payload.channel?.id, payload.message?.thread_ts)
		}

		case 'unlockchanges': {
			if (!target) {
				return { statusCode: 400, message: 'unlockchanges requires target param' }
			}
			const result = await dispatchContext.sendMessage('doNodeOp', [bot, branch, 'unlockchanges', { who, cl: clStr, target }])
			if (result && result.statusCode !== 200) {
				dispatchContext.logger.warn(`Unlock failed (CL ${cl} → ${target}): ${result.message}`)
			}
			return { statusCode: 200, message: '' }
		}

		case 'approve': {
			if (!target) {
				return { statusCode: 400, message: 'approve requires target param' }
			}
			if (!payload.trigger_id) {
				return { statusCode: 400, message: 'Missing trigger_id for modal' }
			}
			return _openApproveFlow(payload.trigger_id, params, dispatchContext, payload.user.id, who, payload.channel?.id, payload.message?.thread_ts)
		}

		case 'create_shelf': {
			if (!payload.trigger_id) {
				return { statusCode: 400, message: 'Missing trigger_id for modal' }
			}
			return _openCreateShelfModal(payload.trigger_id, params, who, payload.user.id, targetStream, dispatchContext, payload.response_url)
		}

		case 'shelve_and_skip': {
			if (!payload.trigger_id) {
				return { statusCode: 400, message: 'Missing trigger_id for modal' }
			}
			// Same workspace-picker modal as create_shelf, tagged so submission also skips the CL.
			return _openCreateShelfModal(payload.trigger_id, params, who, payload.user.id, targetStream, dispatchContext, payload.response_url, true)
		}

		default:
			return { statusCode: 400, message: `Unknown action_id: ${action.action_id}` }
	}
}

async function _handleSlackViewSubmission(payload: SlackInteractivePayload, dispatchContext: SlackDispatchContext) {
	const view = payload.view
	if (!view) {
		return { statusCode: 400, message: 'No view in submission payload' }
	}

	dispatchContext.logger.info(`_handleSlackViewSubmission: callback_id='${view.callback_id}' user='${payload.user?.name ?? 'unknown'}'`)
	switch (view.callback_id) {
		case 'skip_reason_modal':     return _handleSkipReasonSubmit(payload, view, dispatchContext)
		case 'stomp_confirm_modal':   return _handleStompConfirmSubmit(payload, view, dispatchContext)
		case 'approve_confirm_modal': return _handleApproveConfirmSubmit(payload, view, dispatchContext)
		default:                      return _handleCreateShelfSubmit(payload, view, dispatchContext)
	}
}

async function _handleCreateShelfSubmit(payload: SlackInteractivePayload, view: NonNullable<SlackInteractivePayload['view']>, dispatchContext: SlackDispatchContext) {
	let params: any
	try {
		params = JSON.parse(view.private_metadata)
	}
	catch {
		return { statusCode: 400, message: 'Invalid private_metadata JSON' }
	}

	const { bot, branch, cl, target, edge, skipAfterShelf, whoEmail } = params
	const who = payload.user.name

	const values = view.state.values
	let workspace: string | undefined
	for (const blockId in values) {
		for (const actionId in values[blockId]) {
			const selected = values[blockId][actionId].selected_option
			if (selected) {
				workspace = selected.value
				break
			}
		}
		if (workspace) break
	}

	if (!workspace) {
		return {
			statusCode: 200,
			message: JSON.stringify({ response_action: 'errors', errors: { workspace_block: 'Please select a workspace' } }),
			headers: [['Content-Type', 'application/json']]
		}
	}

	// For Shelve & Skip there is no acknowledge checkbox; skipping unblocks the edge anyway.
	const acknowledgeSelected = !skipAfterShelf && (((values['acknowledge_block'] as any)?.['acknowledge_checkbox']?.selected_options as any[] | undefined)
		?.some((o: any) => o.value === 'acknowledge') ?? false)

	const opQuery: any = { who, whoEmail, cl: String(cl), target, workspace }
	if (skipAfterShelf) {
		opQuery.skipAfterShelf = 'true'
	}

	const result = await dispatchContext.sendMessage('doNodeOp', [bot, branch, 'create_shelf', opQuery])
	if (result && result.statusCode === 200) {
		if (acknowledgeSelected) {
			// Mirror the web UI: acknowledge via edge op when an edge is present
			if (edge) {
				await dispatchContext.sendMessage('doEdgeOp', [bot, branch, edge, 'acknowledge', { who, cl: String(cl) }])
			} else {
				await dispatchContext.sendMessage('doNodeOp', [bot, branch, 'acknowledge', { who, cl: String(cl) }])
			}
		}
		return { statusCode: 200, message: JSON.stringify({ response_action: 'clear' }), headers: [['Content-Type', 'application/json']] }
	}
	const errorLabel = skipAfterShelf ? 'Error performing Shelve & Skip' : 'Error creating shelf'
	return { statusCode: 200, message: JSON.stringify({ response_action: 'errors', errors: { workspace_block: result.message || errorLabel } }), headers: [['Content-Type', 'application/json']] }
}

async function _handleSkipReasonSubmit(payload: SlackInteractivePayload, view: NonNullable<SlackInteractivePayload['view']>, dispatchContext: SlackDispatchContext) {
	let params: any
	try {
		params = JSON.parse(view.private_metadata)
	}
	catch {
		return { statusCode: 400, message: 'Invalid private_metadata JSON' }
	}

	const { bot, branch, cl, edge } = params
	const who = payload.user.name

	const values = view.state.values
	let selectedReason: string | undefined
	for (const blockId in values) {
		for (const actionId in values[blockId]) {
			const sel = values[blockId][actionId].selected_option
			if (sel) { selectedReason = sel.value; break }
		}
		if (selectedReason) break
	}

	if (!selectedReason) {
		return {
			statusCode: 200,
			message: JSON.stringify({ response_action: 'errors', errors: { reason_block: 'Please select a reason' } }),
			headers: [['Content-Type', 'application/json']]
		}
	}

	const reasonText = selectedReason === 'notrelevant'
		? 'Work is not relevant to other branches'
		: 'User will redo work in the merge target'

	const result = await dispatchContext.sendMessage('doEdgeOp', [bot, branch, edge, 'set_last_cl', {
		who, cl: String(cl), reason: reasonText, skipReasonCode: selectedReason, unblock: 'true', isSkip: 'true'
	}])

	if (result && result.statusCode === 200) {
		return { statusCode: 200, message: JSON.stringify({ response_action: 'clear' }), headers: [['Content-Type', 'application/json']] }
	}
	return { statusCode: 200, message: JSON.stringify({ response_action: 'errors', errors: { reason_block: result?.message || 'Error performing skip' } }), headers: [['Content-Type', 'application/json']] }
}

async function _handleStompConfirmSubmit(payload: SlackInteractivePayload, view: NonNullable<SlackInteractivePayload['view']>, dispatchContext: SlackDispatchContext) {
	let params: any
	try {
		params = JSON.parse(view.private_metadata)
	}
	catch {
		return { statusCode: 400, message: 'Invalid private_metadata JSON' }
	}

	const { bot, branch, cl, target, channelId, threadTs } = params
	const who = payload.user.name
	const userId = payload.user.id

	// Stomping a large changelist does a full verify (p4 resolve + per-file
	// metadata lookups) which can exceed Slack's 3-second view_submission ACK
	// deadline. Dispatch the op in the background and ACK the modal immediately;
	// surface the outcome via chat.postEphemeral so only the clicker sees it,
	// pinned to the exact thread where the button was clicked.
	const postFollowup = (text: string) => {
		if (!channelId || !dispatchContext.botToken || !dispatchContext.slackDomain) return
		const slack = new Slack({ id: channelId, botToken: dispatchContext.botToken, userToken: '' }, dispatchContext.slackDomain, dispatchContext.logger)
		const args: any = { channel: channelId, user: userId, text }
		if (threadTs) args.thread_ts = threadTs
		slack.post('chat.postEphemeral', args, true).catch((err: any) => dispatchContext.logger.warn(`Stomp follow-up post failed: ${err}`))
	}

	postFollowup(`Verifying stomp of CL ${cl} → ${target}...`)

	;(async () => {
		const whoEmail = await _resolveSlackUserEmail(userId, who, dispatchContext)
		const query: any = { who, whoEmail, cl: String(cl), target }

		const result = await dispatchContext.sendMessage('doNodeOp', [bot, branch, 'stompchanges', query])
		if (result && result.statusCode === 200) {
			let msg = `:white_check_mark: Stomp of CL ${cl} → ${target} validated and queued for merge.`
			if (result.partialMessage) {
				msg += `\n:warning: ${result.partialMessage}`
			}
			postFollowup(msg)
		}
		else {
			postFollowup(`:x: Stomp of CL ${cl} → ${target} failed: ${result?.message || 'unknown error'}`)
		}
	})()
		.catch((err: any) => {
			dispatchContext.logger.error(`Stomp dispatch error for CL ${cl} → ${target}: ${err}`)
			postFollowup(`:x: Stomp of CL ${cl} → ${target} errored: ${err?.toString?.() || err}`)
		})

	return { statusCode: 200, message: JSON.stringify({ response_action: 'clear' }), headers: [['Content-Type', 'application/json']] }
}

async function _handleApproveConfirmSubmit(payload: SlackInteractivePayload, view: NonNullable<SlackInteractivePayload['view']>, dispatchContext: SlackDispatchContext) {
	let params: any
	try {
		params = JSON.parse(view.private_metadata)
	}
	catch {
		return { statusCode: 400, message: 'Invalid private_metadata JSON' }
	}

	const { bot, branch, cl, target, channelId, threadTs } = params
	const who = payload.user.name
	const userId = payload.user.id

	// Approving queues a reconsider that commits on the next tick. The success "approved by"
	// message is posted to the whole thread by the server (approveAndSubmit), which covers
	// both the Slack and web paths identically. Here we only tell the clicker ephemerally
	// if their approve was refused.
	const postEphemeral = (text: string) => {
		if (!channelId || !dispatchContext.botToken || !dispatchContext.slackDomain) return
		const slack = new Slack({ id: channelId, botToken: dispatchContext.botToken, userToken: '' }, dispatchContext.slackDomain, dispatchContext.logger)
		const args: any = { channel: channelId, user: userId, text }
		if (threadTs) args.thread_ts = threadTs
		slack.post('chat.postEphemeral', args, true).catch((err: any) => dispatchContext.logger.warn(`Approve follow-up post failed: ${err}`))
	}

	// Resolve the approver's email so the bot can map this Slack user to a P4 identity for
	// the approver check (approver filters are P4-name based; Slack handles may differ).
	// Run the resolve + dispatch in the background so the modal ACKs within Slack's 3s deadline.
	;(async () => {
		const whoEmail = await _resolveSlackUserEmail(userId, who, dispatchContext)
		const query: any = { who, whoEmail, cl: String(cl), target }

		const result = await dispatchContext.sendMessage('doNodeOp', [bot, branch, 'approve', query])
		if (!result || result.statusCode !== 200) {
			const errText = result?.message || 'unknown error'
			dispatchContext.logger.warn(`Approve failed (CL ${cl} -> ${target}): ${errText}`)
			postEphemeral(`:x: Approve of CL ${cl} -> ${target} failed: ${errText}`)
		}
	})().catch((err: any) => dispatchContext.logger.error(`Approve dispatch error for CL ${cl} -> ${target}: ${err}`))

	return { statusCode: 200, message: JSON.stringify({ response_action: 'clear' }), headers: [['Content-Type', 'application/json']] }
}

// Build the approve modal in one of its three states. private_metadata carries the op
// params + channel/thread so the submit handler can act and post its ephemeral follow-up.
function _approveModalView(kind: 'loading' | 'confirm' | 'denied' | 'unverified', meta: any, description: string) {
	const view: any = {
		type: 'modal',
		title: { type: 'plain_text', text: 'Approve & Submit' },
		private_metadata: JSON.stringify(meta)
	}
	const webApprovalButton = () => {
		if (!meta.host) return null
		const url = `${meta.host}/op/approve?bot=${encodeURIComponent(meta.bot)}&branch=${encodeURIComponent(meta.branch)}` +
			`&cl=${encodeURIComponent(String(meta.cl))}&target=${encodeURIComponent(meta.target)}`
		return { type: 'actions', elements: [
			{ type: 'button', text: { type: 'plain_text', text: 'Open approval page' }, url }
		] }
	}
	if (kind === 'confirm') {
		view.callback_id = 'approve_confirm_modal'
		view.submit = { type: 'plain_text', text: 'Approve & Submit' }
		view.close = { type: 'plain_text', text: 'Cancel' }
		view.blocks = [{ type: 'section', text: { type: 'mrkdwn',
			text: `*Approve CL ${meta.cl} and submit to ${meta.target}?*` } }]
	}
	else if (kind === 'denied') {
		// The user is genuinely not an approver (a definite decision), so no submit button and
		// no web link - the web page would decide the same way.
		view.callback_id = 'approve_denied_modal'
		view.close = { type: 'plain_text', text: 'Close' }
		const extra = description ? `\n\nAuthorized approvers: ${description}.` : ''
		view.blocks = [{ type: 'section', text: { type: 'mrkdwn',
			text: `:no_entry: You are not authorized to approve submission of CL ${meta.cl} to ${meta.target}.${extra}` } }]
	}
	else if (kind === 'unverified') {
		// Approval depends on RoboMerge tags that Slack can't see (no session). This is NOT a
		// denial - point the user at the web page, where they are signed in and can approve.
		view.callback_id = 'approve_unverified_modal'
		view.close = { type: 'plain_text', text: 'Close' }
		view.blocks = [{ type: 'section', text: { type: 'mrkdwn',
			text: `Your approval permissions can't be determined from Slack. If you are an approver` +
				(description ? ` (${description})` : '') +
				`, open the approval page to sign in and approve CL ${meta.cl} to ${meta.target}.` } }]
		const btn = webApprovalButton()
		if (btn) {
			view.blocks.push(btn)
		}
	}
	else { // loading
		view.callback_id = 'approve_loading_modal'
		view.close = { type: 'plain_text', text: 'Close' }
		view.blocks = [{ type: 'section', text: { type: 'mrkdwn',
			text: `Checking your approval permissions for CL ${meta.cl} to ${meta.target}...` } }]
	}
	return view
}

// Approve button -> open a loading modal immediately (only this must beat Slack's ~3s
// trigger window), then evaluate the approver and update the open modal in place: a
// confirm view if authorized, a refusal if not. Fails open to the confirm view if the
// pre-check errors - the submit-time check stays authoritative.
async function _openApproveFlow(triggerId: string, params: any, dispatchContext: SlackDispatchContext, userId: string, who: string, channelId?: string, threadTs?: string) {
	if (!dispatchContext.botToken || !dispatchContext.slackDomain) {
		return { statusCode: 500, message: 'Slack not configured for modal' }
	}
	const meta = { bot: params.bot, branch: params.branch, cl: params.cl, target: params.target, host: params.host, channelId, threadTs }
	const slack = new Slack({ id: '', botToken: dispatchContext.botToken, userToken: '' }, dispatchContext.slackDomain, dispatchContext.logger)

	const openResult = await slack.openModal(triggerId, _approveModalView('loading', meta, ''))
	if (!openResult || !openResult.ok) {
		return { statusCode: 500, message: `Failed to open modal: ${openResult?.error}` }
	}
	const viewId = openResult.view && openResult.view.id

	;(async () => {
		let evaluated = false
		let info: any = { membership: 'nonmember', description: '' }
		try {
			const whoEmail = await _resolveSlackUserEmail(userId, who, dispatchContext)
			const query: any = { who, whoEmail, target: params.target, cl: String(params.cl) }
			const result = await dispatchContext.sendMessage('doNodeOp', [params.bot, params.branch, 'approveinfo', query])
			if (result && result.statusCode === 200) {
				try { info = JSON.parse(result.message); evaluated = true } catch (e) { /* leave defaults */ }
			}
		}
		catch (err: any) {
			dispatchContext.logger.warn(`Approve pre-check failed for CL ${params.cl} -> ${params.target}: ${err}`)
		}

		// 'unknown' (tags not resolvable on Slack) -> point to the web page (not a denial).
		// 'nonmember' -> a definite "not an approver". 'member' or a hiccup (!evaluated) ->
		// confirm and let the submit-time check decide (never block a legitimate approver).
		const kind = !evaluated ? 'confirm'
			: info.membership === 'unknown' ? 'unverified'
			: info.membership === 'nonmember' ? 'denied'
			: 'confirm'
		if (viewId) {
			await slack.updateModal(viewId, _approveModalView(kind, meta, info.description || ''))
		}
		else if (channelId) {
			// views.open succeeded but returned no view id, so we can't update the loading
			// modal - it would sit on "Checking..." forever. Nudge the user to retry.
			dispatchContext.logger.warn(`Approve: views.open returned no view id for CL ${params.cl} -> ${params.target}`)
			const args: any = { channel: channelId, user: userId, text: `Could not open the approve dialog for CL ${params.cl}. Please click Approve & Submit again.` }
			if (threadTs) args.thread_ts = threadTs
			slack.post('chat.postEphemeral', args, true).catch((err: any) => dispatchContext.logger.warn(`Approve fallback ephemeral failed: ${err}`))
		}
	})().catch((err: any) => dispatchContext.logger.error(`Approve flow error for CL ${params.cl} -> ${params.target}: ${err}`))

	return { statusCode: 200, message: '' }
}

async function _openSkipReasonModal(triggerId: string, params: BlockageNodeOpParams, dispatchContext: SlackDispatchContext) {
	if (!dispatchContext.botToken || !dispatchContext.slackDomain) {
		return { statusCode: 500, message: 'Slack not configured for modal' }
	}
	const modal = {
		type: 'modal',
		callback_id: 'skip_reason_modal',
		title: { type: 'plain_text', text: 'Skip Merge' },
		submit: { type: 'plain_text', text: 'Skip' },
		close: { type: 'plain_text', text: 'Cancel' },
		private_metadata: JSON.stringify(params),
		blocks: [
			{
				type: 'section',
				text: { type: 'mrkdwn', text: `*Skip merging CL ${params.cl} to ${params.edge}?*\nThis will skip the merge and allow Robomerge to continue.` }
			},
			{
				type: 'input',
				block_id: 'reason_block',
				label: { type: 'plain_text', text: 'Reason for skipping' },
				element: {
					type: 'static_select',
					action_id: 'reason_select',
					placeholder: { type: 'plain_text', text: 'Select a reason' },
					options: [
						{ text: { type: 'plain_text', text: 'Work is not relevant to the target branch' }, value: 'notrelevant' },
						{ text: { type: 'plain_text', text: 'I will manually redo work in the merge targets' }, value: 'willredo' }
					]
				}
			}
		]
	}
	const slack = new Slack({ id: '', botToken: dispatchContext.botToken, userToken: '' }, dispatchContext.slackDomain, dispatchContext.logger)
	const result = await slack.openModal(triggerId, modal)
	return result?.ok ? { statusCode: 200, message: '' } : { statusCode: 500, message: `Failed to open modal: ${result?.error}` }
}

async function _openStompConfirmModal(triggerId: string, params: BlockageNodeOpParams, dispatchContext: SlackDispatchContext, channelId?: string, threadTs?: string) {
	if (!dispatchContext.botToken || !dispatchContext.slackDomain) {
		return { statusCode: 500, message: 'Slack not configured for modal' }
	}
	// Stash channelId and threadTs in private_metadata so the view_submission
	// handler can post an ephemeral follow-up in the same channel/thread where
	// the button was clicked via chat.postEphemeral.
	const modalParams = { ...params, channelId, threadTs }
	const modal = {
		type: 'modal',
		callback_id: 'stomp_confirm_modal',
		title: { type: 'plain_text', text: 'Stomp Changes' },
		submit: { type: 'plain_text', text: 'Confirm Stomp' },
		close: { type: 'plain_text', text: 'Cancel' },
		private_metadata: JSON.stringify(modalParams),
		blocks: [
			{
				type: 'section',
				text: {
					type: 'mrkdwn',
					text: `:warning: *Stomp changes in ${params.target} with CL ${params.cl}?*\n\nRobomerge will verify the stomp before proceeding. Non-binary file conflicts will block the stomp.`
				}
			}
		]
	}
	const slack = new Slack({ id: '', botToken: dispatchContext.botToken, userToken: '' }, dispatchContext.slackDomain, dispatchContext.logger)
	const result = await slack.openModal(triggerId, modal)
	return result?.ok ? { statusCode: 200, message: '' } : { statusCode: 500, message: `Failed to open modal: ${result?.error}` }
}

async function _openCreateShelfModal(triggerId: string, params: any, who: string, userId: string | undefined, targetStream: string | undefined, dispatchContext: SlackDispatchContext, responseUrl?: string, skipAfterShelf = false) {
	if (!dispatchContext.botToken || !dispatchContext.slackDomain) {
		return { statusCode: 500, message: 'Slack not configured for modal' }
	}

	const { cl, target } = params
	const modalTitle = skipAfterShelf ? 'Shelve & Skip' : 'Create Shelf'

	dispatchContext.logger.info(`_openCreateShelfModal: user='${who}', CL=${cl}, target='${target}', targetStream='${targetStream}', skipAfterShelf=${skipAfterShelf}`)

	const slack = new Slack(
		{ id: '', botToken: dispatchContext.botToken, userToken: '' },
		dispatchContext.slackDomain,
		dispatchContext.logger
	)

	const postEphemeral = (text: string) => {
		if (responseUrl) {
			request.post({ url: responseUrl, body: JSON.stringify({ replace_original: false, response_type: 'ephemeral', text }), contentType: 'application/json' }).catch(() => { /* best-effort */ })
		}
	}

	// The trigger_id expires a few seconds after the click, and resolving the user's P4
	// identity then listing their workspaces can take longer than that. Claim the trigger
	// with a placeholder now and fill in the picker with views.update, as the approve flow
	// does. Only this open has to beat the trigger window.
	const openResult = await slack.openModal(triggerId, _createShelfMessageView(modalTitle, `Finding your workspaces for CL ${cl}...`))
	if (!openResult || !openResult.ok) {
		const errDetail = openResult?.error ?? 'unknown error'
		const errMessages = openResult?.response_metadata?.messages
		dispatchContext.logger.error(`_openCreateShelfModal: views.open failed for user='${who}', CL=${cl}: ${errDetail}${errMessages ? ' - ' + JSON.stringify(errMessages) : ''}`)
		postEphemeral(`:x: Failed to open ${modalTitle} dialog: ${errDetail}`)
		return { statusCode: 500, message: `Failed to open modal: ${errDetail}` }
	}
	const viewId = openResult.view && openResult.view.id

	;(async () => {
		// Anything that stops the flow before the picker is ready gets shown in the modal the
		// user is already looking at.
		const showMessage = async (text: string) => {
			if (viewId) {
				await slack.updateModal(viewId, _createShelfMessageView(modalTitle, text))
			}
			else {
				postEphemeral(text)
			}
		}

		// The workspaces belong to the P4 user, not the Slack handle, so list them by email.
		const whoEmail = await _resolveSlackUserEmail(userId, who, dispatchContext)

		const workspacesResult = await dispatchContext.sendMessage('getWorkspaces', [who, '', whoEmail])
		if (workspacesResult && workspacesResult.statusCode !== 200) {
			// Most likely the email doesn't match any P4 user, so say so rather than claiming
			// the user has no workspaces.
			dispatchContext.logger.warn(`_openCreateShelfModal: getWorkspaces failed for user='${who}': ${workspacesResult.message}`)
			await showMessage(`:warning: ${workspacesResult.message}`)
			return
		}
		const allWorkspaces: Array<{client: string, Stream?: string, Access?: number | string}> = workspacesResult?.data ?? []
		dispatchContext.logger.info(`_openCreateShelfModal: getWorkspaces returned ${allWorkspaces.length} total workspaces for user='${who}'${whoEmail ? ` (${whoEmail})` : ''}`)

		// Slack option text must be ≤ 75 chars; option value must be ≤ 150 chars.
		const truncateLabel = (label: string) =>
			label.length <= 75 ? label : label.substring(0, 72) + '...'

		const makeClientOption = (ws: {client: string}) => ({
			text: { type: 'plain_text', text: truncateLabel(ws.client) },
			value: ws.client.length > 150 ? ws.client.substring(0, 150) : ws.client
		})

		// For inexact matches, always show "client (stream-local)" where stream-local is the stream
		// name with the shared depot prefix stripped — the depot is shown in the group label instead.
		const makeInexactOption = (ws: {client: string, Stream?: string}, depotPath: string) => {
			const streamLocal = ws.Stream ? ws.Stream.replace(depotPath, '') : ws.Stream ?? ''
			const label = streamLocal ? `${ws.client} (${streamLocal})` : ws.client
			return {
				text: { type: 'plain_text', text: truncateLabel(label) },
				value: ws.client.length > 150 ? ws.client.substring(0, 150) : ws.client
			}
		}

		// Sort alphabetically within each category (mirrors the web UI)
		const sorted = [...allWorkspaces].sort((a, b) => a.client.localeCompare(b.client))

		// Categorise workspaces the same way the web UI does:
		//   exact   — Stream matches targetStream exactly  (shown first, bold on web)
		//   inexact — Stream shares the same depot path    (shown second)
		//   plain   — no Stream field                      (shown when no targetStream)
		let exactOptions: ReturnType<typeof makeClientOption>[] = []
		let inexactOptions: ReturnType<typeof makeInexactOption>[] = []
		let plainOptions: ReturnType<typeof makeClientOption>[] = []
		let depotPath = ''
		// Pre-selected: the most recently used exact match
		let initialOption: ReturnType<typeof makeClientOption> | undefined
		let initialAccess = -1

		if (targetStream) {
			const depotPathMatch = targetStream.match(/(\/\/[\w\-]+\/)/)
			depotPath = depotPathMatch ? depotPathMatch[0] : ''
			for (const ws of sorted) {
				if (!ws.Stream) continue
				if (ws.Stream === targetStream) {
					// Exact match — stream shown in group label, omit it from individual options
					const option = makeClientOption(ws)
					exactOptions.push(option)
					const access = Number(ws.Access) || 0
					if (access > initialAccess && exactOptions.length <= 50) {
						initialOption = option
						initialAccess = access
					}
				} else if (depotPath && ws.Stream.startsWith(depotPath)) {
					inexactOptions.push(makeInexactOption(ws, depotPath))
				}
			}
		} else {
			for (const ws of sorted) {
				if (!ws.Stream) {
					plainOptions.push(makeClientOption(ws))
				}
			}
		}

		// Build the select element — use option_groups when there are multiple categories
		// so the grouping is visible in the dropdown (mirrors web UI radio button sections).
		const totalOptions = exactOptions.length + inexactOptions.length + plainOptions.length
		if (totalOptions === 0) {
			const whoDesc = whoEmail ? `'${who}' (${whoEmail})` : `'${who}'`
			const msg = allWorkspaces.length === 0
				? `No workspaces found for user ${whoDesc}. Please use the web UI to create a shelf.`
				: `No workspaces matching stream '${targetStream}' found for user ${whoDesc}. Please use the web UI to create a shelf.`
			dispatchContext.logger.warn(`_openCreateShelfModal: ${msg}`)
			await showMessage(`:warning: ${msg}`)
			return
		}

		// Group label for exact matches — include the stream name since individual options omit it.
		// Slack group labels are also capped at 75 chars.
		const exactGroupLabel = truncateLabel(targetStream ? `Matching workspaces (${targetStream})` : 'Matching workspaces')

		let selectElement: any
		if (exactOptions.length > 0 && inexactOptions.length > 0) {
			// Two distinct groups — use option_groups so the headers are visible
			selectElement = {
				type: 'static_select',
				action_id: 'workspace_select',
				placeholder: { type: 'plain_text', text: 'Select a workspace' },
				option_groups: [
					{ label: { type: 'plain_text', text: exactGroupLabel }, options: exactOptions.slice(0, 50) },
					{ label: { type: 'plain_text', text: truncateLabel(`Other workspaces in this depot (${depotPath})`) }, options: inexactOptions.slice(0, 50) }
				]
			}
		} else if (exactOptions.length > 0) {
			// Only exact matches — single group with stream name in header, options are client-name only
			selectElement = {
				type: 'static_select',
				action_id: 'workspace_select',
				placeholder: { type: 'plain_text', text: 'Select a workspace' },
				option_groups: [
					{ label: { type: 'plain_text', text: exactGroupLabel }, options: exactOptions.slice(0, 100) }
				]
			}
		} else {
			// Only inexact or plain workspaces — flat options list
			const flat = [...inexactOptions, ...plainOptions].slice(0, 100)
			selectElement = {
				type: 'static_select',
				action_id: 'workspace_select',
				placeholder: { type: 'plain_text', text: 'Select a workspace' },
				options: flat
			}
		}
		if (initialOption) {
			selectElement.initial_option = initialOption
		}

		// Carry the resolved email in private_metadata (Slack echoes it back untouched on submit)
		// so the submit handler can act as the same P4 user without another users.info call.
		// Tag it so the submit handler knows to also skip after shelving.
		const modalParams: any = { ...params, whoEmail }
		if (skipAfterShelf) {
			modalParams.skipAfterShelf = true
		}

		const blocks: any[] = [{
			type: 'section',
			text: {
				type: 'mrkdwn',
				text: skipAfterShelf
					? `Select workspace to create shelf for CL ${cl} → *${target}*.\nThe merge will be skipped once the shelf is created successfully.`
					: `Select workspace to create shelf for CL ${cl} → *${target}*`
			}
		}, {
			type: 'input',
			block_id: 'workspace_block',
			label: { type: 'plain_text', text: 'Workspace' },
			element: selectElement
		}]

		// The acknowledge checkbox is irrelevant for Shelve & Skip; skipping unblocks the edge anyway.
		if (!skipAfterShelf) {
			blocks.push({
				type: 'input',
				block_id: 'acknowledge_block',
				optional: true,
				label: { type: 'plain_text', text: ' ' },
				element: {
					type: 'checkboxes',
					action_id: 'acknowledge_checkbox',
					initial_options: [{
						text: { type: 'plain_text', text: 'Acknowledge conflict on successful shelf creation' },
						value: 'acknowledge'
					}],
					options: [{
						text: { type: 'plain_text', text: 'Acknowledge conflict on successful shelf creation' },
						value: 'acknowledge'
					}]
				}
			})
		}

		const modal = {
			type: 'modal',
			callback_id: 'create_shelf_modal',
			title: { type: 'plain_text', text: modalTitle },
			submit: { type: 'plain_text', text: modalTitle },
			close: { type: 'plain_text', text: 'Cancel' },
			private_metadata: JSON.stringify(modalParams),
			blocks
		}

		if (!viewId) {
			// views.open worked but gave us nothing to update, so the placeholder would sit
			// there forever. Ask the user to click again.
			dispatchContext.logger.warn(`_openCreateShelfModal: views.open returned no view id for CL ${cl}`)
			postEphemeral(`Could not show the workspace list for CL ${cl}. Please click ${modalTitle} again.`)
			return
		}

		const modalResult = await slack.updateModal(viewId, modal)
		if (modalResult && modalResult.ok) {
			dispatchContext.logger.info(`_openCreateShelfModal: workspace picker shown for user='${who}', CL=${cl}`)
			return
		}
		const errDetail = modalResult?.error ?? 'unknown error'
		const errMessages = modalResult?.response_metadata?.messages
		dispatchContext.logger.error(`_openCreateShelfModal: views.update failed for user='${who}', CL=${cl}: ${errDetail}${errMessages ? ' - ' + JSON.stringify(errMessages) : ''}`)
		postEphemeral(`:x: Failed to show the ${modalTitle} workspace list: ${errDetail}`)
	})().catch((err: any) => dispatchContext.logger.error(`_openCreateShelfModal: error preparing the workspace picker for CL ${cl}: ${err}`))

	return { statusCode: 200, message: '' }
}

// Close-only modal: the placeholder shown while the workspace list is being built, and
// anything that stops the flow before the picker can be shown.
function _createShelfMessageView(title: string, text: string) {
	return {
		type: 'modal',
		callback_id: 'create_shelf_message_modal',
		title: { type: 'plain_text', text: title },
		close: { type: 'plain_text', text: 'Close' },
		blocks: [{ type: 'section', text: { type: 'mrkdwn', text } }]
	}
}
