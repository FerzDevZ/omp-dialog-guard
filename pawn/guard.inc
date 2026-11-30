/*
    guard.inc - Pawn surface for the omp-dialog-guard component.

    Records every dialog a script opens and validates the client response
    against that record, so forged, stale or unsolicited OnDialogResponse
    calls are dropped before any handler runs.

    Drop-in use:
        1. #include <guard>
        2. open dialogs with Guard_ShowDialog(...)
        3. first line of OnDialogResponse:
               if (!Guard_Accept(playerid, dialogid, response, inputtext)) return 0;

    #define GUARD_OPTIONAL before the include to turn every native into a
    no-op stock: the script loads and runs without the component installed.
*/

#if defined _INC_guard
	#endinput
#endif
#define _INC_guard

#define GUARD_VERSION 10000 // major * 10000 + minor * 100 + patch

// Only need ShowPlayerDialog and the DIALOG_STYLE tag.
#if !defined _INC_open_mp
	#if !defined OPEN_MP_NO_WRAPPER_WARNING
		#define OPEN_MP_NO_WRAPPER_WARNING
	#endif
	#include <a_samp>
#endif

#if !defined GUARD_OPTIONAL

	// Remember (playerid, dialogid) as the one open dialog. Call this, then show.
	native bool:Guard_RecordDialog(playerid, dialogid);

	// Record then show; returns false when the dialog could not be recorded.
	stock bool:Guard_ShowDialog(playerid, dialogid, DIALOG_STYLE:style, const title[], const body[], const button1[], const button2[])
	{
		if (!Guard_RecordDialog(playerid, dialogid)) {
			return false;
		}
		return ShowPlayerDialog(playerid, dialogid, style, title, body, button1, button2);
	}

	// Allow a dialog that bypasses max-age / unknown checks (e.g. a footer).
	native bool:Guard_Allow(playerid, dialogid);

	// Override guard.ini max_age_ms at runtime; false on bad input.
	native bool:Guard_SetMaxAge(ms);

	// Number of rejected responses since connect.
	native Guard_GetRejects(playerid);

	// Validate the response against the recorded dialog. false = drop it.
	native bool:Guard_Accept(playerid, dialogid, response, listitem, const inputtext[]);

	// Forget all guard state for the player (call on disconnect).
	native Guard_ResetPlayer(playerid);

	// 1 when a dialog is currently pending, else 0.
	native Guard_GetPending(playerid);

	// Component build, GUARD_VERSION format; 0 when the native fails.
	native Guard_GetVersion();

#else

	stock bool:Guard_RecordDialog(playerid, dialogid)
	{
		#pragma unused playerid, dialogid
		return true;
	}

	stock bool:Guard_ShowDialog(playerid, dialogid, DIALOG_STYLE:style, const title[], const body[], const button1[], const button2[])
	{
		#pragma unused dialogid
		return ShowPlayerDialog(playerid, dialogid, style, title, body, button1, button2);
	}

	stock bool:Guard_Allow(playerid, dialogid)
	{
		#pragma unused playerid, dialogid
		return true;
	}

	stock bool:Guard_SetMaxAge(ms)
	{
		#pragma unused ms
		return true;
	}

	stock Guard_GetRejects(playerid)
	{
		#pragma unused playerid
		return 0;
	}

	stock bool:Guard_Accept(playerid, dialogid, response, listitem, const inputtext[])
	{
		#pragma unused playerid, dialogid, response, listitem, inputtext
		return true;
	}

	stock Guard_ResetPlayer(playerid)
	{
		#pragma unused playerid
		return 1;
	}

	stock Guard_GetPending(playerid)
	{
		#pragma unused playerid
		return 0;
	}

	stock Guard_GetVersion()
	{
		return 0;
	}

#endif
