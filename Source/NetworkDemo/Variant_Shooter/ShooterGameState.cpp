#include "ShooterGameState.h"
#include "Net/UnrealNetwork.h"
#include "ShooterPlayerState.h"

EShooterMatchPhase AShooterGameState::GetMatchPhase() const
{
	if (IsMatchInProgress())
	{
		return EShooterMatchPhase::InProgress;
	}

	return HasMatchEnded() ? EShooterMatchPhase::Finished : EShooterMatchPhase::WaitingToStart;
}

void AShooterGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AShooterGameState, KillGoal);
	DOREPLIFETIME(AShooterGameState, MatchResult);
	DOREPLIFETIME(AShooterGameState, MonsterPopulation);
}

void AShooterGameState::AddPlayerState(APlayerState* PlayerState)
{
	const int32 PreviousNum = PlayerArray.Num();
	Super::AddPlayerState(PlayerState);
	if (PlayerArray.Num() != PreviousNum)
	{
		OnMatchDataChanged.Broadcast();
	}
}

void AShooterGameState::RemovePlayerState(APlayerState* PlayerState)
{
	const int32 PreviousNum = PlayerArray.Num();
	Super::RemovePlayerState(PlayerState);
	if (PlayerArray.Num() != PreviousNum)
	{
		OnMatchDataChanged.Broadcast();
	}
}

void AShooterGameState::SetKillGoal(int32 NewKillGoal)
{
	check(HasAuthority());
	KillGoal = FMath::Max(1, NewKillGoal);
	OnRep_MatchData();
}

void AShooterGameState::SetWinner(AShooterPlayerState* Winner)
{
	check(HasAuthority());
	check(Winner);

	// 在 EndMatch 前保存完整结果，后续复制顺序由客户端处理。
	MatchResult.Winner = Winner;
	MatchResult.WinnerPlayerId = Winner->GetPlayerId();
	MatchResult.WinnerName = Winner->GetPlayerName();
	if (MatchResult.WinnerName.IsEmpty())
	{
		MatchResult.WinnerName = FString::Printf(TEXT("Player %d"), Winner->GetPlayerId());
	}

	ForceNetUpdate();
	OnRep_MatchData();
}

void AShooterGameState::OnRep_MatchState()
{
	Super::OnRep_MatchState();
	OnMatchDataChanged.Broadcast();
}

void AShooterGameState::OnRep_MatchData()
{
	OnMatchDataChanged.Broadcast();
}

void AShooterGameState::SetMonsterPopulation(int32 Count, int32 Limit)
{
	check(HasAuthority());
	if (MonsterPopulation.Count != Count || MonsterPopulation.Limit != Limit)
	{
		MonsterPopulation.Count = Count;
		MonsterPopulation.Limit = Limit;
		// 本地服务端 HUD 与收到 RepNotify 的远端 HUD 共用通知入口。
		OnRep_MonsterPopulation();
	}
}

void AShooterGameState::OnRep_MonsterPopulation()
{
	OnMonsterPopulationChanged.Broadcast();
}
