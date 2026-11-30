// Minimal gamemode: every dialog goes through the guard.
#include <guard> // pulls <a_samp>

#define DIALOG_LOGIN       (1)
#define DIALOG_ADMIN       (2)
#define DIALOG_ADMIN_INFO  (3)

public OnGameModeInit()
{
	Guard_SetMaxAge(300000);
	return 1;
}

public OnPlayerConnect(playerid)
{
	Guard_ShowDialog(playerid, DIALOG_LOGIN, DIALOG_STYLE_INPUT, "Login", "Enter your password:", "Login", "Quit");
	return 1;
}

public OnPlayerDisconnect(playerid, reason)
{
	Guard_ResetPlayer(playerid);
	return 1;
}

public OnPlayerCommandText(playerid, cmdtext[])
{
	if (!strcmp(cmdtext, "/admin", true)) {
		Guard_ShowDialog(playerid, DIALOG_ADMIN, DIALOG_STYLE_LIST, "Admin", "1. Show info\n2. Nothing", "Select", "Cancel");
		return 1;
	}

	if (!strcmp(cmdtext, "/guardstat", true)) {
		new msg[96];
		format(msg, sizeof msg, "guard: rejects=%d pending=%d version=%d",
			Guard_GetRejects(playerid), Guard_GetPending(playerid), Guard_GetVersion());
		SendClientMessage(playerid, 0xFFFFFFFF, msg);
		return 1;
	}

	return 0;
}

public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
	if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext)) {
		return 0; // forged / stale / unknown: no handler runs
	}

	switch (dialogid) {
		case DIALOG_LOGIN: {
			if (!response) {
				Kick(playerid);
				return 1;
			}
			SendClientMessage(playerid, 0xFFFFFFFF, "Logged in.");
		}
		case DIALOG_ADMIN: {
			if (!response) {
				return 1;
			}
			if (listitem == 0) {
				Guard_Allow(playerid, DIALOG_ADMIN_INFO); // footer is otherwise unrecorded
				Guard_ShowDialog(playerid, DIALOG_ADMIN_INFO, DIALOG_STYLE_MSGBOX, "Guard",
					"Rejects counted per player, pending shows the open dialog.", "OK", "");
			}
		}
		case DIALOG_ADMIN_INFO: {
			SendClientMessage(playerid, 0xFFFFFFFF, "Info closed.");
		}
	}

	return 1;
}
