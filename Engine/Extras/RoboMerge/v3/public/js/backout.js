// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Drives the backout confirmation page (backout.html). Verifies a backout
// request, surfaces warnings/blocks and the original-submit redirect, then on
// confirmation asks the server to perform the backout. The CL and serverId are
// read from body data attributes set by the page template (HTML-attribute
// context, safely escaped by the server). The server never sends changelist
// contents (description / file list) -- only counts and path-free warnings.

let backoutSwarmURL = '';
// Non-blocking warning kinds from verify, sent back on execute (see renderVerification).
let backoutAcknowledge = '';

function goHome() {
    location.href = '/' + location.hash
}

function backoutConfig() {
    if (!window.BACKOUT) {
        const ds = document.body.dataset;
        window.BACKOUT = {
            cl: parseInt(ds.backoutCl, 10),
            serverId: ds.backoutServer || ''
        };
    }
    return window.BACKOUT;
}

function backoutQuery() {
    const cfg = backoutConfig();
    let q = 'cl=' + encodeURIComponent(cfg.cl);
    if (cfg.serverId) {
        q += '&serverId=' + encodeURIComponent(cfg.serverId);
    }
    return q;
}

// Render a changelist number as the standard CL menu (copy / track / open in
// Swarm). Falls back to plain text when no Swarm URL is known.
function clMenu(cl) {
    if (typeof makeClMenuButton === 'function' && backoutSwarmURL) {
        return makeClMenuButton(cl, backoutSwarmURL);
    }
    return '<span style="font-weight:bolder">' + cl + '</span>';
}

function backoutVerify() {
    backoutConfig();

    $.ajax({
        url: '/api/backout/verify?' + backoutQuery(),
        type: 'get',
        dataType: 'json',
        success: function(resp) {
            renderVerification(resp && resp.data);
        },
        error: function(xhr) {
            showFatal(friendlyErrorMessage(xhr, 'Backout verification failed.'));
        }
    });
}

// Translate a jQuery ajax error into something a user can act on. Upstream
// proxy (nginx, ALB) error pages arrive as raw HTML bodies -- never dump those
// verbatim. A 504 in particular means the request outlived the proxy read
// timeout; Robomerge keeps working on it, so the outcome is unknown, not failed.
function friendlyErrorMessage(xhr, fallback) {
    const status = xhr && xhr.status;
    const respText = (xhr && xhr.responseText) || '';
    const isHtmlResponse = /<html|<!doctype/i.test(respText);
    if (isHtmlResponse || status >= 500) {
        if (status === 504) {
            return 'Robomerge took too long to respond and the request timed out at the proxy. '
                + 'The backout may still be in progress -- check the changelist in Swarm before retrying.';
        }
        if (status === 502 || status === 503) {
            return 'Upstream proxy returned ' + status + '. Robomerge may be restarting or unreachable -- try again in a moment.';
        }
        if (status >= 500) {
            return 'Server returned ' + status + '. Try again, and report it if it keeps happening.';
        }
    }
    if (respText && !isHtmlResponse) {
        return respText;
    }
    return fallback;
}

function showFatal(message) {
    $('#loadingDiv').hide();
    $('#afterVerification').hide();
    $('#afterBackout').show();
    $('#afterBackoutText').text('Cannot backout this changelist').addClass('text-danger');
    $('#afterBackoutDetail').text(message);
    $('#returnbutton').removeClass('initiallyHidden');
}

function appendListItem(listId, text) {
    $('<li>').text(text).appendTo('#' + listId);
}

function renderVerification(v) {
    if (!v) {
        showFatal('No verification data was returned.');
        return;
    }

    backoutSwarmURL = v.swarmURL || '';

    // Execute refuses until every non-blocking warning kind is named back. This page has
    // shown them to a person by the time the confirm button appears, so it acknowledges
    // them on their behalf. Includes not-original, which is rendered as the redirect card
    // below rather than in the warning list.
    backoutAcknowledge = (v.warnings || [])
        .filter(function(w) { return w.severity === 'warning'; })
        .map(function(w) { return w.kind; })
        .filter(function(k, i, all) { return all.indexOf(k) === i; })
        .join(',');

    $('#loadingDiv').hide();
    $('#afterVerification').show();
    $('#returnbutton').removeClass('initiallyHidden');

    // CL menu in the header; author + file count as a single subtitle line. No
    // file list or other changelist details are shown.
    $('#headerCl').html(clMenu(v.cl));
    const total = (v.totalFileCount !== undefined) ? v.totalFileCount : 0;
    const fileWord = (total === 1) ? 'file' : 'files';
    // Middot separator written as a \u escape so the source stays plain ASCII
    // and it renders correctly regardless of how the page is served.
    $('#summaryLine').text('submitted by ' + (v.author || 'unknown') + '  \u00B7  ' + total + ' ' + fileWord);

    // Partition warnings by severity. The not-original case is represented by
    // the redirect card below, so it is not repeated in the warning list.
    const blocks = [], warns = [], infos = [];
    for (const w of (v.warnings || [])) {
        if (w.kind === 'not-original') continue;
        if (w.severity === 'block') blocks.push(w);
        else if (w.severity === 'warning') warns.push(w);
        else infos.push(w);
    }

    for (const w of blocks) appendListItem('blockList', w.message);
    for (const w of warns) appendListItem('warnList', w.message);
    for (const w of infos) appendListItem('infoList', w.message);

    if (blocks.length > 0) $('#blockCard').removeClass('initiallyHidden');
    if (warns.length > 0) $('#warnCard').removeClass('initiallyHidden');
    if (infos.length > 0) $('#infoCard').removeClass('initiallyHidden');

    // Redirect recommendation: not the original submit. Two lines.
    const original = v.original;
    if (original && !original.isOriginal) {
        $('#redirectCard').removeClass('initiallyHidden');
        $('#redirectMessage').html(
            'Changelist ' + clMenu(v.cl) + ' is an integration of original changelist ' + clMenu(original.originalCl) + '.'
            + '<br>We strongly recommend you backout the original instead.');
        $('#redirectButton').off('click').on('click', function() {
            let url = '/backout/' + original.originalCl;
            const serverId = backoutConfig().serverId;
            if (serverId) {
                url += '?serverId=' + encodeURIComponent(serverId);
            }
            // Restart the confirmation flow against the original CL.
            window.location.href = url;
        });
    }

    // Confirm button: disabled if anything blocks the backout, otherwise show
    // an explicit are-you-sure prompt above it.
    const $confirm = $('#confirmButton');
    if (blocks.length > 0) {
        // Blocked: there is no path forward, so remove the confirm button entirely.
        $('#confirmPrompt').empty();
        $confirm.remove();
    }
    else {
        $('#confirmPrompt').html('Are you sure you want to backout CL ' + clMenu(v.cl) + '?');
        $confirm.off('click').on('click', backoutExecute);
    }
}

function backoutExecute() {
    const $confirm = $('#confirmButton');
    $confirm.prop('disabled', true);

    $('#afterVerification').hide();
    $('#loadingDiv').show();
    $('#loadingText').text('Backing out changelist ' + backoutConfig().cl + '...');

    $.ajax({
        url: '/api/backout/execute?' + backoutQuery() +
            (backoutAcknowledge ? '&acknowledge=' + encodeURIComponent(backoutAcknowledge) : ''),
        type: 'post',
        contentType: 'application/json',
        dataType: 'json',
        success: function(resp) {
            const backoutCl = resp && resp.data && resp.data.backoutCl;
            showResult('success', backoutCl);
        },
        error: function(xhr) {
            // A proxy timeout (504) is not a failure -- Robomerge is still working
            // and may finish the backout. Report it as an unknown outcome so the
            // user checks the CL rather than blindly resubmitting.
            const timedOut = xhr && xhr.status === 504;
            showResult(timedOut ? 'timeout' : 'failed', friendlyErrorMessage(xhr, 'Backout failed.'));
        }
    });
}

// state: 'success' | 'failed' | 'timeout'. success carries the new CL number in
// detail; the others carry a message string.
function showResult(state, detail) {
    $('#loadingDiv').hide();
    $('#afterVerification').hide();
    $('#afterBackout').show();

    const $text = $('#afterBackoutText').removeClass('text-success text-danger text-warning');
    if (state === 'success') {
        $text.text('Backout submitted').addClass('text-success');
        const cl = backoutConfig().cl;
        if (detail) {
            $('#afterBackoutDetail').html('Backout of CL ' + clMenu(cl) + ' submitted as CL ' + clMenu(detail) + '.');
        }
        else {
            $('#afterBackoutDetail').html('Backout of CL ' + clMenu(cl) + ' submitted.');
        }
    }
    else if (state === 'timeout') {
        $text.text('Backout status unknown').addClass('text-warning');
        $('#afterBackoutDetail').text(detail);
    }
    else {
        $text.text('Backout failed').addClass('text-danger');
        $('#afterBackoutDetail').text(detail);
    }
    $('#returnbutton').removeClass('initiallyHidden');
}
