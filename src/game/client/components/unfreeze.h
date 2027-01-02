#ifndef GAME_CLIENT_COMPONENTS_UNFREEZE_H
#define GAME_CLIENT_COMPONENTS_UNFREEZE_H

#include <base/vmath.h>

#include <generated/protocol.h>

#include <game/gamecore.h>

#include <array>

// Finds a laser shot that unfreezes somebody: the own tee through a bounce off a
// wall, or a frozen tee nearby. Only depends on the physics code.
class CUnfreeze
{
public:
	struct STee
	{
		vec2 m_Pos;
		bool m_Frozen;
	};

	struct SEnv
	{
		const CCharacterCore *m_pChar = nullptr; // own predicted tee
		CCollision *m_pCollision = nullptr;
		CTeamsCore *m_pTeams = nullptr;
		const std::vector<SSwitchers> *m_pSwitchers = nullptr;
		const STee *m_pTees = nullptr; // other tees, assumed to stay where they are
		int m_NumTees = 0;
		bool m_ForSelf = true; // false while something else keeps the own tee safe
		int m_Ahead = MAX_TICKS; // only save the own tee when it freezes this soon
	};

	// Input is what gets sent this tick. Returns whether shooting now helps,
	// Target is then the aim to shoot with
	bool Aim(const SEnv &Env, const CNetObj_PlayerInput &Input, vec2 &Target) const;

private:
	static constexpr int MAX_BOUNCES = 12;
	static constexpr int MAX_TICKS = 128;

	struct SPath
	{
		std::array<vec2, MAX_TICKS> m_aPos;
		std::array<bool, MAX_TICKS> m_aWaiting; // frozen and out of the freeze tiles
		int m_Ticks = 0;
		// first tick in the freeze, -1 if it never gets there or gets out by itself
		int m_FreezeTick = -1;
	};

	void PredictOwn(const SEnv &Env, const CNetObj_PlayerInput &Input, int Ticks, SPath &Path) const;
	bool IsFreeze(const CCollision *pCollision, vec2 Pos) const;
	// how close the shot passes the tee it saves, negative if it saves nobody
	float Try(const SEnv &Env, const SPath &Path, vec2 Dir, int Delay, int &Bounce) const;
};

#endif
