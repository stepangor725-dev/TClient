/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "controls.h"

#include <base/dbg.h>
#include <base/mem.h>
#include <base/time.h>
#include <base/vmath.h>

#include <engine/client.h>
#include <engine/shared/config.h>

#include <generated/protocol.h>

#include <game/client/components/camera.h>
#include <game/client/components/chat.h>
#include <game/client/components/bestclient-light/chat_qol.h> // bestclient-light
#include <game/client/components/menus.h>
#include <game/client/components/scoreboard.h>
#include <game/client/gameclient.h>
#include <game/collision.h>
#include <game/gamecore.h>
#include <game/mapitems.h>

#include <algorithm>
#include <array>

CControls::CControls()
{
	mem_zero(&m_aLastData, sizeof(m_aLastData));
	std::fill(std::begin(m_aMousePos), std::end(m_aMousePos), vec2(0.0f, 0.0f));
	std::fill(std::begin(m_aMousePosOnAction), std::end(m_aMousePosOnAction), vec2(0.0f, 0.0f));
	std::fill(std::begin(m_aTargetPos), std::end(m_aTargetPos), vec2(0.0f, 0.0f));
	std::fill(std::begin(m_aMouseInputType), std::end(m_aMouseInputType), EMouseInputType::ABSOLUTE);
}

void CControls::OnReset()
{
	ResetInput(0);
	ResetInput(1);

	std::fill(std::begin(m_aAmmoCount), std::end(m_aAmmoCount), 0);

	m_LastSendTime = 0;
	// never drive on after a reconnect or a new map
	g_Config.m_TcAuto = 0;
	m_AutoMode = 0;
	m_aNotice[0] = '\0';
}

void CControls::ResetInput(int Dummy)
{
	m_aLastData[Dummy].m_Direction = 0;
	// simulate releasing the fire button
	if((m_aLastData[Dummy].m_Fire & 1) != 0)
		m_aLastData[Dummy].m_Fire++;
	m_aLastData[Dummy].m_Fire &= INPUT_STATE_MASK;
	m_aLastData[Dummy].m_Jump = 0;
	m_aInputData[Dummy] = m_aLastData[Dummy];

	m_aInputDirectionLeft[Dummy] = 0;
	m_aInputDirectionRight[Dummy] = 0;
	// bestclient-light
	GameClient()->m_SnapTap.Reset(Dummy);
	// bestclient-light
}

void CControls::OnPlayerDeath()
{
	std::fill(std::begin(m_aAmmoCount), std::end(m_aAmmoCount), 0);
}

struct CInputState
{
	CControls *m_pControls;
	int *m_apVariables[NUM_DUMMIES];
};

void CControls::ConKeyInputState(IConsole::IResult *pResult, void *pUserData)
{
	CInputState *pState = (CInputState *)pUserData;

	if(pState->m_pControls->GameClient()->m_GameInfo.m_BugDDRaceInput && pState->m_pControls->GameClient()->m_Snap.m_SpecInfo.m_Active)
		return;

	*pState->m_apVariables[g_Config.m_ClDummy] = pResult->GetInteger(0);
}

void CControls::ConKeyInputCounter(IConsole::IResult *pResult, void *pUserData)
{
	CInputState *pState = (CInputState *)pUserData;

	if((pState->m_pControls->GameClient()->m_GameInfo.m_BugDDRaceInput && pState->m_pControls->GameClient()->m_Snap.m_SpecInfo.m_Active) || pState->m_pControls->GameClient()->m_Spectator.IsActive())
		return;

	int *pVariable = pState->m_apVariables[g_Config.m_ClDummy];
	const bool Pressed = pResult->GetInteger(0) != 0;
	if(((*pVariable) & 1) != Pressed)
		(*pVariable)++;
	*pVariable &= INPUT_STATE_MASK;
	if(pVariable == &pState->m_pControls->m_aInputData[g_Config.m_ClDummy].m_Fire)
		pState->m_pControls->GameClient()->m_BestClientLight.OnGoresFireInput(pResult->GetInteger(0));
	// bestclient-light
}

struct CInputSet
{
	CControls *m_pControls;
	int *m_apVariables[NUM_DUMMIES];
	int m_Value;
};

void CControls::ConKeyInputSet(IConsole::IResult *pResult, void *pUserData)
{
	CInputSet *pSet = (CInputSet *)pUserData;
	if(pResult->GetInteger(0))
	{
		*pSet->m_apVariables[g_Config.m_ClDummy] = pSet->m_Value;
	}
}

void CControls::ConKeyInputNextPrevWeapon(IConsole::IResult *pResult, void *pUserData)
{
	CInputSet *pSet = (CInputSet *)pUserData;
	ConKeyInputCounter(pResult, pSet);
	pSet->m_pControls->m_aInputData[g_Config.m_ClDummy].m_WantedWeapon = 0;
}

void CControls::OnConsoleInit()
{
	// game commands
	{
		static CInputState s_State = {this, {&m_aInputDirectionLeft[0], &m_aInputDirectionLeft[1]}};
		Console()->Register("+left", "", CFGFLAG_CLIENT, ConKeyInputState, &s_State, "Move left");
	}
	{
		static CInputState s_State = {this, {&m_aInputDirectionRight[0], &m_aInputDirectionRight[1]}};
		Console()->Register("+right", "", CFGFLAG_CLIENT, ConKeyInputState, &s_State, "Move right");
	}
	{
		static CInputState s_State = {this, {&m_aInputData[0].m_Jump, &m_aInputData[1].m_Jump}};
		Console()->Register("+jump", "", CFGFLAG_CLIENT, ConKeyInputState, &s_State, "Jump");
	}
	{
		static CInputState s_State = {this, {&m_aInputData[0].m_Hook, &m_aInputData[1].m_Hook}};
		Console()->Register("+hook", "", CFGFLAG_CLIENT, ConKeyInputState, &s_State, "Hook");
	}
	{
		static CInputState s_State = {this, {&m_aInputData[0].m_Fire, &m_aInputData[1].m_Fire}};
		Console()->Register("+fire", "", CFGFLAG_CLIENT, ConKeyInputCounter, &s_State, "Fire");
	}
	{
		static CInputState s_State = {this, {&m_aShowHookColl[0], &m_aShowHookColl[1]}};
		Console()->Register("+showhookcoll", "", CFGFLAG_CLIENT, ConKeyInputState, &s_State, "Show Hook Collision");
	}

	{
		static CInputSet s_Set = {this, {&m_aInputData[0].m_WantedWeapon, &m_aInputData[1].m_WantedWeapon}, 1};
		Console()->Register("+weapon1", "", CFGFLAG_CLIENT, ConKeyInputSet, &s_Set, "Switch to hammer");
	}
	{
		static CInputSet s_Set = {this, {&m_aInputData[0].m_WantedWeapon, &m_aInputData[1].m_WantedWeapon}, 2};
		Console()->Register("+weapon2", "", CFGFLAG_CLIENT, ConKeyInputSet, &s_Set, "Switch to gun");
	}
	{
		static CInputSet s_Set = {this, {&m_aInputData[0].m_WantedWeapon, &m_aInputData[1].m_WantedWeapon}, 3};
		Console()->Register("+weapon3", "", CFGFLAG_CLIENT, ConKeyInputSet, &s_Set, "Switch to shotgun");
	}
	{
		static CInputSet s_Set = {this, {&m_aInputData[0].m_WantedWeapon, &m_aInputData[1].m_WantedWeapon}, 4};
		Console()->Register("+weapon4", "", CFGFLAG_CLIENT, ConKeyInputSet, &s_Set, "Switch to grenade");
	}
	{
		static CInputSet s_Set = {this, {&m_aInputData[0].m_WantedWeapon, &m_aInputData[1].m_WantedWeapon}, 5};
		Console()->Register("+weapon5", "", CFGFLAG_CLIENT, ConKeyInputSet, &s_Set, "Switch to laser");
	}

	{
		static CInputSet s_Set = {this, {&m_aInputData[0].m_NextWeapon, &m_aInputData[1].m_NextWeapon}, 0};
		Console()->Register("+nextweapon", "", CFGFLAG_CLIENT, ConKeyInputNextPrevWeapon, &s_Set, "Switch to next weapon");
	}
	{
		static CInputSet s_Set = {this, {&m_aInputData[0].m_PrevWeapon, &m_aInputData[1].m_PrevWeapon}, 0};
		Console()->Register("+prevweapon", "", CFGFLAG_CLIENT, ConKeyInputNextPrevWeapon, &s_Set, "Switch to previous weapon");
	}
}

void CControls::OnMessage(int Msg, void *pRawMsg)
{
	if(Msg == NETMSGTYPE_SV_WEAPONPICKUP)
	{
		CNetMsg_Sv_WeaponPickup *pMsg = (CNetMsg_Sv_WeaponPickup *)pRawMsg;
		if(g_Config.m_ClAutoswitchWeapons)
			m_aInputData[g_Config.m_ClDummy].m_WantedWeapon = pMsg->m_Weapon + 1;
		// We don't really know ammo count, until we'll switch to that weapon, but any non-zero count will suffice here
		m_aAmmoCount[std::max(0, pMsg->m_Weapon % NUM_WEAPONS)] = 10;
	}
}

// replaces direction, jump and hook if the current ones lead into a bad tile
bool CControls::Avoid(CNetObj_PlayerInput &Input)
{
	CAvoid &Avoider = m_aAvoid[g_Config.m_ClDummy];
	if(!GameClient()->m_Snap.m_pLocalCharacter || GameClient()->m_Snap.m_SpecInfo.m_Active)
	{
		Avoider.Reset();
		return false;
	}

	std::array<vec2, MAX_CLIENTS> aTees;
	int NumTees = 0;
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(i != GameClient()->m_Snap.m_LocalClientId && GameClient()->m_Snap.m_aCharacters[i].m_Active)
			aTees[NumTees++] = GameClient()->m_aClients[i].m_Predicted.m_Pos;
	}

	CAvoid::SEnv Env;
	// not m_PredictedChar: with fast input that one already ran ahead with the raw input
	Env.m_pChar = &GameClient()->m_aClients[GameClient()->m_Snap.m_LocalClientId].m_RegularPredicted;
	Env.m_pCollision = Collision();
	Env.m_pTeams = &GameClient()->m_Teams;
	Env.m_pSwitchers = &GameClient()->m_PredictedWorld.m_Core.m_vSwitchers;
	Env.m_Tick = Client()->PredGameTick(g_Config.m_ClDummy);
	// look further on a high ping: half the ping, in 20 ms ticks
	if(g_Config.m_TcAvoidPing && GameClient()->m_Snap.m_pLocalInfo)
		Env.m_ExtraTicks = std::clamp(GameClient()->m_Snap.m_pLocalInfo->m_Latency / 40, 0, 15);
	Env.m_pTees = aTees.data();
	Env.m_NumTees = NumTees;
	return Avoider.Run(Env, Input);
}

void CControls::Notice(const char *pText)
{
	str_copy(m_aNotice, pText);
	m_NoticeEnd = time_get() + time_freq() * 3;
	GameClient()->m_Chat.Echo(pText);
}

void CControls::StopAuto(const char *pNotice)
{
	g_Config.m_TcAuto = 0;
	m_AutoMode = 0;
	Notice(pNotice);
}

bool CControls::AutoDrive(CNetObj_PlayerInput &Input)
{
	const int Dummy = g_Config.m_ClDummy;
	if(!GameClient()->m_Snap.m_pLocalCharacter || GameClient()->m_Snap.m_SpecInfo.m_Active)
		return false;
	const CCharacterCore &Char = GameClient()->m_aClients[GameClient()->m_Snap.m_LocalClientId].m_RegularPredicted;
	const int Now = Client()->PredGameTick(Dummy);

	if(m_AutoMode != g_Config.m_TcAuto)
	{
		m_AutoMode = g_Config.m_TcAuto;
		m_AutoKeysUp = false;
		m_AutoAnchorX = m_AutoBestX = Char.m_Pos.x;
		m_AutoProgressTick = Now;
		Notice(m_AutoMode == 1 ? "Держу позицию. Нажми любую кнопку, чтобы взять управление" : "Веду сам. Нажми любую кнопку, чтобы взять управление");
	}
	if(GameClient()->m_aClients[GameClient()->m_Snap.m_LocalClientId].m_FreezeEnd != 0)
	{
		StopAuto("Заморозило. Управление твоё");
		return false;
	}

	const bool Pressing = m_aInputData[Dummy].m_Direction || m_aInputData[Dummy].m_Jump || m_aInputData[Dummy].m_Hook;
	if(!Pressing)
		m_AutoKeysUp = true;
	else if(m_AutoKeysUp)
	{
		StopAuto("Управление твоё");
		return false;
	}

	Input.m_Hook = 0;
	Input.m_Jump = 0;
	if(m_AutoMode == 1)
	{
		const float Off = Char.m_Pos.x - m_AutoAnchorX;
		Input.m_Direction = Off > 24.0f ? -1 : (Off < -24.0f ? 1 : 0);
		return true;
	}

	Input.m_Direction = m_AutoMode == 2 ? -1 : 1;
	if((Char.m_Pos.x - m_AutoBestX) * Input.m_Direction > 32.0f)
	{
		m_AutoBestX = Char.m_Pos.x;
		m_AutoProgressTick = Now;
	}
	else if(Now - m_AutoProgressTick > 4 * Client()->GameTickSpeed())
	{
		StopAuto("Дальше не пройти. Бери управление");
		return false;
	}
	// jump over what is in the way
	const float Ahead = Char.m_Pos.x + Input.m_Direction * 30.0f;
	if(Collision()->CheckPoint(Ahead, Char.m_Pos.y) || Collision()->CheckPoint(Ahead, Char.m_Pos.y + 12.0f))
		Input.m_Jump = (Now / 10) % 2;
	return true;
}

bool CControls::Unfreeze(CNetObj_PlayerInput &Output)
{
	const int Dummy = g_Config.m_ClDummy;
	// not while the player holds fire himself
	if(!GameClient()->m_Snap.m_pLocalCharacter || GameClient()->m_Snap.m_SpecInfo.m_Active || (m_aInputData[Dummy].m_Fire & 1))
		return false;

	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	const CCharacterCore &Char = GameClient()->m_aClients[LocalId].m_RegularPredicted;
	if(!Char.m_aWeapons[WEAPON_LASER].m_Got)
		return false;

	const int Now = Client()->PredGameTick(Dummy);
	const int Reload = (int)(Char.m_Tuning.m_LaserFireDelay * Client()->GameTickSpeed() / 1000.0f) + 1;
	if(Now >= m_aShotTick[Dummy] && Now - m_aShotTick[Dummy] < Reload)
		return false;

	std::array<CUnfreeze::STee, MAX_CLIENTS> aTees;
	int NumTees = 0;
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(i == LocalId || !GameClient()->m_Snap.m_aCharacters[i].m_Active || GameClient()->IsOtherTeam(i))
			continue;
		const bool Frozen = GameClient()->m_aClients[i].m_FreezeEnd != 0;
		aTees[NumTees++] = {GameClient()->m_aClients[i].m_Predicted.m_Pos, Frozen && g_Config.m_TcUnfreezeOthers};
	}

	CUnfreeze::SEnv Env;
	Env.m_pChar = &Char;
	Env.m_pCollision = Collision();
	Env.m_pTeams = &GameClient()->m_Teams;
	Env.m_pSwitchers = &GameClient()->m_PredictedWorld.m_Core.m_vSwitchers;
	Env.m_pTees = aTees.data();
	Env.m_NumTees = NumTees;
	// the shot has to be out before the freeze, but only just: earlier it is
	// mostly a guess about what the player does next
	Env.m_Ahead = g_Config.m_TcUnfreezeAhead;
	// the laser is for when avoid has no way left
	if(g_Config.m_TcAvoid || g_Config.m_TcAuto)
		Env.m_ForSelf = m_aAvoid[Dummy].Doomed();

	vec2 Target;
	if(!m_Unfreeze.Aim(Env, Output, Target))
		return false;

	if(Char.m_ActiveWeapon != WEAPON_LASER)
	{
		// like pressing the weapon key, the shot follows once the laser is out
		if(g_Config.m_TcUnfreezeSwitch)
			m_aInputData[Dummy].m_WantedWeapon = Output.m_WantedWeapon = WEAPON_LASER + 1;
		return false;
	}

	// a hook thrown this tick needs the aim for itself
	if(Output.m_Hook && Char.m_HookState == HOOK_IDLE)
		return false;

	Output.m_TargetX = (int)(Target.x * 1000.0f);
	Output.m_TargetY = (int)(Target.y * 1000.0f);
	Output.m_Fire = (Output.m_Fire + 1) & INPUT_STATE_MASK;
	m_aShotTick[Dummy] = Now;
	return true;
}

int CControls::SnapInput(int *pData)
{
	// bestclient-light
	GameClient()->m_BestClientLight.UpdateGoresMode();
	// bestclient-light

	// update player state
	if(GameClient()->m_Chat.IsActive())
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags = PLAYERFLAG_CHATTING;
	else if(GameClient()->m_Menus.IsActive())
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags = PLAYERFLAG_IN_MENU;
	else
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags = PLAYERFLAG_PLAYING;

	if(GameClient()->m_Scoreboard.IsActive())
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags |= PLAYERFLAG_SCOREBOARD;

	if(Client()->ServerCapAnyPlayerFlag() && GameClient()->m_Controls.m_aShowHookColl[g_Config.m_ClDummy])
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags |= PLAYERFLAG_AIM;

	if(Client()->ServerCapAnyPlayerFlag() && GameClient()->m_Camera.CamType() == CCamera::CAMTYPE_SPEC)
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags |= PLAYERFLAG_SPEC_CAM;

	switch(m_aMouseInputType[g_Config.m_ClDummy])
	{
	case CControls::EMouseInputType::AUTOMATED:
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags |= PLAYERFLAG_INPUT_ABSOLUTE;
		break;
	case CControls::EMouseInputType::ABSOLUTE:
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags |= PLAYERFLAG_INPUT_ABSOLUTE | PLAYERFLAG_INPUT_MANUAL;
		break;
	case CControls::EMouseInputType::RELATIVE:
		m_aInputData[g_Config.m_ClDummy].m_PlayerFlags |= PLAYERFLAG_INPUT_MANUAL;
		break;
	}

	// TClient
	if(g_Config.m_TcHideChatBubbles && Client()->RconAuthed())
		for(auto &InputData : m_aInputData)
			InputData.m_PlayerFlags &= ~PLAYERFLAG_CHATTING;

	// bestclient-light
	CChatQoL::ApplySilentTyping(m_aInputData, NUM_DUMMIES, g_Config.m_BclSilentTyping != 0);
	// bestclient-light

	if(g_Config.m_TcNameplatePingCircle)
		for(auto &InputData : m_aInputData)
			InputData.m_PlayerFlags |= PLAYERFLAG_SCOREBOARD;

	bool Send = m_aLastData[g_Config.m_ClDummy].m_PlayerFlags != m_aInputData[g_Config.m_ClDummy].m_PlayerFlags;

	m_aLastData[g_Config.m_ClDummy].m_PlayerFlags = m_aInputData[g_Config.m_ClDummy].m_PlayerFlags;

	// we freeze the input if chat or menu is activated
	if(!(m_aInputData[g_Config.m_ClDummy].m_PlayerFlags & PLAYERFLAG_PLAYING))
	{
		if(!GameClient()->m_GameInfo.m_BugDDRaceInput)
			ResetInput(g_Config.m_ClDummy);

		mem_copy(pData, &m_aInputData[g_Config.m_ClDummy], sizeof(m_aInputData[0]));
		// set the target anyway though so that we can keep seeing our surroundings,
		// even if chat or menu are activated
		vec2 Pos = GameClient()->m_Controls.m_aMousePos[g_Config.m_ClDummy];
		if(g_Config.m_TcScaleMouseDistance && !GameClient()->m_Snap.m_SpecInfo.m_Active)
		{
			const int MaxDistance = g_Config.m_ClDyncam ? g_Config.m_ClDyncamMaxDistance : g_Config.m_ClMouseMaxDistance;
			if(MaxDistance > 5 && MaxDistance < 1000) // Don't scale if angle bind or reduces precision
				Pos *= 1000.0f / (float)MaxDistance;
		}
		m_aInputData[g_Config.m_ClDummy].m_TargetX = (int)Pos.x;
		m_aInputData[g_Config.m_ClDummy].m_TargetY = (int)Pos.y;

		if(!m_aInputData[g_Config.m_ClDummy].m_TargetX && !m_aInputData[g_Config.m_ClDummy].m_TargetY)
			m_aInputData[g_Config.m_ClDummy].m_TargetX = 1;

		// send once a second just to be sure
		Send = Send || time_get() > m_LastSendTime + time_freq();
	}
	else
	{
		// TClient
		vec2 Pos;
		if(g_Config.m_ClSubTickAiming && m_aMousePosOnAction[g_Config.m_ClDummy] != vec2(0.0f, 0.0f))
		{
			Pos = GameClient()->m_Controls.m_aMousePosOnAction[g_Config.m_ClDummy];
			m_aMousePosOnAction[g_Config.m_ClDummy] = vec2(0.0f, 0.0f);
		}
		else
			Pos = GameClient()->m_Controls.m_aMousePos[g_Config.m_ClDummy];

		m_FastInputHookAction = false;
		m_FastInputFireAction = false;
		// bestclient-light
		GameClient()->m_LightInput.ResetActions();
		// bestclient-light

		if(g_Config.m_TcScaleMouseDistance && !GameClient()->m_Snap.m_SpecInfo.m_Active)
		{
			const int MaxDistance = g_Config.m_ClDyncam ? g_Config.m_ClDyncamMaxDistance : g_Config.m_ClMouseMaxDistance;
			if(MaxDistance > 5 && MaxDistance < 1000) // Don't scale if angle bind or reduces precision
				Pos *= 1000.0f / (float)MaxDistance;
		}
		m_aInputData[g_Config.m_ClDummy].m_TargetX = (int)Pos.x;
		m_aInputData[g_Config.m_ClDummy].m_TargetY = (int)Pos.y;

		if(!m_aInputData[g_Config.m_ClDummy].m_TargetX && !m_aInputData[g_Config.m_ClDummy].m_TargetY)
			m_aInputData[g_Config.m_ClDummy].m_TargetX = 1;

		// set direction
		// bestclient-light
		const bool LeftPressed = m_aInputDirectionLeft[g_Config.m_ClDummy] != 0;
		const bool RightPressed = m_aInputDirectionRight[g_Config.m_ClDummy] != 0;
		m_aInputData[g_Config.m_ClDummy].m_Direction = GameClient()->m_SnapTap.ResolveMovementDirection(g_Config.m_ClDummy, LeftPressed, RightPressed, true);
		// bestclient-light

		// dummy copy moves
		if(g_Config.m_ClDummyCopyMoves)
		{
			CNetObj_PlayerInput *pDummyInput = &GameClient()->m_DummyInput;

			// Don't copy any input to dummy when spectating others
			if(!GameClient()->m_Snap.m_SpecInfo.m_Active || GameClient()->m_Snap.m_SpecInfo.m_SpectatorId < 0)
			{
				pDummyInput->m_Direction = m_aInputData[g_Config.m_ClDummy].m_Direction;
				pDummyInput->m_Hook = m_aInputData[g_Config.m_ClDummy].m_Hook;
				pDummyInput->m_Jump = m_aInputData[g_Config.m_ClDummy].m_Jump;
				pDummyInput->m_PlayerFlags = m_aInputData[g_Config.m_ClDummy].m_PlayerFlags;
				pDummyInput->m_TargetX = m_aInputData[g_Config.m_ClDummy].m_TargetX;
				pDummyInput->m_TargetY = m_aInputData[g_Config.m_ClDummy].m_TargetY;
				pDummyInput->m_WantedWeapon = m_aInputData[g_Config.m_ClDummy].m_WantedWeapon;

				if(!g_Config.m_ClDummyControl)
					pDummyInput->m_Fire += m_aInputData[g_Config.m_ClDummy].m_Fire - m_aLastData[g_Config.m_ClDummy].m_Fire;

				pDummyInput->m_NextWeapon += m_aInputData[g_Config.m_ClDummy].m_NextWeapon - m_aLastData[g_Config.m_ClDummy].m_NextWeapon;
				pDummyInput->m_PrevWeapon += m_aInputData[g_Config.m_ClDummy].m_PrevWeapon - m_aLastData[g_Config.m_ClDummy].m_PrevWeapon;
			}

			m_aInputData[!g_Config.m_ClDummy] = *pDummyInput;
		}

		if(g_Config.m_ClDummyControl)
		{
			CNetObj_PlayerInput *pDummyInput = &GameClient()->m_DummyInput;
			pDummyInput->m_Jump = g_Config.m_ClDummyJump;

			if(g_Config.m_ClDummyFire)
				pDummyInput->m_Fire = g_Config.m_ClDummyFire;
			else if((pDummyInput->m_Fire & 1) != 0)
				pDummyInput->m_Fire++;

			pDummyInput->m_Hook = g_Config.m_ClDummyHook;
			m_aInputData[!g_Config.m_ClDummy] = *pDummyInput;
		}

		// stress testing
		if(g_Config.m_DbgStress)
		{
			float t = Client()->LocalTime();
			mem_zero(&m_aInputData[g_Config.m_ClDummy], sizeof(m_aInputData[0]));

			m_aInputData[g_Config.m_ClDummy].m_Direction = ((int)t / 2) & 1;
			m_aInputData[g_Config.m_ClDummy].m_Jump = ((int)t);
			m_aInputData[g_Config.m_ClDummy].m_Fire = ((int)(t * 10));
			m_aInputData[g_Config.m_ClDummy].m_Hook = ((int)(t * 2)) & 1;
			m_aInputData[g_Config.m_ClDummy].m_WantedWeapon = ((int)t) % NUM_WEAPONS;
			m_aInputData[g_Config.m_ClDummy].m_TargetX = (int)(std::sin(t * 3) * 100.0f);
			m_aInputData[g_Config.m_ClDummy].m_TargetY = (int)(std::cos(t * 3) * 100.0f);
		}

		// check if we need to send input
		Send = Send || m_aInputData[g_Config.m_ClDummy].m_Direction != m_aLastData[g_Config.m_ClDummy].m_Direction;
		Send = Send || m_aInputData[g_Config.m_ClDummy].m_Jump != m_aLastData[g_Config.m_ClDummy].m_Jump;
		Send = Send || m_aInputData[g_Config.m_ClDummy].m_Fire != m_aLastData[g_Config.m_ClDummy].m_Fire;
		Send = Send || m_aInputData[g_Config.m_ClDummy].m_Hook != m_aLastData[g_Config.m_ClDummy].m_Hook;
		Send = Send || m_aInputData[g_Config.m_ClDummy].m_WantedWeapon != m_aLastData[g_Config.m_ClDummy].m_WantedWeapon;
		Send = Send || m_aInputData[g_Config.m_ClDummy].m_NextWeapon != m_aLastData[g_Config.m_ClDummy].m_NextWeapon;
		Send = Send || m_aInputData[g_Config.m_ClDummy].m_PrevWeapon != m_aLastData[g_Config.m_ClDummy].m_PrevWeapon;
		Send = Send || time_get() > m_LastSendTime + time_freq() / 25; // send at least 25 Hz
		Send = Send || (GameClient()->m_Snap.m_pLocalCharacter && GameClient()->m_Snap.m_pLocalCharacter->m_Weapon == WEAPON_NINJA && (m_aInputData[g_Config.m_ClDummy].m_Direction || m_aInputData[g_Config.m_ClDummy].m_Jump || m_aInputData[g_Config.m_ClDummy].m_Hook));
		// bestclient-light
		if(GameClient()->m_FastPractice.Enabled())
			Send = true;
		// bestclient-light
	}

	if((g_Config.m_TcAvoid != 0) != m_AvoidWasOn)
	{
		m_AvoidWasOn = g_Config.m_TcAvoid != 0;
		GameClient()->m_Chat.Echo(m_AvoidWasOn ? "Avoid: ON" : "Avoid: OFF");
	}

	// avoid works on a copy, so held keys stay as the player set them
	CNetObj_PlayerInput Output = m_aInputData[g_Config.m_ClDummy];
	const bool Playing = Output.m_PlayerFlags & PLAYERFLAG_PLAYING;
	const bool Auto = g_Config.m_TcAuto != 0 && Playing && AutoDrive(Output);
	if(!g_Config.m_TcAuto)
		m_AutoMode = 0;
	// driving itself needs avoid even when it is switched off
	const bool Changed = (g_Config.m_TcAvoid || Auto) && Playing && Avoid(Output);
	if(Auto && m_aAvoid[g_Config.m_ClDummy].Doomed())
		StopAuto("Не удержу! Бери управление");
	const bool Avoiding = Changed || Auto;
	const bool Shooting = g_Config.m_TcUnfreeze && (Output.m_PlayerFlags & PLAYERFLAG_PLAYING) && Unfreeze(Output);
	// the weapon switch for a shot goes out at once
	Send = Send || Shooting || Output.m_WantedWeapon != m_aLastData[g_Config.m_ClDummy].m_WantedWeapon;
	// also send the first input after avoid lets go
	Send = Send || Avoiding || m_aAvoiding[g_Config.m_ClDummy];
	m_aAvoiding[g_Config.m_ClDummy] = Avoiding;
	m_aAvoidOutput[g_Config.m_ClDummy] = Output;
	if(!g_Config.m_TcAvoid && !Auto)
		m_aAvoid[g_Config.m_ClDummy].Reset();

	// copy and return size
	m_aLastData[g_Config.m_ClDummy] = m_aInputData[g_Config.m_ClDummy];
	// the counter has to be past the shot, the next input releases the button
	if(Shooting)
		m_aInputData[g_Config.m_ClDummy].m_Fire = (m_aInputData[g_Config.m_ClDummy].m_Fire + 2) & INPUT_STATE_MASK;

	if(!Send)
		return 0;

	m_LastSendTime = time_get();
	mem_copy(pData, &Output, sizeof(Output));
	return sizeof(Output);
}

void CControls::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	if(g_Config.m_ClAutoswitchWeaponsOutOfAmmo && !GameClient()->m_GameInfo.m_UnlimitedAmmo && GameClient()->m_Snap.m_pLocalCharacter)
	{
		// Keep track of ammo count, we know weapon ammo only when we switch to that weapon, this is tracked on server and protocol does not track that
		m_aAmmoCount[std::max(0, GameClient()->m_Snap.m_pLocalCharacter->m_Weapon % NUM_WEAPONS)] = GameClient()->m_Snap.m_pLocalCharacter->m_AmmoCount;
		// Autoswitch weapon if we're out of ammo
		if(m_aInputData[g_Config.m_ClDummy].m_Fire % 2 != 0 &&
			GameClient()->m_Snap.m_pLocalCharacter->m_AmmoCount == 0 &&
			GameClient()->m_Snap.m_pLocalCharacter->m_Weapon != WEAPON_HAMMER &&
			GameClient()->m_Snap.m_pLocalCharacter->m_Weapon != WEAPON_NINJA)
		{
			int Weapon;
			for(Weapon = WEAPON_LASER; Weapon > WEAPON_GUN; Weapon--)
			{
				if(Weapon == GameClient()->m_Snap.m_pLocalCharacter->m_Weapon)
					continue;
				if(m_aAmmoCount[Weapon] > 0)
					break;
			}
			if(Weapon != GameClient()->m_Snap.m_pLocalCharacter->m_Weapon)
				m_aInputData[g_Config.m_ClDummy].m_WantedWeapon = Weapon + 1;
		}
	}

	// update target pos
	if(GameClient()->m_Snap.m_pGameInfoObj && !GameClient()->m_Snap.m_SpecInfo.m_Active)
	{
		// make sure to compensate for smooth dyncam to ensure the cursor stays still in world space if zoomed
		vec2 DyncamOffsetDelta = GameClient()->m_Camera.m_DyncamTargetCameraOffset - GameClient()->m_Camera.m_aDyncamCurrentCameraOffset[g_Config.m_ClDummy];
		float Zoom = GameClient()->m_Camera.m_Zoom;
		m_aTargetPos[g_Config.m_ClDummy] = GameClient()->m_LocalCharacterPos + m_aMousePos[g_Config.m_ClDummy] - DyncamOffsetDelta + DyncamOffsetDelta / Zoom;
	}
	else if(GameClient()->m_Snap.m_SpecInfo.m_Active && GameClient()->m_Snap.m_SpecInfo.m_UsePosition)
	{
		m_aTargetPos[g_Config.m_ClDummy] = GameClient()->m_Snap.m_SpecInfo.m_Position + m_aMousePos[g_Config.m_ClDummy];
	}
	else
	{
		m_aTargetPos[g_Config.m_ClDummy] = m_aMousePos[g_Config.m_ClDummy];
	}
}

bool CControls::OnCursorMove(float x, float y, IInput::ECursorType CursorType)
{
	if(GameClient()->IsWorldPaused())
		return false;

	if(CursorType == IInput::CURSOR_JOYSTICK && g_Config.m_InpControllerAbsolute && GameClient()->m_Snap.m_pGameInfoObj && !GameClient()->m_Snap.m_SpecInfo.m_Active)
	{
		vec2 AbsoluteDirection;
		if(Input()->GetActiveJoystick()->Absolute(&AbsoluteDirection.x, &AbsoluteDirection.y))
		{
			m_aMousePos[g_Config.m_ClDummy] = AbsoluteDirection * GetMaxMouseDistance();
			GameClient()->m_Controls.m_aMouseInputType[g_Config.m_ClDummy] = CControls::EMouseInputType::ABSOLUTE;
		}
		return true;
	}

	float Factor = 1.0f;
	if(g_Config.m_ClDyncam && g_Config.m_ClDyncamMousesens)
	{
		Factor = g_Config.m_ClDyncamMousesens / 100.0f;
	}
	else
	{
		switch(CursorType)
		{
		case IInput::CURSOR_MOUSE:
			Factor = g_Config.m_InpMousesens / 100.0f;
			break;
		case IInput::CURSOR_JOYSTICK:
			Factor = g_Config.m_InpControllerSens / 100.0f;
			break;
		default:
			dbg_assert_failed("CControls::OnCursorMove CursorType %d", (int)CursorType);
		}
	}

	if(GameClient()->m_Snap.m_SpecInfo.m_Active && GameClient()->m_Snap.m_SpecInfo.m_SpectatorId < 0)
		Factor *= GameClient()->m_Camera.m_Zoom;

	// bestclient-light
	GameClient()->m_AspectRatio.ScaleIngameCursorDelta(x, y);
	// bestclient-light
	m_aMousePos[g_Config.m_ClDummy] += vec2(x, y) * Factor;
	GameClient()->m_Controls.m_aMouseInputType[g_Config.m_ClDummy] = CControls::EMouseInputType::RELATIVE;
	ClampMousePos();
	return true;
}

void CControls::ClampMousePos()
{
	if(GameClient()->m_Snap.m_SpecInfo.m_Active && GameClient()->m_Snap.m_SpecInfo.m_SpectatorId < 0)
	{
		m_aMousePos[g_Config.m_ClDummy].x = std::clamp(m_aMousePos[g_Config.m_ClDummy].x, -201.0f * 32, (Collision()->GetWidth() + 201.0f) * 32.0f);
		m_aMousePos[g_Config.m_ClDummy].y = std::clamp(m_aMousePos[g_Config.m_ClDummy].y, -201.0f * 32, (Collision()->GetHeight() + 201.0f) * 32.0f);
	}
	else
	{
		const float MouseMin = GetMinMouseDistance();
		const float MouseMax = GetMaxMouseDistance();

		float MouseDistance = length(m_aMousePos[g_Config.m_ClDummy]);
		if(MouseDistance < 0.001f)
		{
			m_aMousePos[g_Config.m_ClDummy].x = 0.001f;
			m_aMousePos[g_Config.m_ClDummy].y = 0;
			MouseDistance = 0.001f;
		}
		if(MouseDistance < MouseMin)
			m_aMousePos[g_Config.m_ClDummy] = normalize_pre_length(m_aMousePos[g_Config.m_ClDummy], MouseDistance) * MouseMin;
		MouseDistance = length(m_aMousePos[g_Config.m_ClDummy]);
		if(MouseDistance > MouseMax)
			m_aMousePos[g_Config.m_ClDummy] = normalize_pre_length(m_aMousePos[g_Config.m_ClDummy], MouseDistance) * MouseMax;

		if(g_Config.m_TcLimitMouseToScreen)
		{
			float Width, Height;
			Graphics()->CalcScreenParams(Graphics()->ScreenAspect(), 1.0f, &Width, &Height);
			Height /= 2.0f;
			Width /= 2.0f;
			if(g_Config.m_TcLimitMouseToScreen == 2)
				Width = Height;
			m_aMousePos[g_Config.m_ClDummy].y = std::clamp(m_aMousePos[g_Config.m_ClDummy].y, -Height, Height);
			m_aMousePos[g_Config.m_ClDummy].x = std::clamp(m_aMousePos[g_Config.m_ClDummy].x, -Width, Width);
		}
	}
}

float CControls::GetMinMouseDistance() const
{
	return g_Config.m_ClDyncam ? g_Config.m_ClDyncamMinDistance : g_Config.m_ClMouseMinDistance;
}

float CControls::GetMaxMouseDistance() const
{
	float CameraMaxDistance = 200.0f;
	float FollowFactor = (g_Config.m_ClDyncam ? g_Config.m_ClDyncamFollowFactor : g_Config.m_ClMouseFollowfactor) / 100.0f;
	float DeadZone = g_Config.m_ClDyncam ? g_Config.m_ClDyncamDeadzone : g_Config.m_ClMouseDeadzone;
	float MaxDistance = g_Config.m_ClDyncam ? g_Config.m_ClDyncamMaxDistance : g_Config.m_ClMouseMaxDistance;
	return std::min(FollowFactor != 0.0f ? CameraMaxDistance / FollowFactor + DeadZone : MaxDistance, MaxDistance);
}

bool CControls::UsesAvoidOutput(int Dummy) const
{
	return (g_Config.m_TcAvoid || g_Config.m_TcAuto) && Dummy == g_Config.m_ClDummy && m_aAvoiding[Dummy] &&
	       (m_aInputData[Dummy].m_PlayerFlags & PLAYERFLAG_PLAYING);
}

void CControls::ApplyAvoidKeys(CNetObj_PlayerInput &Input, int Dummy) const
{
	if(!UsesAvoidOutput(Dummy))
		return;
	Input.m_Direction = m_aAvoidOutput[Dummy].m_Direction;
	Input.m_Jump = m_aAvoidOutput[Dummy].m_Jump;
	Input.m_Hook = m_aAvoidOutput[Dummy].m_Hook;
}

void CControls::ApplyAvoidTarget(CNetObj_PlayerInput &Input, int Dummy) const
{
	if(!UsesAvoidOutput(Dummy))
		return;
	Input.m_TargetX = m_aAvoidOutput[Dummy].m_TargetX;
	Input.m_TargetY = m_aAvoidOutput[Dummy].m_TargetY;
}

bool CControls::CheckNewInput()
{
	// bestclient-light
	if(g_Config.m_BclInputs == BC_INPUTS_SAIKO && g_Config.m_BclSaikoInputAmount > 0)
	{
		CNetObj_PlayerInput TestInput = m_aInputData[g_Config.m_ClDummy];
		const bool LeftPressed = m_aInputDirectionLeft[g_Config.m_ClDummy] != 0;
		const bool RightPressed = m_aInputDirectionRight[g_Config.m_ClDummy] != 0;
		TestInput.m_Direction = GameClient()->m_SnapTap.ResolveMovementDirection(g_Config.m_ClDummy, LeftPressed, RightPressed, false);
		ApplyAvoidKeys(TestInput, g_Config.m_ClDummy);

		bool NewInput = false;
		if(m_aFastInput[g_Config.m_ClDummy].m_Direction != TestInput.m_Direction)
			NewInput = true;
		if(m_aFastInput[g_Config.m_ClDummy].m_Hook != TestInput.m_Hook)
			NewInput = true;
		if(m_aFastInput[g_Config.m_ClDummy].m_Fire != TestInput.m_Fire)
			NewInput = true;
		if(m_aFastInput[g_Config.m_ClDummy].m_Jump != TestInput.m_Jump)
			NewInput = true;
		if(m_aFastInput[g_Config.m_ClDummy].m_NextWeapon != TestInput.m_NextWeapon)
			NewInput = true;
		if(m_aFastInput[g_Config.m_ClDummy].m_PrevWeapon != TestInput.m_PrevWeapon)
			NewInput = true;
		if(m_aFastInput[g_Config.m_ClDummy].m_WantedWeapon != TestInput.m_WantedWeapon)
			NewInput = true;

		if(g_Config.m_ClSubTickAiming)
		{
			TestInput.m_TargetX = (int)m_aMousePos[g_Config.m_ClDummy].x;
			TestInput.m_TargetY = (int)m_aMousePos[g_Config.m_ClDummy].y;
		}

		ApplyAvoidTarget(TestInput, g_Config.m_ClDummy);
		m_aFastInput[g_Config.m_ClDummy] = TestInput;
		return NewInput;
	}
	// bestclient-light

	bool NewInput[2] = {};
	for(int Dummy = 0; Dummy < NUM_DUMMIES; Dummy++)
	{
		CNetObj_PlayerInput TestInput = m_aInputData[Dummy];
		if(Dummy == g_Config.m_ClDummy)
		{
			// bestclient-light
			const bool LeftPressed = m_aInputDirectionLeft[Dummy] != 0;
			const bool RightPressed = m_aInputDirectionRight[Dummy] != 0;
			TestInput.m_Direction = GameClient()->m_SnapTap.ResolveMovementDirection(Dummy, LeftPressed, RightPressed, false);
			// bestclient-light
		}
		ApplyAvoidKeys(TestInput, Dummy);

		if(m_aFastInput[Dummy].m_Direction != TestInput.m_Direction)
			NewInput[Dummy] = true;
		if(m_aFastInput[Dummy].m_Hook != TestInput.m_Hook)
			NewInput[Dummy] = true;
		if(m_aFastInput[Dummy].m_Fire != TestInput.m_Fire)
			NewInput[Dummy] = true;
		if(m_aFastInput[Dummy].m_Jump != TestInput.m_Jump)
			NewInput[Dummy] = true;
		if(m_aFastInput[Dummy].m_NextWeapon != TestInput.m_NextWeapon)
			NewInput[Dummy] = true;
		if(m_aFastInput[Dummy].m_PrevWeapon != TestInput.m_PrevWeapon)
			NewInput[Dummy] = true;
		if(m_aFastInput[Dummy].m_WantedWeapon != TestInput.m_WantedWeapon)
			NewInput[Dummy] = true;

		// When sub tick aiming is disabled on the first tick of a hook it's viable to update the fast input
		// prediction on every mouse movement before the hook+direction input is sent and finalized.
		const bool RefreshHookAim = g_Config.m_TcFastInputRepredictHook && !g_Config.m_ClSubTickAiming &&
					    Dummy == g_Config.m_ClDummy && TestInput.m_Hook && !m_aLastData[Dummy].m_Hook;
		bool SetMousePos = RefreshHookAim;
		// We need to be careful about how we manage the mouse position to avoid mispredicted hooks and fires
		// on the first tick that they activate before we know what mouse position we actually sent to the server
		if(Dummy == g_Config.m_ClDummy)
		{
			if(m_aFastInput[Dummy].m_Hook == 0 && TestInput.m_Hook == 1)
			{
				m_FastInputHookAction = true;
				SetMousePos = true;
			}
			if(m_aFastInput[Dummy].m_Fire != TestInput.m_Fire && TestInput.m_Fire % 2 == 1)
			{
				m_FastInputFireAction = true;
				SetMousePos = true;
			}
			if(!m_FastInputHookAction && !m_FastInputFireAction)
			{
				SetMousePos = true;
			}
		}

		if(SetMousePos)
		{
			TestInput.m_TargetX = (int)m_aMousePos[Dummy].x;
			TestInput.m_TargetY = (int)m_aMousePos[Dummy].y;
			if(RefreshHookAim && (TestInput.m_TargetX != m_aFastInput[Dummy].m_TargetX || TestInput.m_TargetY != m_aFastInput[Dummy].m_TargetY))
				NewInput[Dummy] = true;
		}
		else
		{
			TestInput.m_TargetX = m_aFastInput[Dummy].m_TargetX;
			TestInput.m_TargetY = m_aFastInput[Dummy].m_TargetY;
		}

		ApplyAvoidTarget(TestInput, Dummy);
		m_aFastInput[Dummy] = TestInput;
	}

	return NewInput[0] || NewInput[1];
}
