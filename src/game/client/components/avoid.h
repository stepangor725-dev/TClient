#ifndef GAME_CLIENT_COMPONENTS_AVOID_H
#define GAME_CLIENT_COMPONENTS_AVOID_H

#include <base/vmath.h>

#include <generated/protocol.h>

#include <game/gamecore.h>

#include <array>

// Keeps the own tee out of freeze and death tiles. It only steps in when,
// after a little more of the player's input, nothing could save the tee anymore.
// Only depends on the physics code, so it can be simulated outside the client.
class CAvoid
{
public:
	struct SEnv
	{
		const CCharacterCore *m_pChar = nullptr; // own predicted tee
		CCollision *m_pCollision = nullptr;
		CTeamsCore *m_pTeams = nullptr;
		const std::vector<SSwitchers> *m_pSwitchers = nullptr;
		int m_Tick = 0;
		int m_ExtraTicks = 0; // longer look ahead on a high ping
		const vec2 *m_pTees = nullptr; // other tees, to leave hooks on them alone
		int m_NumTees = 0;
	};

	// changes Input if needed, returns whether it did
	bool Run(const SEnv &Env, CNetObj_PlayerInput &Input);
	void Reset() { *this = CAvoid(); }
	// true when the last run found no way to stay out of the freeze
	bool Doomed() const { return m_Doomed; }

private:
	static constexpr int MAX_KEYS = 18;
	static constexpr int MAX_RAYS = 48;
	static constexpr int MAX_ACTS = MAX_KEYS + MAX_RAYS;
	static constexpr int SEGMENT = 6; // ticks a planned input is held
	static constexpr int MAX_SEGMENTS = 8;
	static constexpr int RELEASE_TICKS = 100; // own hook is let go if this safe without it
	static constexpr int STAND_TICKS = 25; // safe ground has to stay safe this long
	static constexpr int FOLLOW_TICKS = 100; // how far the player's way is followed
	static constexpr int SWAP_TICKS = 3; // room his own hook has to leave to replace ours
	static constexpr int AIM_TICKS = 2; // our aim is sent this long after a throw
	static constexpr int RIDE_TICKS = 12; // how far a hook is followed to see where it takes him

	enum class EOutcome
	{
		OPEN,
		LANDS, // reaches safe ground
		UNFREEZE, // freezes, but flies into an unfreeze
	};

	// an input a way out can be made of
	struct SAct
	{
		CNetObj_PlayerInput m_Input;
		bool m_Hook; // needs a fresh press of the hook button
	};

	bool Plan(const SEnv &Env, CNetObj_PlayerInput &Input);
	int Sim(CCharacterCore &Core, const CNetObj_PlayerInput &Input, int Ticks);
	bool Apply(CCharacterCore &Core, const SAct &Act, bool Continued);
	bool Survives(const CCharacterCore &From, const CNetObj_PlayerInput &Carry, int Last, int Depth);
	bool CanRecover(const CCharacterCore &From, const CNetObj_PlayerInput &Input, int Delay);
	bool TeeOnWay(const SEnv &Env, vec2 From, vec2 Dir, float Length, float Radius, float Cone) const;
	bool HooksTee(const SEnv &Env, const CNetObj_PlayerInput &Input) const;
	EOutcome Follow(const CCharacterCore &From, const CNetObj_PlayerInput &Input);

	CCollision *m_pCollision = nullptr;
	std::array<SAct, MAX_ACTS> m_aActs;
	int m_NumActs = 0;
	int m_Segments = 0;
	int m_Budget = 0;
	// what saved at each depth last time, tried first
	std::array<int, MAX_SEGMENTS + 1> m_aHint = {};

	// hook thrown by avoid itself
	bool m_Holding = false;
	int m_TargetX = 0;
	int m_TargetY = 0;
	int m_ThrowTick = 0;
	int m_ReleaseTick = -1000;
	bool m_UserHook = false; // the player's hook button on the tick before
	bool m_SentHook = false; // the hook button the game got then
	bool m_Waiting = false; // he pressed while our hook was out
	bool m_Doomed = false;
};

#endif
