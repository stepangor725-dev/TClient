/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#ifndef GAME_CLIENT_COMPONENTS_CONTROLS_H
#define GAME_CLIENT_COMPONENTS_CONTROLS_H

#include <base/vmath.h>

#include <engine/client.h>
#include <engine/console.h>

#include <generated/protocol.h>

#include <game/client/component.h>
#include <game/client/components/avoid.h>
#include <game/client/components/unfreeze.h>

class CControls : public CComponent
{
public:
	float GetMinMouseDistance() const;
	float GetMaxMouseDistance() const;

	enum class EMouseInputType
	{
		ABSOLUTE,
		RELATIVE,
		AUTOMATED,
	};

	vec2 m_aMousePos[NUM_DUMMIES];
	vec2 m_aMousePosOnAction[NUM_DUMMIES];
	vec2 m_aTargetPos[NUM_DUMMIES];

	EMouseInputType m_aMouseInputType[NUM_DUMMIES];

	int m_aAmmoCount[NUM_WEAPONS];

	int64_t m_LastSendTime;
	CNetObj_PlayerInput m_aInputData[NUM_DUMMIES];
	CNetObj_PlayerInput m_aLastData[NUM_DUMMIES];
	int m_aInputDirectionLeft[NUM_DUMMIES];
	int m_aInputDirectionRight[NUM_DUMMIES];
	int m_aShowHookColl[NUM_DUMMIES];

	// TClient
	CNetObj_PlayerInput m_aFastInput[NUM_DUMMIES];
	bool m_FastInputHookAction = false;
	bool m_FastInputFireAction = false;

	CControls();
	int Sizeof() const override { return sizeof(*this); }

	void OnReset() override;
	void OnRender() override;
	void OnMessage(int MsgType, void *pRawMsg) override;
	bool OnCursorMove(float x, float y, IInput::ECursorType CursorType) override;
	void OnConsoleInit() override;
	virtual void OnPlayerDeath();

	int SnapInput(int *pData);

	// avoid
	bool Avoid(CNetObj_PlayerInput &Input);
	CAvoid m_aAvoid[NUM_DUMMIES];
	bool m_aAvoiding[NUM_DUMMIES] = {};
	CNetObj_PlayerInput m_aAvoidOutput[NUM_DUMMIES] = {}; // what avoid sent instead of the held keys
	bool m_AvoidWasOn = false;
	// laser unfreeze, changes what is sent this tick, returns whether it shoots
	bool Unfreeze(CNetObj_PlayerInput &Output);
	CUnfreeze m_Unfreeze;
	int m_aShotTick[NUM_DUMMIES] = {};
	// hold position or travel until the player takes over, true while it does
	bool AutoDrive(CNetObj_PlayerInput &Input);
	void StopAuto(const char *pNotice);
	void Notice(const char *pText);
	char m_aNotice[128] = "";
	int64_t m_NoticeEnd = 0;
	int m_AutoMode = 0;
	bool m_AutoKeysUp = false; // the keys were let go since the start
	float m_AutoAnchorX = 0.0f;
	float m_AutoBestX = 0.0f;
	int m_AutoProgressTick = 0;
	void ClampMousePos();
	void ResetInput(int Dummy);
	bool CheckNewInput();
	// fast input has to predict what avoid sends, not the held keys
	bool UsesAvoidOutput(int Dummy) const;
	void ApplyAvoidKeys(CNetObj_PlayerInput &Input, int Dummy) const;
	void ApplyAvoidTarget(CNetObj_PlayerInput &Input, int Dummy) const;

private:
	static void ConKeyInputState(IConsole::IResult *pResult, void *pUserData);
	static void ConKeyInputCounter(IConsole::IResult *pResult, void *pUserData);
	static void ConKeyInputSet(IConsole::IResult *pResult, void *pUserData);
	static void ConKeyInputNextPrevWeapon(IConsole::IResult *pResult, void *pUserData);
};
#endif
